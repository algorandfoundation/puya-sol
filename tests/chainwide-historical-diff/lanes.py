"""lanes.py : helpers shared by the joint oracle lanes (univ2/, pmctf/): program builds, the EVM leg's records, the
event decoders of the diffs, the replay identity and the avm-prover loader.

Stdlib-only at import time: the EVM legs run on the EVM venv python, the AVM legs and diffs on the system python;
algosdk / eth_abi / solcx are imported where used.
"""
from __future__ import annotations

import atexit
import collections
import hashlib
import importlib
import itertools
import json
import os
import pathlib
import select
import shlex
import subprocess
import sys
import tempfile

HERE = pathlib.Path(__file__).resolve().parent
REPO = HERE.parents[1]
from chd_common import ORACLE_SOLC as SOLC_VERSION  # noqa: E402  (stdlib-only module)

# an AVM error that is a platform limit, not a semantic outcome: a root the EVM ran and the AVM could not run within
# one group is categorized as such, never as a status finding
GROUP_LIMITS = ("dynamic cost budget exceeded", "too many inner transactions", "AVM group limits",
                "cannot hold every resource reference", "box reference capacity", "account reference capacity",
                "resource discovery exhausted", "logs too large", "length is too long")


def oracle_serves(binary) -> bool:
    """whether an avmoracle binary answers `--serve` (its `--build-info` says so)"""
    try:
        out = subprocess.run([str(binary), "--build-info"], capture_output=True, text=True, timeout=60)
        return out.returncode == 0 and bool(json.loads(out.stdout or "{}").get("serve"))
    except (OSError, ValueError, subprocess.TimeoutExpired):
        return False


class ServedOracle:
    """One long-running `avmoracle --serve` process: a request (or a batch) per line, and its answer per line. A
    replay then runs in one process instead of starting one per request (a start costs about 45 ms, a request a
    few). A crashed or timed-out process is reported with the end of its stderr; the next request starts another."""

    def __init__(self, binary, timeout: float):
        self.binary, self.timeout = binary, timeout
        self.starts = 0
        self._proc = self._stderr = None
        atexit.register(self.close)

    def ask(self, line: str) -> str:
        if self._proc is None or self._proc.poll() is not None:
            self._stderr = tempfile.TemporaryFile(mode="w+")
            self._proc = subprocess.Popen([str(self.binary), "--serve"], stdin=subprocess.PIPE,
                                          stdout=subprocess.PIPE, stderr=self._stderr, text=True)
            self.starts += 1
        proc = self._proc
        try:
            proc.stdin.write(line + "\n")
            proc.stdin.flush()
        except BrokenPipeError:
            pass
        ready, _, _ = select.select([proc.stdout], [], [], self.timeout)
        answer = proc.stdout.readline() if ready else None
        if not answer:
            if answer is None:
                proc.kill()
            proc.wait()
            self._stderr.seek(0)
            tail = self._stderr.read()[-500:]
            self._proc = None
            raise RuntimeError(f"oracle {'timed out' if answer is None else f'exited {proc.returncode}'}: {tail}")
        return answer

    def close(self) -> None:
        proc, self._proc = self._proc, None
        if proc is not None and proc.poll() is None:
            proc.stdin.close()
            try:
                proc.wait(timeout=10)
            except subprocess.TimeoutExpired:
                proc.kill()


def program_cost(response: dict, harness: set[int]) -> int | None:
    """the opcode cost the compiled programs consumed in one oracle response: the oracle's cost per app (`app_costs`:
    every run of an app's approval or clear-state program, inner calls included) summed over every app but the
    harness's own (forwarding programs, budget helpers). None when the oracle evaluated nothing it reports (a response
    the lane made up, or an oracle without the cost tracer)."""
    costs = response.get("app_costs")
    if costs is None:
        return None
    return sum(int(c["cost"]) for c in costs if int(c["app"]) not in harness)


def app_identity(app_id: int) -> bytes:
    """an app's 20-byte replay identity: 12 zero bytes ++ the app id"""
    return bytes(12) + app_id.to_bytes(8, "big")


def prover_module(prover_root: pathlib.Path, name: str):
    """a module of an avm-prover checkout's oracle/ directory (state_adapter, cctp_replay)"""
    oracle_dir = pathlib.Path(prover_root).resolve() / "oracle"
    if not (oracle_dir / "state_adapter.py").exists():
        raise FileNotFoundError(f"not an avm-prover checkout: {prover_root}")
    sys.path.insert(0, str(oracle_dir))
    return importlib.import_module(name)


def creation_box_flags(art: dict) -> dict:
    """the box-access flags the app's creation sets (app_params_set AppForeignBoxReads / AppFamilyBoxAccess with a
    constant, the first setting of each in the approval program: puya-sol's creation prelude of a --delegatable
    program). The oracle leaves the current app 9001 out of app_params_after, so an initialization run there cannot
    report them; the import at the app's id carries them instead. Without them a ReplayRouter's re-entry frame cannot
    read its root app's boxes ("family app ... may not read box of ...") in a flash-swap callback."""
    out, lines = {}, art["source"].splitlines()
    consts = next((ln.split()[1:] for ln in lines if ln.strip().startswith("intcblock")), [])
    for k, ln in enumerate(lines):
        parts = ln.split()
        if parts[:1] != ["app_params_set"] or k == 0:
            continue
        key = {"AppForeignBoxReads": "foreign_box_reads", "AppFamilyBoxAccess": "family_box_access"}.get(parts[1])
        prev = lines[k - 1].split("//")[0].split()
        if prev[:1] in (["int"], ["pushint"]):
            value = int(prev[1], 0)
        elif prev and prev[0].startswith("intc_"):
            value = int(consts[int(prev[0][5:])], 0)
        elif prev[:1] == ["intc"]:
            value = int(consts[int(prev[1])], 0)
        else:
            raise RuntimeError(f"{art['name']}: {parts[1]} set from a non-constant ({lines[k - 1].strip()})")
        out.setdefault(key, bool(value))
    return out


# -- builds ------------------------------------------------------------------------------------------------------

def dump_boxes(state, path: pathlib.Path, app_under_eval: int = 9001) -> None:
    """an oracle replay's final boxes, [app, key hex, size] each: the app under evaluation's and every foreign app's"""
    rows = [[app_under_eval, b["key"], len(b.get("bytes") or "") // 2] for b in getattr(state, "boxes", None) or []]
    rows += [[int(app), key, len(v.get("bytes") or "") // 2] for (app, key), v in (getattr(state, "foreign_boxes", None) or {}).items()]
    path.write_text(json.dumps(rows))


def build_avm(out: pathlib.Path, builds) -> None:
    """puya-sol (PUYA_SOL_COMPILER, else build/puya-sol) on each (name, args) -> out/avm/<name>/

    PUYA_SOL_EXTRA_ARGS adds compiler flags to every build, as it does in the test harness."""
    compiler = pathlib.Path(os.environ.get("PUYA_SOL_COMPILER") or REPO / "build" / "puya-sol")
    puya = REPO / "puya" / ".venv" / "bin" / "puya"
    for name, args in builds:
        d = out / "avm" / name
        d.mkdir(parents=True, exist_ok=True)
        cmd = [str(compiler), *args, *shlex.split(os.environ.get("PUYA_SOL_EXTRA_ARGS", "")),
               "--output-dir", str(d), "--puya-path", str(puya),
               "--log-level", "error", "--no-output-logs"]
        p = subprocess.run(cmd, capture_output=True, text=True, timeout=1800)
        if p.returncode or not (d / f"{name}.approval.teal").exists():
            raise SystemExit(f"{name}: puya-sol failed ({p.returncode}):\n{(p.stdout + p.stderr)[-2000:]}")
        print(f"avm {name}: {(d / (name + '.approval.bin')).stat().st_size} B")


def build_evm(out: pathlib.Path, units) -> None:
    """solc SOLC_VERSION via solcx on each (name, unit, sources, settings, compile kwargs) -> out/evm/<name>.json"""
    import solcx
    solcx.install_solc(SOLC_VERSION)
    for name, unit, sources, settings, kwargs in units:
        settings = dict(settings, outputSelection={unit: {name: ["abi", "evm.bytecode.object",
                                                               "evm.deployedBytecode.object"]}})
        res = solcx.compile_standard({"language": "Solidity", "sources": sources, "settings": settings},
                                     solc_version=SOLC_VERSION, **kwargs)
        c = res["contracts"][unit][name]
        art = {"abi": c["abi"], "bytecode": c["evm"]["bytecode"]["object"],
               "deployedBytecode": c["evm"]["deployedBytecode"]["object"], "solc": SOLC_VERSION}
        (out / "evm").mkdir(parents=True, exist_ok=True)
        (out / "evm" / f"{name}.json").write_text(json.dumps(art))
        print(f"evm {name}: runtime {len(art['deployedBytecode']) // 2} B")


# -- EVM leg -----------------------------------------------------------------------------------------------------

def artifact(out: pathlib.Path, name: str) -> dict:
    """build_evm's artifact for `name`"""
    return json.loads((out / "evm" / f"{name}.json").read_text())


def record(comp) -> dict:
    """a py-evm computation as a record: status, then return data and logs ([address, topics, data]) or the error"""
    out = {"ok": not comp.is_error}
    if comp.is_error:
        out["error"] = str(comp.error)[:300]
        out["revert"] = bytes(comp.output).hex()
    else:
        out["ret"] = bytes(comp.output).hex()
        out["logs"] = [["0x" + bytes(ad).hex(), ["%064x" % t for t in topics], bytes(d).hex()]
                       for ad, topics, d in comp.get_log_entries()]
    return out


# -- event decoding (the diffs) ----------------------------------------------------------------------------------

def abi_t(p):
    t = p["type"]
    return "(" + ",".join(abi_t(c) for c in p["components"]) + ")" + t[5:] if t.startswith("tuple") else t


def _dynamic(p) -> bool:
    t = p["type"]
    return t in ("string", "bytes") or t.endswith("]") or t.startswith("tuple")


def evm_events(out: pathlib.Path) -> dict:
    """(topic0 hex, indexed count) -> event ABI, from build_evm's artifacts"""
    from eth_utils import keccak
    table = {}
    for f in sorted((out / "evm").glob("*.json")):
        for e in json.loads(f.read_text())["abi"]:
            if e.get("type") == "event" and not e.get("anonymous"):
                sig = f"{e['name']}({','.join(abi_t(i) for i in e['inputs'])})"
                # ERC20 and ERC721 Transfer/Approval share a signature: told apart by their indexed count
                table[(keccak(text=sig).hex(), sum(1 for i in e["inputs"] if i["indexed"]))] = e
    return table


def arc4_variants(p):
    """the ARC-4 spellings puya-sol may give a Solidity event parameter (signed ints as unsigned words)"""
    t = p["type"]
    if t.endswith("]"):
        inner = dict(p, type=t[:t.rindex("[")])
        return [v + t[t.rindex("["):] for v in arc4_variants(inner)]
    if t.startswith("tuple"):
        return ["(" + ",".join(c) + ")" for c in itertools.product(*[arc4_variants(x) for x in p["components"]])]
    if t.startswith(("int", "uint")):
        # puya-sol's event structs widen integers: <= 64 bits -> uint64, wider -> uint256 (signed as two's complement)
        bits = int(t.lstrip("uint") or 256)
        return ["uint64" if bits <= 64 else "uint256", "uint" + str(bits)]
    if t.startswith("bytes") and t != "bytes":
        return [f"byte[{t[5:]}]", f"uint8[{t[5:]}]"]
    if t == "bytes":
        return ["byte[]", "uint8[]"]
    return [t]


def avm_events(table: dict) -> dict:
    """ARC-28 selector -> (event name, ARC-4 tuple type), from evm_events' table; and topic0 -> [event ABI] for the
    EVM layout (`--events evm`: topic0 ++ indexed topics ++ ABI data, one log)"""
    from algosdk import abi
    out = {}
    for (t0, _), e in table.items():
        out.setdefault(t0, []).append(e)
    for e in table.values():
        for combo in itertools.product(*[arc4_variants(i) for i in e["inputs"]]):
            sig = f"{e['name']}({','.join(combo)})"
            try:
                tt = abi.TupleType([abi.ABIType.from_string(c) for c in combo])
            except Exception:
                continue
            out.setdefault(hashlib.new("sha512_256", sig.encode()).digest()[:4].hex(), (e["name"], tt))
    return out


def fold(p, v):
    """an EVM-typed value in canonical form"""
    t = p["type"]
    if t.endswith("]"):
        return [fold(dict(p, type=t[:t.rindex("[")]), x) for x in v]
    if t.startswith("tuple"):
        return [fold(c, x) for c, x in zip(p["components"], v)]
    if t == "address":
        if isinstance(v, (bytes, bytearray)):
            return "0x" + bytes(v)[-20:].hex()
        if isinstance(v, str) and len(v) == 58:                 # algosdk decodes an ARC-4 address as base32
            from algosdk import encoding
            return "0x" + encoding.decode_address(v)[-20:].hex()
        return v.lower()
    if t.startswith("int"):
        bits = int(t[3:] or 256)
        v = int(v) % (1 << bits)
        return v - (1 << bits) if v >> (bits - 1) else v
    if t.startswith("uint"):
        return int(v)
    if t == "bool":
        return bool(v)
    if t.startswith("bytes") or t == "string":
        return "0x" + (v.encode() if isinstance(v, str) else bytes(v)).hex()
    return v


def decode_evm(log, table):
    """an EVM log [address, topics, data] as [address, event name, folded values]"""
    from eth_abi import decode as abi_decode
    addr, topics, data = log
    topics = [t.removeprefix("0x") for t in topics]
    e = table.get((topics[0], len(topics) - 1)) if topics else None
    if e is None:
        return [addr, "?", topics, data]
    rest = [i for i in e["inputs"] if not i["indexed"]]
    vals = dict(zip([i["name"] for i in rest], abi_decode([abi_t(i) for i in rest], bytes.fromhex(data))))
    ti = iter(topics[1:])
    out = []
    for i in e["inputs"]:
        if i["indexed"]:
            raw = bytes.fromhex(next(ti))
            out.append("0x" + raw.hex() if _dynamic(i) else fold(i, abi_decode([abi_t(i)], raw)[0]))
        else:
            out.append(fold(i, vals[i["name"]]))
    return [addr, e["name"], out]


def avm_event(raw: bytes, avm_table):
    """(event name, values, event ABI or None) of an AVM event log, None for any other log: the EVM layout by its
    topic0 (indexed dynamic values as their topic, addresses as 32-byte words), else ARC-28 by its selector"""
    for e in avm_table.get(raw[:32].hex(), []) if len(raw) >= 32 else []:
        from event_diff import decode_evm_format_values
        vals = decode_evm_format_values(raw, e)
        if vals is not None:
            return e["name"], vals, e
    ev = avm_table.get(raw[:4].hex())
    if ev is None:
        return None
    return ev[0], ev[1].decode(raw[4:]), None


def decode_avm(log, avm_table, by_name):
    """an AVM log [app id, data hex] as decode_evm's form (the emitter as its replay identity); None for a log that
    is not an event (a return record, revert data)"""
    from eth_abi import encode as abi_encode
    from eth_utils import keccak
    app, data = log
    addr = "0x" + app_identity(int(app)).hex()
    ev = avm_event(bytes.fromhex(data), avm_table)
    if ev is None:
        return None
    name, vals, evm_abi = ev
    if evm_abi is not None:
        return [addr, name, ["0x" + bytes(v).hex() if i["indexed"] and _dynamic(i) else fold(i, v)
                             for i, v in zip(evm_abi["inputs"], vals)]]
    e = by_name.get((name, len(vals)))
    if e is None:
        return [addr, name, [str(v) for v in vals]]
    out = []
    for i, v in zip(e["inputs"], vals):
        if i["indexed"] and _dynamic(i):
            b = (v.encode() if isinstance(v, str) else bytes(v)) if i["type"] in ("string", "bytes") \
                else abi_encode([abi_t(i)], [v])
            out.append("0x" + keccak(b).hex())
        else:
            out.append(fold(i, v))
    return [addr, name, out]


def per_emitter(events):
    """decoded events grouped by emitter, in emission order"""
    d = collections.defaultdict(list)
    for e in events:
        d[e[0]].append(e[1:])
    return dict(d)
