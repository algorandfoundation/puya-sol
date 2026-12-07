"""Compile a Solidity test file to puya-sol ARC56 artifacts."""
from __future__ import annotations

import functools
import hashlib
import importlib.util
import json
import os
import re
import shutil
import shlex
import signal
import subprocess
import sys
import tempfile
from dataclasses import dataclass, field
from pathlib import Path

from .avm_errors import register_artifact_checks
from .paths import CACHE_DIR, COMPILER, PUYA, PUYA_SOL_ROOT


# Signature of the compiler stack (puya-sol binary, backend packages, stdlib),
# computed once per process.
_COMPILER_STACK_SIG: str | None = None


@functools.lru_cache(maxsize=None)
def _backend_identity(puya: Path) -> str:
    """Content of the packages `puya` actually imports (sizes.py::puya_signature),
    so untracked files and overrides count. Empty when unidentifiable: compile_sol
    then bypasses both caches (see _caching_enabled)."""
    sizes = sys.modules.get("_puyasol_sizes")
    if sizes is None:
        spec = importlib.util.spec_from_file_location(
            "_puyasol_sizes", PUYA_SOL_ROOT / "tests" / "sizes" / "sizes.py")
        sizes = sys.modules["_puyasol_sizes"] = importlib.util.module_from_spec(spec)
        spec.loader.exec_module(sizes)
    try:
        return json.dumps(sizes.puya_signature(puya), sort_keys=True)
    except (OSError, ValueError, subprocess.SubprocessError, json.JSONDecodeError):
        return ""


def _puya_backend_sig() -> str:
    return _backend_identity(PUYA.resolve())


def _stdlib_sig() -> str:
    """Content of the stdlib the binary stages next to itself (AVM.sol).

    Mirrors CompilerSetup.cpp's include roots (first existing `libs/` wins):
    editing the staged copy changes compiles without touching the binary.
    """
    exe_dir = COMPILER.resolve().parent
    for base in (exe_dir / "share" / "puya-sol", exe_dir.parent / "share" / "puya-sol",
                 exe_dir.parent / "src"):
        libs = base / "libs"
        if libs.is_dir():
            h = hashlib.sha256()
            for path in sorted(libs.rglob("*")):
                if path.is_file():
                    h.update(str(path.relative_to(libs)).encode() + b"\0")
                    h.update(path.read_bytes())
            return f"{libs}:{h.hexdigest()}"
    return "none"


def _compiler_stack_sig() -> str:
    global _COMPILER_STACK_SIG
    if _COMPILER_STACK_SIG is not None:
        return _COMPILER_STACK_SIG
    h = hashlib.sha256()
    # puya-sol binary: mtime_ns + size (cheap and content-equivalent for our
    # build → never two builds same mtime+size with different content).
    try:
        st = COMPILER.stat()
        h.update(f"compiler:{st.st_mtime_ns}:{st.st_size}".encode())
    except FileNotFoundError:
        h.update(b"compiler:missing")
    h.update(f"puya:{_puya_backend_sig()}".encode())
    h.update(f"stdlib:{_stdlib_sig()}".encode())
    _COMPILER_STACK_SIG = h.hexdigest()
    return _COMPILER_STACK_SIG


# Over code whose comments are blanked and whose string literals are numbered
# placeholders (_lex_imports), so neither can hide or fake an import.
_IMPORT_KEYWORD = re.compile(r"(?<![\w$.])import(?![\w$.])")
_IMPORT = re.compile(r'(?<![\w$.])import(?![\w$.])\s*(?:[^;"]*?(?<![\w$])from\s*)?"(\d+)"')


class UnparsedImport(ValueError):
    """An import directive the dependency scan cannot read."""


def _lex_imports(text: str) -> list[str]:
    """The path literals of every import directive in a Solidity source.

    Raises UnparsedImport for an import keyword not followed by a readable
    directive, or a path whose escapes do not decode."""
    code, literals, i, n = [], [], 0, len(text)
    while i < n:
        c = text[i]
        if c in "\"'":
            j = i + 1
            while j < n and text[j] != c and text[j] != "\n":
                j += 2 if text[j] == "\\" else 1
            literals.append(text[i + 1:j])
            code.append(f'"{len(literals) - 1}"')
            i = j + 1
        elif text.startswith("//", i):
            j = text.find("\n", i)
            i = n if j < 0 else j
            code.append(" ")
        elif text.startswith("/*", i):
            j = text.find("*/", i + 2)
            i = n if j < 0 else j + 2
            code.append(" ")
        else:
            code.append(c)
            i += 1
    code = "".join(code)
    directives = list(_IMPORT.finditer(code))
    if len(directives) != len(_IMPORT_KEYWORD.findall(code)):
        raise UnparsedImport("unparsed import directive")
    paths = []
    for match in directives:
        literal = literals[int(match.group(1))]
        if "\\" in literal:
            try:
                literal = literal.encode("latin-1").decode("unicode_escape")
            except (UnicodeError, ValueError) as error:
                raise UnparsedImport(f"import path {literal!r}") from error
        paths.append(literal)
    return paths


def _option_values(args: list[str], name: str) -> list[str]:
    """Values of a repeatable `--name value` / `--name=value` CLI option."""
    values = []
    for i, arg in enumerate(args):
        if arg == name and i + 1 < len(args):
            values.append(args[i + 1])
        elif arg.startswith(name + "="):
            values.append(arg[len(name) + 1:])
    return values


def _import_closure(
    sources: list[Path],
    import_dir: Path | None,
    remappings: list[str],
    extra_args: list[str] | None,
) -> list[Path]:
    """Every file the sources may import, transitively (sources excluded).

    Over-approximates the frontend's resolution (CompilerSetup.cpp): each
    import literal is tried against the importer's directory, the main
    source's directory and its parent (the default base path), every import
    root and every remapping target, and every existing candidate counts.
    An extra file only costs a cache miss; a missed one served stale output.
    Unresolved literals (the staged stdlib, keyed by _stdlib_sig) are skipped.
    Raises UnparsedImport when a directive cannot be read.
    """
    args = list(extra_args or [])
    main_dir = sources[0].resolve().parent
    roots = [main_dir, main_dir.parent]
    roots += [Path(p).resolve() for p in _option_values(args, "--import-path")]
    if import_dir:
        roots.append(Path(import_dir).resolve())
    remaps = []
    for remap in [*remappings, *_option_values(args, "--remapping")]:
        left, eq, target = remap.partition("=")
        prefix = left.rpartition(":")[2]  # drop a `context:` qualifier
        if eq and prefix:
            remaps.append((prefix, target))
    known = {p.resolve() for p in sources}
    found: dict[Path, None] = {}
    pending = list(known)
    while pending:
        importer = pending.pop()
        try:
            text = importer.read_text(errors="replace")
        except OSError:
            continue
        for literal in _lex_imports(text):
            names = [literal] + [target + literal[len(prefix):]
                                 for prefix, target in remaps if literal.startswith(prefix)]
            candidates = []
            for name in names:
                if Path(name).is_absolute():
                    candidates.append(Path(name))
                    continue
                candidates.append(importer.parent / name)
                candidates += [root / name for root in roots]
            for candidate in candidates:
                try:
                    candidate = candidate.resolve()
                    if not candidate.is_file():
                        continue
                except OSError:
                    continue
                if candidate not in known and candidate not in found:
                    found[candidate] = None
                    pending.append(candidate)
    return sorted(found)


def _compute_cache_key(
    source_path: Path,
    all_sources: list[Path],
    import_dir: Path | None,
    remappings: list[str],
    ensure_budget: dict[str, int] | None,
    via_yul_behavior: bool | None,
    evm_version: str | None,
    extra_args: list[str] | None = None,
) -> str | None:
    """Cache key from inputs that affect the compile output; None when an
    import cannot be read (the compile is then not cached).

    Hashes: every source file's contents, every file they may import
    (_import_closure: relative imports, --import-path roots, `import_dir`,
    remappings), the compile flags, and the compiler stack signature
    (puya-sol binary + puya backend tree).
    """
    h = hashlib.sha256()
    h.update(_compiler_stack_sig().encode())
    # Hash source contents in stable order
    seen = set()
    for p in [source_path, *all_sources]:
        p = p.resolve()
        if p in seen:
            continue
        seen.add(p)
        try:
            data = p.read_bytes()
        except FileNotFoundError:
            data = b""
        # Include the basename so renaming a file invalidates the cache
        h.update(f"src:{p.name}:{len(data)}\n".encode())
        h.update(data)
    # Imported files: path relative to the main source's directory (temp
    # trees differ per run), else absolute.
    base = source_path.resolve().parent
    try:
        closure = _import_closure([source_path, *all_sources], import_dir, remappings, extra_args)
    except UnparsedImport:
        return None
    for p in closure:
        if p in seen:
            continue
        data = p.read_bytes()
        try:
            name = str(p.relative_to(base))
        except ValueError:
            name = str(p)
        h.update(f"import:{name}:{len(data)}\n".encode())
        h.update(data)
    # Flags
    flags = {
        "remappings": sorted(remappings),
        "ensure_budget": dict(sorted((ensure_budget or {}).items())),
        "via_yul_behavior": via_yul_behavior,
        "evm_version": evm_version,
        "extra_args": list(extra_args or []),
    }
    h.update(json.dumps(flags, sort_keys=True).encode())
    return h.hexdigest()


# The compiler's log is read by a few tests and rewritten by nothing after the compile, so the cache and the output
# directories share one copy by hard link; other artifacts are copied, since tests may template or rewrite them in
# place.
DIAGNOSTIC_FILES = frozenset({"puya-sol.log"})
# The AWST is about nine tenths of a compile's bytes and few tests read it: it is not kept in the cache and not
# copied to a test's output folder. `awst_roots` gives it to a test that asks.
AWST_FILE = "awst.json"


def place_file(src: Path, dst: Path) -> None:
    """Put `src` at `dst`: a hard link for a diagnostic file, else (or across
    file systems) a copy. An existing `dst` is unlinked first, so writing never
    goes through a link into another directory's copy."""
    dst.parent.mkdir(parents=True, exist_ok=True)
    if dst.exists() or dst.is_symlink():
        dst.unlink()
    if src.name in DIAGNOSTIC_FILES:
        try:
            os.link(src, dst)
            return
        except OSError:
            pass
    shutil.copy2(src, dst)


def _unlink_diagnostics(out_dir: Path) -> None:
    """Break links to cached diagnostics before a compile writes out_dir: the
    compiler rewrites these files in place."""
    for name in DIAGNOSTIC_FILES:
        for path in out_dir.rglob(name):
            path.unlink(missing_ok=True)


def _caching_enabled() -> bool:
    """Both caches need an identified backend: hashing an empty signature would
    let a changed backend reuse old artifacts."""
    return bool(_puya_backend_sig())


def _l1_dir() -> Path:
    """Where this compiler stack's L1 entries live. The key of every entry holds the stack signature (binary,
    backend, stdlib), so a rebuild leaves the entries of the previous stack unreachable: one directory per
    stack lets evict_stale_entries delete them whole."""
    return CACHE_DIR / "l1" / _compiler_stack_sig()[:16]


_LEGACY_ENTRY = re.compile(r"[0-9a-f]{64}")


def evict_stale_entries() -> int:
    """Delete the L1 entries no compile can hit again: the directories of other compiler stacks, and the flat
    entries written before entries were grouped by stack. The AWST-keyed `backend/` cache and the log files
    stay. Returns the number of directories removed. Each one is renamed aside first, so a concurrent reader
    sees a miss, never a half-deleted entry."""
    if not CACHE_DIR.is_dir() or not _caching_enabled():
        return 0
    keep = _l1_dir()
    stale = [p for p in (CACHE_DIR / "l1").iterdir() if p != keep] if (CACHE_DIR / "l1").is_dir() else []
    stale += [p for p in CACHE_DIR.iterdir()
              if _LEGACY_ENTRY.fullmatch(p.name) or p.name.startswith((".evict_", "cache_"))]
    if not stale:
        return 0
    doomed = Path(tempfile.mkdtemp(prefix=".evict_", dir=str(CACHE_DIR)))
    removed = 0
    for index, path in enumerate(stale):
        try:
            os.rename(path, doomed / str(index))
            removed += 1
        except OSError:
            pass  # another session took it
    shutil.rmtree(doomed, ignore_errors=True)
    return removed


def _cache_lookup(key: str, out_dir: Path) -> bool:
    """If the cache has an entry for `key`, copy its files into `out_dir`.

    Returns True on hit (out_dir now populated), False on miss.
    """
    entry = _l1_dir() / key
    try:
        # Sanity check: cache entry must have at least one .arc56.json
        if not entry.is_dir() or not any(entry.rglob("*.arc56.json")):
            return False
        out_dir.mkdir(parents=True, exist_ok=True)
        for src in entry.rglob("*"):
            if src.is_file():
                place_file(src, out_dir / src.relative_to(entry))
    except FileNotFoundError:
        return False  # evicted while being read: the compile then rewrites out_dir
    return True


def _cache_store(key: str, out_dir: Path) -> None:
    """Atomically store the compile artifacts in `out_dir` under `key`.

    Concurrent stores (e.g. xdist with -n 2) are safe: each writer
    populates a private tmp dir then atomically renames. If the target
    already exists (raced), the rename fails and we silently drop the
    duplicate — the first writer wins, and the result is identical.
    """
    directory = _l1_dir()
    directory.mkdir(parents=True, exist_ok=True)
    entry = directory / key
    if entry.exists():
        return
    # Build a sibling tmp dir, copy artifacts in, rename into place.
    tmp = Path(tempfile.mkdtemp(prefix="cache_", dir=str(directory)))
    try:
        for src in out_dir.rglob("*"):
            if src.is_file() and src.name != AWST_FILE:
                place_file(src, tmp / src.relative_to(out_dir))
        try:
            os.rename(tmp, entry)
            tmp = None  # successful rename — don't clean up
        except OSError:
            # Another worker raced and won; that's fine.
            pass
    finally:
        if tmp is not None and tmp.exists():
            shutil.rmtree(tmp, ignore_errors=True)


# ── Two-stage (AWST-content) backend cache ──────────────────────────────────
# The puya-sol *frontend* (C++) is ~0.05s and deterministic; the puya *backend*
# (Python) is ~5s, ~65% of which is interpreter+import startup paid per contract.
# The L1 cache above keys on the puya-sol *binary* (mtime+size), so any rebuild
# of the compiler invalidates every entry — a cold run then re-pays the backend
# for all ~1322 contracts (~70 min, on every dev iteration). This L2 cache keys
# the backend artifacts on the AWST *content* instead: a localized codegen
# change leaves most contracts' AWST byte-identical, so they hit here and only
# the genuinely-changed contracts re-run puya. Safe by construction — a hit
# means (AWST + semantic options + puya version) are byte-identical, so the
# emitted TEAL is identical; any mismatch is a miss (slower, never wrong).
_BACKEND_CACHE_DIR = CACHE_DIR / "backend"
# Files the frontend writes; everything else in out_dir is a backend artifact.
_FRONTEND_ONLY_FILES = {
    "artifact-manifest.json",
    "awst.json",
    "options.json",
    "puya-sol.log",
}
# `<Contract>.abi.json` (--output-evm-abi) is the frontend's too.
_EVM_ABI_SUFFIX = ".abi.json"

# This research harness intentionally measures documented AVM adaptations as
# well as exact EVM behavior. The production CLI is fail-closed, so acknowledge
# each eligible divergence explicitly here rather than weakening its default.
_RESEARCH_DIVERGENCES = (
    "block-chainid",
    "block-difficulty",
    "block-basefee",
    "block-blobbasefee",
    "block-gaslimit",
    "block-prevrandao",
    "block-coinbase",
    "tx-gasprice",
    "address-balance-units",
    "gasleft",
    "staticcall",
    "delegatecall",
    "low-level-call-outcome",
    "try-catch",
)
# A contract that calls itself is built with delegate copies only on request (--self-calls). The sources with such
# a contract are listed, relative to tests/; a compile of one of them passes the option and no other compile does.
SELF_CALLS_LIST = PUYA_SOL_ROOT / "tests" / "self-calls.txt"
# The compiler's line for each contract it builds with delegate copies because it calls itself.
SELF_CALLS_LINE = "calls itself: --self-calls builds it with delegate copies"
_self_calling: tuple[Path, frozenset[Path]] | None = None


def self_calling_sources() -> frozenset[Path]:
    """The listed sources, as resolved paths."""
    global _self_calling
    if _self_calling is None or _self_calling[0] != SELF_CALLS_LIST:
        lines = SELF_CALLS_LIST.read_text().splitlines()
        _self_calling = (SELF_CALLS_LIST, frozenset(
            (SELF_CALLS_LIST.parent / line).resolve() for line in lines if line and not line.startswith("#")))
    return _self_calling[1]


def self_calls_from_list(sol_path: Path, extra_args: list[str] | None) -> bool:
    """Whether a compile of `sol_path` takes --self-calls from the list: a listed source whose test asks for neither
    that option nor --delegatable with --delegate-calls, which build every contract with delegate copies."""
    args = set(extra_args or [])
    asked = "--self-calls" in args or {"--delegatable", "--delegate-calls"} <= args
    return not asked and Path(sol_path).resolve() in self_calling_sources()


# Scalar options the CLI resolves last-wins (see PUYA_SOL_EXTRA_ARGS).
_LANE_SCALAR_OPTIONS = ("--contract-abi", "--codegen")


def _pinned_options(args: list[str]) -> dict[str, str]:
    values = {}
    for i, arg in enumerate(args):
        name, eq, value = arg.partition("=")
        if name in _LANE_SCALAR_OPTIONS:
            if eq:
                values[name] = value
            elif i + 1 < len(args):
                values[name] = args[i + 1]
    return values


def run_reaped(cmd: list[str], *, timeout: float, env: dict) -> subprocess.CompletedProcess:
    """subprocess.run(capture_output, text) in its own session, reaped on timeout.

    puya-sol starts the backend in a process group of its own and kills it on
    SIGTERM, so a timeout or cancellation sends SIGTERM to puya-sol's group,
    then SIGKILL after a grace period (the tests/sizes/sizes.py::run_compiler
    pattern): nothing outlives the test.
    """
    with subprocess.Popen(cmd, stdout=subprocess.PIPE, stderr=subprocess.PIPE, text=True,
                          env=env, start_new_session=True) as process:
        try:
            stdout, stderr = process.communicate(timeout=timeout)
        except BaseException:
            for sig in (signal.SIGTERM, signal.SIGKILL):
                try:
                    os.killpg(process.pid, sig)
                except OSError:
                    pass
                try:
                    process.communicate(timeout=5)
                    break
                except subprocess.TimeoutExpired:
                    continue
            raise
        return subprocess.CompletedProcess(cmd, process.returncode, stdout, stderr)


def _lane_conflicts(test_args: list[str], lane_args: list[str]) -> list[str]:
    """`--opt value` pins of the test that the lane override would replace."""
    pinned, lane = _pinned_options(test_args), _pinned_options(lane_args)
    return [f"{name} {pinned[name]}" for name in lane
            if name in pinned and pinned[name] != lane[name]]


def _puya_sol_cmd(
    source_path: Path,
    all_sources: list[Path],
    out_dir: Path,
    import_dir: Path | None,
    remappings: list[str],
    ensure_budget: dict[str, int] | None,
    via_yul_behavior: bool | None,
    evm_version: str | None,
    puya_path: str | None,
    extra_args: list[str] | None = None,
) -> list[str]:
    """Build the puya-sol argv; no backend path requests frontend-only mode."""
    cmd = [
        str(COMPILER),
        "--source",
        str(source_path),
    ]
    for divergence in _RESEARCH_DIVERGENCES:
        cmd += ["--allow-divergence", divergence]
    for extra in all_sources:
        if str(extra) != str(source_path):
            cmd += ["--source", str(extra)]
    cmd += ["--output-dir", str(out_dir)]
    cmd += ["--puya-path", puya_path] if puya_path else ["--no-puya"]
    if import_dir:
        cmd += ["--import-path", str(import_dir)]
    for rmap in remappings:
        cmd += ["--remapping", rmap]
    if ensure_budget:
        for func, budget in ensure_budget.items():
            cmd += ["--ensure-budget", f"{func}:{budget}"]
    # None keeps the compiler default (via-IR); a bool asks for that pipeline.
    if via_yul_behavior is not None:
        cmd += ["--codegen", "via-ir" if via_yul_behavior else "legacy"]
    if evm_version:
        cmd += ["--evm-version", evm_version]
    if extra_args:
        cmd += list(extra_args)
    return cmd


def _normalized_options_bytes(options_path: Path) -> bytes:
    """Options JSON with run-specific paths stripped, for content-keying.

    `compilation_set` maps "<source-path>.<ContractName>" → output-dir; both
    sides vary per test run / out-dir but don't affect the emitted TEAL.
    Replace it with the sorted contract names (which DO affect output) and keep
    the semantic compile settings (optimization/debug level, target avm version,
    output flags, template vars).
    """
    try:
        data = json.loads(options_path.read_text())
    except Exception:
        return b""
    cset = data.get("compilation_set", {})
    names = sorted(str(k).rsplit(".", 1)[-1] for k in cset.keys())
    norm = {k: v for k, v in data.items() if k != "compilation_set"}
    norm["_contract_names"] = names
    return json.dumps(norm, sort_keys=True).encode()


def _flags_blob(
    remappings: list[str],
    ensure_budget: dict[str, int] | None,
    via_yul_behavior: bool | None,
    evm_version: str | None,
    extra_args: list[str] | None = None,
) -> bytes:
    """Stable serialization of the compile flags that affect output."""
    return json.dumps({
        "remappings": sorted(remappings),
        "ensure_budget": dict(sorted((ensure_budget or {}).items())),
        "via_yul_behavior": via_yul_behavior,
        "evm_version": evm_version,
        "extra_args": list(extra_args or []),
    }, sort_keys=True).encode()


def _backend_cache_key(
    out_dir: Path,
    flags_blob: bytes,
) -> str | None:
    """Content key for the backend step: AWST + normalized options + puya sig
    + compile flags.

    Deliberately EXCLUDES the puya-sol binary signature — that's the point: the
    frontend re-runs cheaply and emits identical AWST for any contract its
    change didn't touch, so those skip the backend. The flags are folded in as
    belt-and-suspenders in case any (ensure-budget/evm-version/via-yul) reaches
    the backend by a channel other than awst.json/options.json. Returns None if
    the frontend didn't produce the inputs.
    """
    awsts = sorted(out_dir.rglob("awst.json"))
    options = sorted(out_dir.rglob("options.json"))
    if not awsts or len(awsts) != len(options):
        return None
    h = hashlib.sha256()
    h.update(b"backend_v1\n")
    h.update(f"puya:{_puya_backend_sig()}\n".encode())
    h.update(b"flags:")
    h.update(flags_blob)
    for awst in awsts:
        h.update(b"\nawst-path:")
        h.update(str(awst.relative_to(out_dir)).encode())
        h.update(b"\nawst:")
        h.update(awst.read_bytes())
    for option in options:
        h.update(b"\nopts-path:")
        h.update(str(option.relative_to(out_dir)).encode())
        h.update(b"\nopts:")
        h.update(_normalized_options_bytes(option))
    return h.hexdigest()


def _backend_cache_lookup(key: str, out_dir: Path) -> bool:
    """Restore cached backend artifacts (TEAL/ARC56/bin/tmpl) into out_dir.

    out_dir already holds the freshly-emitted awst.json/options.json from the
    frontend run; only backend files live in the cache entry. Returns True on
    hit (requires at least one .arc56.json, matching _cache_lookup).
    """
    entry = _BACKEND_CACHE_DIR / key
    if not entry.is_dir() or not any(entry.rglob("*.arc56.json")):
        return False
    out_dir.mkdir(parents=True, exist_ok=True)
    for src in entry.rglob("*"):
        if src.is_file():
            dst = out_dir / src.relative_to(entry)
            dst.parent.mkdir(parents=True, exist_ok=True)
            shutil.copy2(src, dst)
    from .puya_serve import finalize_backend_artifacts
    return finalize_backend_artifacts(out_dir)


def _backend_cache_store(key: str, out_dir: Path) -> None:
    """Atomically store out_dir's backend artifacts under `key` (same race-safe
    tmp-dir+rename scheme as _cache_store). Frontend-only files, including the
    source rewrite manifest, are excluded because they are regenerated cheaply
    on every run."""
    _BACKEND_CACHE_DIR.mkdir(parents=True, exist_ok=True)
    entry = _BACKEND_CACHE_DIR / key
    if entry.exists():
        return
    tmp = Path(tempfile.mkdtemp(prefix="bcache_", dir=str(_BACKEND_CACHE_DIR)))
    try:
        for src in out_dir.rglob("*"):
            if src.is_file() and src.name not in _FRONTEND_ONLY_FILES and not src.name.endswith(_EVM_ABI_SUFFIX):
                dst = tmp / src.relative_to(out_dir)
                dst.parent.mkdir(parents=True, exist_ok=True)
                shutil.copy2(src, dst)
        try:
            os.rename(tmp, entry)
            tmp = None
        except OSError:
            # Another worker raced and won; identical result, drop ours.
            pass
    finally:
        if tmp is not None and tmp.exists():
            shutil.rmtree(tmp, ignore_errors=True)


@dataclass
class CompiledArtifacts:
    """One compiled .sol → multiple contracts keyed by name.

    Each value is a dict with: arc56 (Path), approval_teal (Path),
    clear_teal (Path), sol_path (Path to the resolved source).

    `main_source_text` holds the body of the main source so callers can
    pick a "last-declared" contract after the multi-source splitter's temp
    directory is gone.
    """
    by_contract: dict[str, dict] = field(default_factory=dict)
    main_source: Path | None = None
    main_source_text: str = ""
    # Where the compile's output is and what it was asked for: awst_roots reads the AWST there, or makes it again.
    out_dir: Path | None = None
    request: dict = field(default_factory=dict)

    def __bool__(self) -> bool:
        return bool(self.by_contract)

    def last_deployable(self, contract_name: str | None = None) -> str | None:
        """Pick the last-declared contract in source order, optionally filtered by name."""
        if contract_name:
            return contract_name if contract_name in self.by_contract else None
        text = self.main_source_text or (
            self.main_source.read_text() if self.main_source and self.main_source.exists() else ""
        )
        if not text:
            return next(iter(self.by_contract), None)
        import re
        names = re.findall(r"(?:contract|library)\s+(\w+)", text)
        for n in reversed(names):
            if n in self.by_contract:
                return n
        return next(iter(self.by_contract), None)


class CompileError(Exception):
    def __init__(self, message: str, stdout: str = "", stderr: str = ""):
        super().__init__(message)
        self.stdout = stdout
        self.stderr = stderr


def _first_error_line(stderr: str, stdout: str = "") -> str:
    """': <first compiler error>' — triage lives in the message, not buried in
    an attribute nobody prints."""
    for text in (stderr or "", stdout or ""):
        for ln in text.splitlines():
            if "error:" in ln.lower():
                # drop the absolute-path prefix: it ate the whole 160-char
                # budget and truncated every message to "...error: --evm"
                k = ln.lower().rfind("error:")
                return ": " + ln[k:].strip()[:200]
    tail = (stderr or stdout or "").strip().splitlines()
    return (": " + tail[-1][:160]) if tail else ""


_COMPILE_VIA_YUL = re.compile(r"^//\s*compileViaYul:\s*(true|false)\s*$", re.MULTILINE)


def declared_pipeline(sol_path: Path) -> bool | None:
    """solc test setting `compileViaYul: true|false` (via-IR / legacy); None if undeclared or `also`."""
    try:
        match = _COMPILE_VIA_YUL.search(Path(sol_path).read_text(errors="replace"))
    except OSError:
        return None
    return None if match is None else match.group(1) == "true"


def _contract_abi(args: list[str]) -> str:
    profile = "arc4"
    for i, arg in enumerate(args):
        if arg == "--contract-abi" and i + 1 < len(args):
            profile = args[i + 1]
        elif arg.startswith("--contract-abi="):
            profile = arg.split("=", 1)[1]
    return profile


def _sources(request: dict) -> tuple[Path, list[Path], Path | None, list[str]]:
    """The main source, every source, the import directory and the remappings of a compile request."""
    if request["extra_sources"] is not None:
        # Caller supplied a REAL multi-file tree (e.g. a verified on-chain
        # contract fetched with its own remappings) rather than an upstream
        # inline `==== Source: ====` fixture — use it as-is.
        return (request["sol_path"], list(request["extra_sources"]), request["extra_import_dir"],
                list(request["extra_remappings"] or []))
    from multisource_splitter import split_multisource
    return split_multisource(request["sol_path"])


def awst_roots(artifacts: CompiledArtifacts) -> list:
    """The AWST roots of a compile: read from its output while the compile's own frontend run left them there, else
    made again by the frontend alone (a compile served by the cache has no AWST in its output)."""
    path = artifacts.out_dir / AWST_FILE if artifacts.out_dir else None
    if path and path.is_file():
        return json.loads(path.read_text())
    request = artifacts.request
    source_path, all_sources, import_dir, remappings = _sources(request)
    env = {k: v for k, v in os.environ.items() if k != "PYTHONPATH"}
    with tempfile.TemporaryDirectory(prefix="awst-") as work:
        front = run_reaped(
            _puya_sol_cmd(source_path, all_sources, Path(work), import_dir, remappings, request["ensure_budget"],
                          request["via_yul_behavior"], request["evm_version"], None, request["extra_args"]),
            timeout=request["timeout"], env=env)
        if front.returncode != 0:
            raise CompileError(f"puya-sol exited {front.returncode}" + _first_error_line(front.stderr, front.stdout),
                               stdout=front.stdout, stderr=front.stderr)
        return json.loads((Path(work) / AWST_FILE).read_text())


def compile_sol(
    sol_path: Path,
    out_dir: Path,
    *,
    ensure_budget: dict[str, int] | None = None,
    via_yul_behavior: bool | None = None,
    evm_version: str | None = None,
    timeout: int | None = None,
    extra_sources: list[Path] | None = None,
    extra_import_dir: Path | None = None,
    extra_remappings: list[str] | None = None,
    extra_args: list[str] | None = None,
) -> CompiledArtifacts:
    """Compile a .sol file with puya-sol → puya. Returns CompiledArtifacts.

    Raises CompileError on non-zero exit. The caller is expected to
    interpret a compile failure as the test's terminal outcome.
    """
    # PUYA_SOL_EXTRA_ARGS: extra compiler flags for experiment sweeps (e.g.
    # "--contract-abi evm" to run the suite in the EVM profile). Folded into
    # extra_args BEFORE cache-key computation, so cached artifacts stay
    # correctly keyed per flag set. The CLI keeps the last value of a scalar
    # option, so a test that pins a different value is skipped rather than
    # silently run in the lane's mode.
    _env_extra = shlex.split(os.environ.get("PUYA_SOL_EXTRA_ARGS", ""))
    if _env_extra:
        conflicts = _lane_conflicts(list(extra_args or []), _env_extra)
        if conflicts:
            reason = (f"pins {', '.join(conflicts)}; PUYA_SOL_EXTRA_ARGS asks "
                      f"{shlex.join(_env_extra)}")
            if os.environ.get("PYTEST_CURRENT_TEST"):
                import pytest
                pytest.skip(reason)
            raise CompileError(reason)
        extra_args = list(extra_args or []) + _env_extra
    # Before the cache keys, which cover the options.
    listed_self_calls = self_calls_from_list(sol_path, extra_args)
    if listed_self_calls:
        extra_args = [*(extra_args or []), "--self-calls"]
    # The ABI profile the compile runs in (the CLI keeps the last --contract-abi): an EVM-profile application built
    # with the default account template is deployed and called from the harness's xchain account
    # (framework/xchain.py); a test that names its own --xchain-template sends from its own accounts.
    evm_profile = (_contract_abi(list(extra_args or [])) == "evm"
                   and "--xchain-template" not in list(extra_args or []))

    # PUYA_SOL_COMPILE_TIMEOUT: seconds before a compile is abandoned. The
    # 120s default fits the semantic suite; giant O2 programs (the aave hub,
    # anything at --evm-memory-slots beyond the default) legitimately need
    # more, and a timeout there reads as a spurious leg failure.
    if timeout is None:
        timeout = int(os.environ.get("PUYA_SOL_COMPILE_TIMEOUT", "120"))

    # The pipeline a fixture declares wins (solc's own test setting); only an
    # undeclared fixture takes the compiler's via-IR default.
    if via_yul_behavior is None:
        via_yul_behavior = declared_pipeline(sol_path)

    out_dir.mkdir(parents=True, exist_ok=True)
    _unlink_diagnostics(out_dir)
    request = dict(sol_path=sol_path, ensure_budget=ensure_budget, via_yul_behavior=via_yul_behavior,
                   evm_version=evm_version, timeout=timeout, extra_sources=extra_sources,
                   extra_import_dir=extra_import_dir, extra_remappings=extra_remappings, extra_args=extra_args)
    source_path, all_sources, import_dir, remappings = _sources(request)

    # Cache lookup: hash all source files + flags + compiler-stack signature.
    # On hit, copy artifacts straight into out_dir and skip the subprocess.
    cache_key = _compute_cache_key(
        source_path=source_path,
        all_sources=all_sources,
        import_dir=import_dir,
        remappings=remappings,
        ensure_budget=ensure_budget,
        via_yul_behavior=via_yul_behavior,
        evm_version=evm_version,
        extra_args=extra_args,
    )
    use_cache = _caching_enabled()
    use_l1 = use_cache and cache_key is not None
    cache_hit = use_l1 and _cache_lookup(cache_key, out_dir)
    main_source_text = ""
    try:
        main_source_text = source_path.read_text()
    except Exception:
        pass
    if cache_hit:
        artifacts = CompiledArtifacts(
            main_source=source_path, main_source_text=main_source_text, out_dir=out_dir, request=request
        )
        for arc56 in out_dir.rglob("*.arc56.json"):
            name = arc56.stem.replace(".arc56", "")
            register_artifact_checks(arc56)
            artifacts.by_contract[name] = {
                "arc56": arc56,
                "approval_teal": arc56.parent / f"{name}.approval.teal",
                "clear_teal": arc56.parent / f"{name}.clear.teal",
                "sol_path": source_path,
                "evm": evm_profile,
            }
        return artifacts

    # Strip PYTHONPATH from the env when invoking puya-sol → puya. The
    # test runner often needs `PYTHONPATH=~/.local/lib/python3.12/site-packages`
    # set (for algosdk), but that user-site contains an OLDER puya install
    # which shadows the project's puya/.venv puya when puya-sol spawns the
    # backend subprocess. Result: missing optimizations like
    # box_dynamic_array_concat_fixed → unoptimized concat hits the 4KB
    # stack-value cap on long dynamic arrays.
    env = {k: v for k, v in os.environ.items() if k != "PYTHONPATH"}

    def _run(puya_path: str | None):
        return run_reaped(
            _puya_sol_cmd(
                source_path, all_sources, out_dir, import_dir, remappings,
                ensure_budget, via_yul_behavior, evm_version, puya_path,
                extra_args,
            ),
            timeout=timeout, env=env,
        )

    try:
        # Stage 1 — frontend only: emit awst.json/options.json
        # cheaply (~0.05s) to compute the AWST-content backend key. A frontend
        # compile error (bad Solidity, hard-errored EVM feature) surfaces here
        # — same terminal outcome as before.
        front = _run(None)
        if front.returncode != 0:
            raise CompileError(
                f"puya-sol exited {front.returncode}"
                + _first_error_line(front.stderr, front.stdout),
                stdout=front.stdout, stderr=front.stderr,
            )
        # The list names only sources that need the option.
        if listed_self_calls and SELF_CALLS_LINE not in front.stderr + front.stdout:
            raise CompileError(f"{SELF_CALLS_LIST.name} lists {sol_path}, but no contract of this compile calls "
                               "itself: remove the entry", stdout=front.stdout, stderr=front.stderr)

        # Stage 2 — backend. Reuse cached TEAL if the AWST is unchanged.
        # On a miss, first try the session-persistent `puya serve` backend
        # (see puya_serve.py): it runs the same awst_to_teal + artifact
        # writing on the stage-1 AWST without re-paying the Python import
        # startup; `puya-sol --finish-backend` then finishes the folder. A
        # completed compile is authoritative (success, or its diagnostics
        # raised as the one-shot CompileError); only a transport failure falls
        # back to the full puya-sol run (frontend+backend+child-tmpl gen).
        # Either way the backend artifacts land in out_dir and are cached
        # identically (serve output is byte-identical to subprocess output).
        bkey = _backend_cache_key(
            out_dir,
            _flags_blob(remappings, ensure_budget, via_yul_behavior, evm_version,
                        extra_args),
        )
        if not use_cache:
            bkey = None
        if not (bkey and _backend_cache_lookup(bkey, out_dir)):
            from . import puya_serve
            served = puya_serve.compile_via_server(out_dir, timeout=timeout)
            if served.status == "diagnostic" and not puya_serve._ONESHOT_DIAGNOSTICS:
                # A completed backend compile that reported errors is the
                # answer: raise what the one-shot run would (its frontend
                # output, the backend's diagnostics on stderr, puya-sol's exit
                # line, and its status for a failed backend, 3).
                code = served.exit_code
                stdout = front.stdout
                stderr = front.stderr + served.text + f"error: puya exited with code: {code}\n"
                if code == 2:  # Puya's internal error: puya-sol's main.cpp names it
                    level = json.loads((out_dir / "options.json").read_text()).get("optimization_level", 2)
                    stderr += ("info: the backend stopped on an internal error: a fault of the compiler, not of the "
                               "contract" + ("; a lower --optimization-level runs fewer of the backend's passes and "
                                             "can avoid it" if level > 0 else "") + "\n")
                raise CompileError(
                    f"puya-sol exited {code if code >= 128 else 3}" + _first_error_line(stderr, stdout),
                    stdout=stdout, stderr=stderr,
                )
            if not served:
                if served.status != "unavailable" or served.reason != "disabled":
                    puya_serve.STATS["oneshot_fallbacks"] += 1
                    puya_serve.note_test("fallback_tests")
                full = _run(str(PUYA))
                if full.returncode != 0:
                    raise CompileError(
                        f"puya-sol exited {full.returncode}"
                        + _first_error_line(full.stderr, full.stdout),
                        stdout=full.stdout, stderr=full.stderr,
                    )
            if bkey:
                _backend_cache_store(bkey, out_dir)
    except subprocess.TimeoutExpired as e:
        raise CompileError(f"compilation timed out after {timeout}s") from e
    finally:
        # Snapshot the main source body BEFORE rmtree so `last_deployable`
        # keeps working after the multi-source splitter's temp dir is removed.
        try:
            main_source_text = source_path.read_text()
        except Exception:
            main_source_text = ""

    # Successful compile — populate the L1 cache for instant warm reruns.
    # Failures are deliberately NOT cached (could be transient: disk full,
    # segfault, etc., and the cost of a re-run is bounded by the test timeout).
    if use_l1:
        _cache_store(cache_key, out_dir)

    artifacts = CompiledArtifacts(main_source=source_path, main_source_text=main_source_text, out_dir=out_dir,
                                  request=request)
    for arc56 in out_dir.rglob("*.arc56.json"):
        name = arc56.stem.replace(".arc56", "")
        register_artifact_checks(arc56)
        artifacts.by_contract[name] = {
            "arc56": arc56,
            "approval_teal": arc56.parent / f"{name}.approval.teal",
            "clear_teal": arc56.parent / f"{name}.clear.teal",
            "sol_path": source_path,
            "evm": evm_profile,
        }
    return artifacts
