#!/usr/bin/env python3
"""Deterministic contract-size tables; no LocalNet and no retained raw outputs.

Run --write before committing a compiler change, then --check to verify it.
The default regression corpus uses the compiler defaults (fixtures under evm/ add
--contract-abi evm); chainwide uses the tracked replay inputs under the EVM ABI; avm-stdlib
compiles the AVM standard-library fixtures; chaindiff compiles the protocol builds in
tests/chainwide-historical-diff/protocols/*/builds.json. Optional
chainwide-local includes downloaded, untracked inputs and cannot write a
canonical baseline. Instruction counts are static TEAL lines, not runtime cost.
"""
from __future__ import annotations

import argparse
import concurrent.futures
import contextlib
import fcntl
import hashlib
import json
import os
import shlex
import shutil
import signal
import subprocess
import sys
import tempfile
import time
from dataclasses import asdict, dataclass
from pathlib import Path

HERE = Path(__file__).resolve().parent
ROOT = HERE.parents[1]
REGRESSION_DIR = ROOT / "tests/solidity-semantic-tests/tests/puyasolRegression/contracts"
AVM_STDLIB_DIR = ROOT / "tests/avm-stdlib/contracts"
CHAINWIDE_DIR = ROOT / "tests/chainwide-historical-diff/cases"
CHAINDIFF_DIR = ROOT / "tests/chainwide-historical-diff/protocols"
DEFAULT_CACHE_DIR = ROOT / "build/sizes/census"
# Backend (Puya) artifacts keyed on AWST content: a compiler change that leaves
# a unit's AWST byte-identical skips the ~seconds of Puya for that unit.
DEFAULT_BACKEND_CACHE_DIR = ROOT / "build/sizes/backend"
BACKEND_CACHE_VERSION = 2  # v2: Puya's whole output, finished by the driver on a hit
BACKEND_CACHE_BYTES = 1 << 30
BACKEND_PRUNE_INTERVAL = 3600  # seconds between census-time prunes
# What the frontend and the driver write (the manifest also after Puya): never cached. Everything else in a compile's
# output is Puya's, a function of the AWST, the options and the Puya it ran.
FRONTEND_OUTPUTS = frozenset({"awst.json", "options.json", "artifact-manifest.json", "puya-sol.log"})
# The puya-sol source that runs Puya: what it passes beyond awst.json and options.json is not in the key's content.
# What the driver does after Puya (the artifact checks, the manifest) is not cached: a hit
# runs that step again (`--finish-backend`), so editing it leaves the cache warm.
BACKEND_WRAPPER_SOURCES = ("src/driver/PuyaRunner.cpp", "src/driver/PuyaRunner.h")
# Extra compiler flags for a research lane (e.g. --no-memory-promotion);
# never part of a canonical table, hence refused with --write/--check.
EXTRA_ARGS = tuple(shlex.split(os.environ.get("PUYA_SOL_EXTRA_ARGS", "")))
RESEARCH_FLAGS = tuple(
    x for name in (
        "block-chainid", "block-difficulty", "block-basefee", "block-blobbasefee",
        "block-gaslimit", "block-prevrandao", "block-coinbase", "tx-gasprice", "address-balance-units",
        "gasleft", "staticcall", "delegatecall", "low-level-call-outcome",
        "try-catch",
    ) for x in ("--allow-divergence", name))
# The sources with a contract that calls itself, relative to tests/: their units pass --self-calls, the others
# do not (the list is the test harness's too, which checks that each entry needs the option).
SELF_CALLS_LIST = ROOT / "tests" / "self-calls.txt"
TABLE_VERSION = 4  # v4: approval = deployed size with TMPL_* child programs
CACHE_KEEP = 8
STATUSES = {"ERR", "TIMEOUT", "EMPTY", "ARTIFACT_ERR"}
COL_SOURCE, COL_NAME, COL_NUM = 44, 28, 8
HEADER = (f"# {'source':<{COL_SOURCE}} {'contract':<{COL_NAME}} "
          f"{'approval':>{COL_NUM}} {'teal_ops':>{COL_NUM}} {'clear':>{COL_NUM}}")


@dataclass(frozen=True)
class Unit:
    id: str
    args: tuple[str, ...]
    inputs: tuple[Path, ...] = ()


@dataclass(frozen=True)
class Row:
    source: str
    name: str
    approval: str
    ops: str
    clear: str

    @property
    def ok(self) -> bool:
        return self.approval.isdigit()


def git(*args: str, cwd: Path = ROOT) -> str:
    return subprocess.run(["git", *args], cwd=cwd, capture_output=True,
                          text=True, check=True).stdout.strip()


def sha256(path: Path) -> str:
    with path.open("rb") as stream:
        return hashlib.file_digest(stream, "sha256").hexdigest()


def digest(value: object) -> str:
    return hashlib.sha256(json.dumps(value, sort_keys=True).encode()).hexdigest()


def source_identity(root: Path = ROOT) -> str:
    """Same serialization as cmake/WriteBuildManifest.cmake."""
    pin = git("rev-parse", "HEAD:solidity", cwd=root)
    paths = [root / "CMakeLists.txt"]
    paths += [p for folder in ("src", "cmake") for p in (root / folder).rglob("*") if p.is_file()]
    records = [f"solidity:{pin}\n"]
    records += [f"{p.relative_to(root).as_posix()}:{sha256(p)}\n" for p in sorted(paths)]
    return hashlib.sha256("".join(records).encode()).hexdigest()


def compiler_identity(compiler: Path, root: Path | None = ROOT) -> dict:
    manifest = compiler.parent / "puya-sol-build-manifest.txt"
    values = dict(line.split("=", 1) for line in manifest.read_text().splitlines()
                  if "=" in line and not line.startswith(" "))
    if values.get("puya_sol_sha256") != sha256(compiler):
        raise ValueError(f"{compiler}: binary does not match {manifest}")
    stdlib = compiler.parent / "share/puya-sol/libs/AVM.sol"
    if values.get("avm_stdlib_sha256") != sha256(stdlib):
        raise ValueError(f"{compiler}: packaged standard library does not match {manifest}")
    if not values.get("source_sha256"):
        raise ValueError(f"{manifest}: missing source identity; rebuild the build-manifest target")
    if root is not None and values["source_sha256"] != source_identity(root):
        raise ValueError(f"{compiler}: stale compiler; run cmake --build build first")
    if root is not None and (
            git("rev-parse", "HEAD", cwd=root / "solidity") != values["solidity_commit"]
            or git("status", "--porcelain", "--untracked-files=all", cwd=root / "solidity")):
        raise ValueError("Solidity checkout differs from the clean, pinned compiler dependency")
    return {k: values[k] for k in ("root_commit", "root_tree_state", "solidity_commit",
                                   "source_sha256", "puya_sol_sha256", "avm_stdlib_sha256")}


def default_compiler() -> Path:
    return Path(os.environ.get("PUYA_SOL_COMPILER") or ROOT / "build/puya-sol").resolve()


def default_puya() -> Path | None:
    path = os.environ.get("PUYA_SOL_PUYA")
    if not path:
        local = ROOT / "puya/.venv/bin/puya"
        path = str(local) if local.exists() else shutil.which("puya")
    return Path(path).resolve() if path else None


def puya_signature(puya: Path) -> dict:
    """Hash the selected entry point's actual installed backend, not a nearby checkout."""
    with puya.open() as stream:
        shebang = stream.readline().strip()
    if not shebang.startswith("#!"):
        raise ValueError(f"{puya}: expected the Puya Python entry point")
    interpreter = shlex.split(shebang[2:])
    # These packages contain the backend, AWST models, op definitions and templates.
    probe = r"""
import hashlib, importlib.util, json, pathlib
out = {}
for name in ('puya', '_puya_lib'):
    spec = importlib.util.find_spec(name)
    if spec is None:
        raise RuntimeError('missing backend package: ' + name)
    root = pathlib.Path(next(iter(spec.submodule_search_locations)))
    h = hashlib.sha256()
    for p in sorted(root.rglob('*')):
        if p.is_file() and '__pycache__' not in p.parts and p.suffix != '.pyc':
            h.update(p.relative_to(root).as_posix().encode() + b'\0' + p.read_bytes())
    out[name] = h.hexdigest()
print(json.dumps(out, sort_keys=True))
"""
    packages = subprocess.run([*interpreter, "-c", probe], capture_output=True,
                              text=True, check=True, timeout=60)
    version = subprocess.run([str(puya), "--version"], capture_output=True,
                             text=True, check=True, timeout=60).stdout.strip()
    return {"version": version, "packages": json.loads(packages.stdout)}


def self_calls(sources) -> tuple[str, ...]:
    """("--self-calls",) for a unit that compiles one of the listed sources, else ()."""
    listed = {(SELF_CALLS_LIST.parent / line).resolve() for line in SELF_CALLS_LIST.read_text().splitlines()
              if line and not line.startswith("#")}
    return ("--self-calls",) if any(Path(p).resolve() in listed for p in sources) else ()


def fixture_units(directory: Path) -> list[Unit]:
    # Conservative dependency closure: fixtures may import sibling contracts.
    # Fixtures under evm/ compile with --contract-abi evm (160-bit addresses).
    inputs = tuple(sorted(p for p in directory.rglob("*.sol") if p.is_file()))
    evm = lambda p: ("--contract-abi", "evm") if p.relative_to(directory).parts[0] == "evm" else ()
    return [Unit(p.relative_to(directory).as_posix(),
                 ("--source", str(p), "--import-path", str(p.parent), *evm(p), *self_calls([p])), inputs)
            for p in inputs]


def chainwide_units(local: bool = False) -> list[Unit]:
    metadata = sorted(CHAINWIDE_DIR.glob("*/case.json")) if local else [
        ROOT / p for p in git("ls-files", "tests/chainwide-historical-diff/cases/*/case.json").splitlines()
        # A pathspec `*` also matches '/': skip dependency cases (cases/<tag>/deps/...).
        if len(Path(p).parts) == 5]
    units = []
    for meta in metadata:
        case_dir = meta.parent
        case = json.loads(meta.read_text())
        tag = case_dir.name
        multifile = case.get("multifile")
        if multifile:
            src = case_dir / "src"
            files = [multifile["main"]] + [f for f in multifile["files"] if f != multifile["main"]]
            sources = [src / f for f in files]
            args = [x for p in sources for x in ("--source", str(p))]
            args += ["--import-path", str(src)]
            args += [x for r in multifile.get("remappings", []) for x in ("--remapping", r)]
            inputs = [*sources, *(p for p in src.rglob("*.sol") if p.is_file())]
        else:
            sources = inputs = [case_dir / "prepared.sol"]
            args = ["--source", str(inputs[0])]
        args += ["--contract-abi", "evm", *self_calls(sources)]
        units.append(Unit(tag, tuple(args), tuple([meta, *inputs])))
    return units


def chaindiff_units() -> list[Unit]:
    """tests/chainwide-historical-diff/protocols/<project>/builds.json: protocol builds (compile inputs only).
    A build's `flags` are passed; its `pending_flags` (features not on this compiler yet) are not."""
    units = []
    for meta in sorted(CHAINDIFF_DIR.glob("*/builds.json")):
        project = meta.parent
        spec = json.loads(meta.read_text())
        # Every corpus compiles with RESEARCH_FLAGS; a project asking for less cannot be honoured.
        if spec.get("research_divergences") is not True:
            raise ValueError(f"{meta}: research_divergences must be true (sizes.py passes RESEARCH_FLAGS)")
        inputs = (meta, *sorted(p for p in project.rglob("*.sol") if p.is_file()))
        for build in spec["builds"]:
            args = ["--source", str(project / build["main"])]
            args += [x for p in build["import_paths"] for x in ("--import-path", str(project / p))]
            args += [x for r in build["remappings"] for x in ("--remapping", r)]
            units.append(Unit(f"{project.name}/{build['name']}",
                              (*args, *build["flags"], *self_calls([project / build["main"]])), inputs))
    return units


CORPORA = {"regression": lambda: fixture_units(REGRESSION_DIR),
           "avm-stdlib": lambda: fixture_units(AVM_STDLIB_DIR),
           "chainwide": chainwide_units,
           "chaindiff": chaindiff_units,
           "chainwide-local": lambda: chainwide_units(True)}


def inputs_identity(units: list[Unit]) -> str:
    def relative(value: str) -> str:
        return value.replace(str(ROOT) + "/", "$ROOT/")
    paths = {p for u in units for p in u.inputs}
    paths.update((ROOT / "src/libs").rglob("*.sol"))
    paths.add(SELF_CALLS_LIST)
    return digest({"flags": RESEARCH_FLAGS + EXTRA_ARGS,
                   "units": [(u.id, [relative(a) for a in u.args]) for u in units],
                   "files": {relative(str(p)): sha256(p) for p in sorted(paths)}})


BUSY_TOOLS = {"pytest": "a semantic suite", "py.test": "a semantic suite",
              "cmake": "a build", "make": "a build", "ninja": "a build"}


def _busy_reason(argv: list[str], cwd: str, root: str) -> str | None:
    """Why this process blocks a size run: a pytest or build tool of THIS checkout
    (cwd inside it, or an argument naming a path inside it); other projects never block."""
    tools = [os.path.basename(a) for a in argv[:3]]
    if len(argv) > 2 and argv[1] == "-m":
        tools.append(argv[2])
    reason = next((BUSY_TOOLS[t] for t in tools if t in BUSY_TOOLS), None)
    if reason is None:
        return None
    inside = lambda path: path == root or path.startswith(root + os.sep)
    if inside(cwd) or any(inside(a.split("=", 1)[-1]) for a in argv if os.sep in a):
        return reason
    return None


def busy_processes(proc: Path = Path("/proc"), root: Path = ROOT) -> list[tuple[int, str]]:
    """Processes of this checkout's suite or build, excluding this process's ancestry."""
    own, pid = set(), os.getpid()
    while pid > 1 and pid not in own:
        own.add(pid)
        try:
            pid = int((proc / str(pid) / "stat").read_text().rsplit(")", 1)[1].split()[1])
        except (OSError, ValueError, IndexError):
            break
    found = []
    for entry in proc.iterdir() if proc.is_dir() else ():
        if not entry.name.isdigit() or int(entry.name) in own:
            continue
        try:
            argv = (entry / "cmdline").read_bytes().split(b"\0")
            cwd = os.readlink(entry / "cwd")
        except OSError:
            continue  # exited, or another user's process
        argv = [a.decode(errors="replace") for a in argv if a]
        reason = _busy_reason(argv, cwd, os.path.realpath(root))
        if reason:
            found.append((int(entry.name), reason))
    return found


def ensure_idle() -> None:
    busy = busy_processes()
    if busy:
        pid, reason = busy[0]
        raise ValueError(f"{reason} of this checkout is running (pid {pid}); "
                         "wait before building or measuring sizes")


@contextlib.contextmanager
def run_lock():
    ensure_idle()
    directory = ROOT / "build/sizes"
    directory.mkdir(parents=True, exist_ok=True)
    with (directory / ".lock").open("a") as stream:
        try:
            fcntl.flock(stream, fcntl.LOCK_EX | fcntl.LOCK_NB)
        except BlockingIOError:
            raise ValueError("another size run is active") from None
        yield


def count_ops(teal: str) -> int:
    """Static TEAL instruction lines, NOT decoded opcodes or execution budget."""
    # Inspect only the opcode token: // and : may occur inside byte literals.
    return sum(bool(tokens := line.split())
               and not tokens[0].startswith(("#", "//")) and not tokens[0].endswith(":")
               for line in teal.splitlines())


def run_compiler(cmd: list[str], timeout: int) -> tuple[int | None, str]:
    with subprocess.Popen(cmd, stdout=subprocess.PIPE, stderr=subprocess.STDOUT,
                          text=True, start_new_session=True, cwd=ROOT) as process:
        try:
            output, _ = process.communicate(timeout=timeout)
            return process.returncode, output
        except (subprocess.TimeoutExpired, KeyboardInterrupt) as error:
            os.killpg(process.pid, signal.SIGTERM)
            try:
                output, _ = process.communicate(timeout=5)
            except subprocess.TimeoutExpired:
                os.killpg(process.pid, signal.SIGKILL)
                output, _ = process.communicate()
            if isinstance(error, KeyboardInterrupt):
                raise
            return None, output


def backend_wrapper_identity(compiler: Path, root: Path | None = ROOT) -> str:
    """Identity of the puya-sol code between AWST and the measured artifacts.
    With a root, compiler_identity has already tied the binary to that tree;
    a historical build uses its clean commit, else the binary itself."""
    if root is not None:
        missing = [p for p in BACKEND_WRAPPER_SOURCES if not (root / p).is_file()]
        if missing:
            raise SystemExit("BACKEND_WRAPPER_SOURCES lists files that do not exist: " + ", ".join(missing))
        return digest({p: sha256(root / p) for p in BACKEND_WRAPPER_SOURCES})
    manifest = compiler.parent / "puya-sol-build-manifest.txt"
    values = dict(line.split("=", 1) for line in manifest.read_text().splitlines()
                  if "=" in line and not line.startswith(" "))
    if values.get("root_tree_state") == "clean" and values.get("root_commit"):
        objects = {}
        for path in BACKEND_WRAPPER_SOURCES:
            found = subprocess.run(["git", "rev-parse", "--verify", "-q",
                                    f"{values['root_commit']}:{path}"],
                                   cwd=ROOT, capture_output=True, text=True)
            if found.returncode not in (0, 1):
                return "binary:" + sha256(compiler)
            objects[path] = found.stdout.strip() or None
        return "git:" + digest(objects)
    return "binary:" + sha256(compiler)


@dataclass(frozen=True)
class BackendCache:
    directory: Path
    backend: dict        # puya_signature()
    wrapper: str         # backend_wrapper_identity()


def _normalized_options(path: Path, out: Path) -> object:
    data = json.loads(path.read_text())
    data["compilation_set"] = {k: "$OUT" if v == str(out) else v
                               for k, v in data.get("compilation_set", {}).items()}
    return data


def backend_cache_key(cache: BackendCache, out: Path, cmd: list[str]) -> str | None:
    """AWST + options (output dir normalized) + Puya + wrapper + exact argv."""
    awsts = sorted(out.rglob("awst.json"))
    options = sorted(out.rglob("options.json"))
    if not awsts or [p.parent for p in awsts] != [p.parent for p in options]:
        return None
    h = hashlib.sha256()
    h.update(json.dumps({"version": BACKEND_CACHE_VERSION, "backend": cache.backend,
                         "wrapper": cache.wrapper,
                         "argv": [("$OUT" if a == str(out) else a) for a in cmd[1:]]},
                        sort_keys=True).encode())
    for awst, option in zip(awsts, options):
        h.update(b"\0awst:" + awst.relative_to(out).as_posix().encode() + b"\0")
        with awst.open("rb") as stream:
            h.update(hashlib.file_digest(stream, "sha256").digest())
        h.update(b"\0options:" + json.dumps(_normalized_options(option, out), sort_keys=True).encode())
    return h.hexdigest()


def backend_cache_restore(cache: BackendCache, key: str, out: Path, compiler: Path, timeout: int) -> bool:
    """Puya's output of `key` into `out`, which holds the frontend's, then the driver's own step after Puya. False
    on a miss, a damaged entry, or when the driver refuses the folder: the caller compiles."""
    entry = cache.directory / key
    if not entry.is_dir():
        return False
    try:
        manifest = json.loads((entry / "manifest.json").read_text())
        files = manifest["files"]
        data = {name: (entry / "files" / name).read_bytes() for name in files}
        valid = manifest["key"] == key and all(hashlib.sha256(data[n]).hexdigest() == files[n] for n in files)
    except (OSError, ValueError, KeyError, TypeError):
        valid = False
    if not valid:  # damaged: drop it so the recompile can store a good one
        shutil.rmtree(entry, ignore_errors=True)
        return False
    for name, content in data.items():
        target = out / name
        target.parent.mkdir(parents=True, exist_ok=True)
        target.write_bytes(content)
    code, _ = run_compiler([str(compiler), "--finish-backend", "--output-dir", str(out), "--log-level", "error"], timeout)
    if code != 0:
        return False
    with contextlib.suppress(OSError):
        os.utime(entry)
    return True


def backend_cache_store(cache: BackendCache, key: str, out: Path) -> None:
    """Atomic directory rename; a concurrent identical store just loses the race."""
    entry = cache.directory / key
    if entry.exists():
        return
    cache.directory.mkdir(parents=True, exist_ok=True)
    scratch = Path(tempfile.mkdtemp(prefix="tmp-", dir=cache.directory))
    try:
        files, size = {}, 0
        for path in sorted(p for p in out.rglob("*") if p.is_file() and p.name not in FRONTEND_OUTPUTS):
            name = path.relative_to(out).as_posix()
            target = scratch / "files" / name
            target.parent.mkdir(parents=True, exist_ok=True)
            shutil.copyfile(path, target)
            files[name] = sha256(target)
            size += target.stat().st_size
        (scratch / "manifest.json").write_text(
            json.dumps({"key": key, "files": files, "bytes": size}, sort_keys=True))
        with contextlib.suppress(OSError):
            scratch.rename(entry)
    finally:
        shutil.rmtree(scratch, ignore_errors=True)


def _entry_bytes(entry: Path) -> int:
    """Size recorded in the manifest; entries stored before it existed are walked."""
    with contextlib.suppress(OSError, ValueError, KeyError, TypeError):
        return int(json.loads((entry / "manifest.json").read_text())["bytes"])
    return sum(p.stat().st_size for p in entry.rglob("*") if p.is_file())


def prune_backend_cache(directory: Path, limit: int = BACKEND_CACHE_BYTES, interval: int = 0) -> None:
    """Least-recently-used entries first; only our 64-hex entry directories.
    With an interval, skips the scan when the last pruning was more recent."""
    if not directory.is_dir():
        return
    marker = directory / ".pruned"
    if interval:
        with contextlib.suppress(OSError):
            if time.time() - marker.stat().st_mtime < interval:
                return
        marker.touch()
    entries = []
    for entry in directory.iterdir():
        if entry.is_dir() and len(entry.name) == 64 and all(c in "0123456789abcdef" for c in entry.name):
            entries.append((entry.stat().st_mtime, _entry_bytes(entry), entry))
        elif entry.is_dir() and entry.name.startswith("tmp-") and time.time() - entry.stat().st_mtime > 86400:
            shutil.rmtree(entry, ignore_errors=True)  # left by a killed run
    total = sum(size for _, size, _ in entries)
    for _, size, entry in sorted(entries):
        if total <= limit:
            break
        shutil.rmtree(entry, ignore_errors=True)
        total -= size


def compile_unit(unit: Unit, compiler: Path, puya: Path, work: Path, timeout: int,
                 log_dir: Path | None, teal_dir: Path | None,
                 backend_cache: BackendCache | None = None) -> tuple[list[Row], float]:
    started = time.monotonic()
    with tempfile.TemporaryDirectory(prefix="unit-", dir=work) as directory:
        out = Path(directory)
        common = [str(compiler), *RESEARCH_FLAGS, *EXTRA_ARGS, *unit.args]
        tail = ["--output-dir", str(out), "--log-level", "error", "--no-output-logs"]
        cmd = [*common, "--puya-path", str(puya), *tail]
        key = None
        # Frontend only (cheap): with a cache its AWST keys the backend's output. A failure falls through to the
        # full run below, so ERR rows and logs are exactly the uncached ones.
        if backend_cache is not None:
            code, _ = run_compiler([*common, "--no-puya", "--output-dir", str(out), "--log-level", "warning",
                                    "--no-output-logs"], timeout)
            if code == 0:
                key = backend_cache_key(backend_cache, out, cmd)
        store = None
        if key is not None and backend_cache_restore(backend_cache, key, out, compiler, timeout):
            code, output = 0, ""
        else:
            code, output = run_compiler(cmd, timeout)
            # Only if the full run's own AWST hashes to the probe's key.
            if key is not None and code == 0 and backend_cache_key(backend_cache, out, cmd) == key:
                store = key
        status = "TIMEOUT" if code is None else "ERR" if code else None
        rows = []
        if status is None:
            for approval in sorted(out.rglob("*.approval.bin")):
                stem = approval.relative_to(out).as_posix().removesuffix(".approval.bin")
                base = approval.name.removesuffix(".approval.bin")
                clear = approval.with_name(base + ".clear.bin")
                teal = approval.with_name(base + ".approval.teal")
                if not all(p.is_file() and p.stat().st_size for p in (approval, clear, teal)):
                    status = "ARTIFACT_ERR"
                    output += f"\nMissing or empty output for {stem}"
                    break
                size = approval.stat().st_size
                rows.append(Row(unit.id, stem, str(size),
                                str(count_ops(teal.read_text())), str(clear.stat().st_size)))
                if teal_dir is not None:
                    dest = teal_dir / unit.id / (stem + ".approval.teal")
                    dest.parent.mkdir(parents=True, exist_ok=True)
                    shutil.copyfile(teal, dest)
            if not rows and status is None:
                status = "EMPTY"
        if store is not None and status in (None, "EMPTY"):
            backend_cache_store(backend_cache, store, out)
        if status:
            rows = [Row(unit.id, "*", status, status, status)]
            if log_dir is not None:
                target = log_dir / (unit.id + ".log")
                target.parent.mkdir(parents=True, exist_ok=True)
                target.write_text(shlex.join(cmd) + f"\n[{status}]\n" + output)
    return rows, time.monotonic() - started


def format_rows(corpus: str, rows: list[Row], metadata: dict | None = None) -> str:
    output = "--out /tmp/sizes.txt" if corpus == "chainwide-local" or metadata and metadata.get("only") else "--write"
    selection = f" --only {shlex.quote(metadata['only'])}" if metadata and metadata.get("only") else ""
    lines = [f"# puya-sol bytecode sizes v{TABLE_VERSION}: corpus {corpus}",
             "# approval/clear: assembled bytes; teal_ops: static instructions, not runtime cost",
             f"# regenerate: python3 tests/sizes/sizes.py --corpus {corpus}{selection} {output}"]
    if metadata:
        lines += [f"# inputs: {metadata['inputs']}", f"# backend: {metadata['backend']['version']}"]
    lines.append(HEADER)
    for r in sorted(rows, key=lambda row: (row.source, row.name)):
        lines.append(f"{r.source:<{COL_SOURCE}} {r.name:<{COL_NAME}} {r.approval:>{COL_NUM}} "
                     f"{r.ops:>{COL_NUM}} {r.clear:>{COL_NUM}}")
    return "\n".join(lines) + "\n"


def parse_rows(text: str) -> dict[tuple[str, str], Row]:
    table = {}
    for line in text.splitlines():
        if not line.strip() or line.startswith("#"):
            continue
        row = Row(*line.split())
        if not (all(v.isdigit() for v in (row.approval, row.ops, row.clear))
                or row.name == "*" and row.approval in STATUSES and row.approval == row.ops == row.clear):
            raise ValueError(f"invalid size row: {line}")
        key = (row.source, row.name)
        if key in table:
            raise ValueError(f"duplicate size row: {key}")
        table[key] = row
    return table


def prune_cache(directory: Path, keep: int = CACHE_KEEP) -> None:
    """Only our versioned, atomic JSON records; no raw TEAL or worktree deletion."""
    entries = sorted(directory.glob(f"v{TABLE_VERSION}-*.json"), key=lambda p: p.stat().st_mtime, reverse=True)
    for old in entries[keep:]:
        old.unlink()


def census(corpus: str, compiler: Path, puya: Path, *, jobs: int = 2, timeout: int = 900,
           only: str | None = None, log_dir: Path | None = None,
           cache_dir: Path | None = DEFAULT_CACHE_DIR, teal_dir: Path | None = None,
           compiler_root: Path | None = ROOT,
           backend_cache_dir: Path | None = DEFAULT_BACKEND_CACHE_DIR) -> tuple[list[Row], dict]:
    units = CORPORA[corpus]()
    if only:
        units = [u for u in units if only in u.id]
    if not units or len({u.id for u in units}) != len(units):
        raise ValueError("empty corpus or duplicate unit ids")
    metadata = {"schema": TABLE_VERSION, "tool": sha256(Path(__file__)),
                "corpus": corpus, "only": only, "units": [u.id for u in units],
                "inputs": inputs_identity(units),
                "compiler": compiler_identity(compiler, compiler_root), "backend": puya_signature(puya),
                "timeout": timeout}
    key = digest(metadata)
    cached = cache_dir / f"v{TABLE_VERSION}-{key}.json" if cache_dir else None
    if cached and cached.exists() and teal_dir is None:
        try:
            data = json.loads(cached.read_text())
            rows = list(parse_rows(data["table"]).values())
            if data["metadata"] == metadata and data["sha256"] == digest(data["table"]):
                print(f"{corpus}: cached census ({len(rows)} rows)", file=sys.stderr)
                cached.touch()
                return rows, metadata
        except (OSError, ValueError, KeyError, TypeError):
            pass
    rows = []
    backend_cache = (BackendCache(backend_cache_dir, metadata["backend"],
                                  backend_wrapper_identity(compiler, compiler_root))
                     if backend_cache_dir else None)
    with tempfile.TemporaryDirectory(prefix="puya-sol-sizes-") as directory:
        with concurrent.futures.ThreadPoolExecutor(max_workers=jobs) as pool:
            futures = {pool.submit(compile_unit, u, compiler, puya, Path(directory), timeout,
                                   log_dir, teal_dir, backend_cache): u for u in units}
            for i, future in enumerate(concurrent.futures.as_completed(futures), 1):
                result, elapsed = future.result()
                rows.extend(result)
                print(f"[{i}/{len(units)}] {futures[future].id}: "
                      f"{result[0].approval if not result[0].ok else 'ok'} ({elapsed:.1f}s)",
                      file=sys.stderr, flush=True)
    if (inputs_identity(units) != metadata["inputs"]
            or compiler_identity(compiler, compiler_root) != metadata["compiler"]
            or puya_signature(puya) != metadata["backend"]):
        raise ValueError("compiler, backend or corpus changed during measurement; discard this run")
    if backend_cache_dir:
        prune_backend_cache(backend_cache_dir, interval=BACKEND_PRUNE_INTERVAL)
    rows.sort(key=lambda row: (row.source, row.name))
    if cached and not any(r.approval in {"TIMEOUT", "ARTIFACT_ERR"} for r in rows):
        cache_dir.mkdir(parents=True, exist_ok=True)
        table = format_rows(corpus, rows, metadata)
        with tempfile.NamedTemporaryFile(mode="w", dir=cache_dir, delete=False) as stream:
            json.dump({"metadata": metadata, "table": table, "sha256": digest(table)}, stream)
        Path(stream.name).replace(cached)
        prune_cache(cache_dir)
    return rows, metadata


def diff_tables(old: dict[tuple[str, str], Row], new: dict[tuple[str, str], Row]) -> dict:
    """Only like-for-like successful programs contribute to size deltas."""
    common = {k for k in old.keys() & new.keys() if old[k].ok and new[k].ok}
    statuses = lambda rows: {r.source: r.approval for r in rows.values() if not r.ok}
    os_, ns = statuses(old), statuses(new)
    old_sources, new_sources = {r.source for r in old.values()}, {r.source for r in new.values()}
    transitions = [{"source": s, "before": os_.get(s, "OK"), "after": ns.get(s, "OK")}
                   for s in sorted(old_sources & new_sources) if os_.get(s) != ns.get(s)]
    changed = []
    for key in sorted(common):
        a, b = old[key], new[key]
        if a != b:
            changed.append({"source": key[0], "contract": key[1],
                            **{f"{name}_{suffix}": value for name, av, bv in (
                                ("bytes", a.approval, b.approval), ("ops", a.ops, b.ops),
                                ("clear", a.clear, b.clear))
                               for suffix, value in (("old", int(av)), ("new", int(bv)),
                                                     ("delta", int(bv) - int(av)))}})
    changed.sort(key=lambda c: (-abs(c["bytes_delta"]), -abs(c["ops_delta"]), c["source"], c["contract"]))
    totals = {f"{name}_total_{side}": sum(int(getattr(rows[k], field)) for k in common)
              for name, field in (("bytes", "approval"), ("ops", "ops"), ("clear", "clear"))
              for side, rows in (("old", old), ("new", new))}
    return {"programs_old": sum(r.ok for r in old.values()), "programs_new": sum(r.ok for r in new.values()),
            "comparable": len(common), **totals, "changed": changed, "status_changes": transitions,
            "units_added": [{"source": s, "status": ns.get(s, "OK")} for s in sorted(new_sources - old_sources)],
            "units_removed": [{"source": s, "status": os_.get(s, "OK")} for s in sorted(old_sources - new_sources)],
            "regressions": [s for s in transitions if s["before"] == "OK" and s["after"] != "OK"
                            or s["before"] == "EMPTY" and s["after"] not in {"OK", "EMPTY"}],
            "added": [asdict(new[k]) for k in sorted(new.keys() - old.keys())
                      if new[k].ok and k[0] not in os_],
            "removed": [asdict(old[k]) for k in sorted(old.keys() - new.keys())
                        if old[k].ok and k[0] not in ns],
            "grew": sum(c["bytes_delta"] > 0 for c in changed),
            "shrank": sum(c["bytes_delta"] < 0 for c in changed)}


def print_diff(d: dict, limit: int) -> None:
    print(f"compiled programs: {d['programs_old']} -> {d['programs_new']}; "
          f"comparable: {d['comparable']} (only these contribute to deltas)")
    for key, label in (("bytes", "approval bytes"), ("ops", "static TEAL instructions"), ("clear", "clear bytes")):
        old, new = d[f"{key}_total_old"], d[f"{key}_total_new"]
        pct = f"{(new-old)/old*100:+.2f}%" if old else "n/a"
        print(f"{label}: {old} -> {new} ({new-old:+d}, {pct})")
    print(f"changed: {len(d['changed'])}; grew: {d['grew']}; shrank: {d['shrank']}; "
          f"compile regressions: {len(d['regressions'])}")
    for c in d["changed"][:limit or None]:
        print(f"{c['source']} {c['contract']}: {c['bytes_old']} -> {c['bytes_new']} B "
              f"({c['bytes_delta']:+d}); TEAL {c['ops_delta']:+d}; clear {c['clear_delta']:+d}")
    for s in d["status_changes"]:
        print(f"status: {s['source']}: {s['before']} -> {s['after']}")
    for kind in ("units_added", "units_removed"):
        for unit in d[kind]:
            print(f"{kind}: {unit['source']}: {unit['status']}")
    for status in ("added", "removed"):
        for r in d[status]:
            print(f"{status}: {r['source']} {r['name']} ({r['approval']} B)")


def new_failures(old_text: str, new_text: str) -> list[str]:
    """Sources that compiled in the old table and fail (a status row) in the new one."""
    old = {source for (source, _), row in parse_rows(old_text).items() if row.ok}
    return sorted(source for (source, _), row in parse_rows(new_text).items() if not row.ok and source in old)


def compare(old_text: str, new_text: str, limit: int) -> bool:
    print_diff(diff_tables(parse_rows(old_text), parse_rows(new_text)), limit)
    return old_text != new_text


def positive(value: str) -> int:
    number = int(value)
    if number < 1:
        raise argparse.ArgumentTypeError("must be positive")
    return number


def nonnegative(value: str) -> int:
    number = int(value)
    if number < 0:
        raise argparse.ArgumentTypeError("must be nonnegative")
    return number


def add_common_args(parser: argparse.ArgumentParser) -> None:
    parser.add_argument("--corpus", choices=sorted(CORPORA), default="regression")
    parser.add_argument("--puya", type=Path, default=default_puya())
    parser.add_argument("--jobs", type=positive, default=2)
    parser.add_argument("--timeout", type=positive, default=900)
    parser.add_argument("--only", help="select matching units (not valid with --write/--check)")
    parser.add_argument("--log-dir", type=Path)
    parser.add_argument("--limit", type=nonnegative, default=40, help="changed rows shown; 0 means all")
    parser.add_argument("--no-cache", action="store_true", help="disable the table and backend caches")
    parser.add_argument("--no-census-cache", action="store_true",
                        help="recompile every unit but keep the AWST-keyed backend cache")


def main() -> int:
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--compiler", type=Path, default=default_compiler())
    add_common_args(parser)
    mode = parser.add_mutually_exclusive_group()
    mode.add_argument("--write", action="store_true")
    mode.add_argument("--check", action="store_true")
    mode.add_argument("--out", type=Path)
    mode.add_argument("--compare", nargs=2, type=Path, metavar=("OLD", "NEW"))
    parser.add_argument("--accept-regressions", action="store_true",
                        help="with --write: allow sources that compiled before to fail now")
    args = parser.parse_args()
    if args.compare:
        return int(compare(*(p.read_text() for p in args.compare), args.limit))
    if (args.write or args.check) and (args.only or args.corpus == "chainwide-local"):
        parser.error("canonical baselines require the full tracked corpus")
    if (args.write or args.check) and EXTRA_ARGS:
        parser.error("PUYA_SOL_EXTRA_ARGS is a research lane; use --out and --compare")
    committed = HERE / f"{args.corpus}.txt"
    if args.check and not committed.exists():
        parser.error(f"missing {committed}; run --write first")
    if args.puya is None:
        parser.error("Puya not found; supply --puya")
    with run_lock():
        rows, metadata = census(args.corpus, args.compiler.resolve(), args.puya.resolve(),
                                jobs=args.jobs, timeout=args.timeout, only=args.only,
                                log_dir=args.log_dir,
                                cache_dir=None if args.no_cache or args.no_census_cache else DEFAULT_CACHE_DIR,
                                backend_cache_dir=None if args.no_cache else DEFAULT_BACKEND_CACHE_DIR)
        text = format_rows(args.corpus, rows, metadata)
        if any(r.approval in {"TIMEOUT", "ARTIFACT_ERR"} for r in rows):
            raise ValueError("incomplete measurements; baseline was not written")
        if args.write:
            failed = new_failures(committed.read_text(), text) if committed.exists() else []
            if failed and not args.accept_regressions:
                raise ValueError(f"{len(failed)} source(s) compiled before and fail now ("
                                 + ", ".join(failed[:5]) + (", ..." if len(failed) > 5 else "")
                                 + "); baseline was not written (--accept-regressions to record them)")
            committed.write_text(text)
            print(f"wrote {committed.relative_to(ROOT)}")
        elif args.check:
            if compare(committed.read_text(), text, args.limit):
                print(f"stale baseline: {committed}; run --write")
                return 1
            print(f"{committed.relative_to(ROOT)} is up to date")
        elif args.out:
            args.out.write_text(text)
        else:
            print(text, end="")
    return 0


if __name__ == "__main__":
    try:
        sys.exit(main())
    except (OSError, ValueError, subprocess.SubprocessError) as error:
        sys.exit(str(error))
