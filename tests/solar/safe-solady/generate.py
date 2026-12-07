#!/usr/bin/env python3
"""Vendors the two Solady legs and writes the shared harnesses.

    python3 tests/solar/safe-solady/generate.py --port <clone of paradigmxyz/solady> [--solc <solc>]

The port clone must be at PORT_COMMIT (branch feat/safe-solady-no-assembly). The upstream leg is the
Solady 0.1.26 archive that the port itself pins (benchmarks/checked/upstream-solady-0.1.26.json.gz), so
both legs are the sources the port was audited against.

Writes, replacing what is there:
  upstream/  the closure of the measured sources (and their mocks) from the 0.1.26 archive
  safe/      the same closure from the port
  harness/   one file per measured source, identical for both legs (see below)
  manifest.json  pins, per-file sha256, and every API with why it was or was not wrapped

A library's harness holds one contract wrapping every API (`<Lib>All`) and one contract per API
(`<Lib>__<name>`), so a size is both per library and per function. Each wrapper is an external function
that forwards its arguments to the library call; a storage parameter is a state variable of the
harness. A contract is measured through Solady's own mock (test/utils/mocks), or directly when it is
concrete and has no mock.
"""
from __future__ import annotations

import argparse
import gzip
import hashlib
import json
import posixpath
import re
import shutil
import subprocess
import sys
from pathlib import Path

HERE = Path(__file__).resolve().parent
PORT_COMMIT = "45e8ec9"
ARCHIVE = "benchmarks/checked/upstream-solady-0.1.26.json.gz"
DEFAULT_SOLC = Path.home() / ".solcx/solc-v0.8.37"

# Every src/ source the port leaves with no inline assembly at all, except Milady.sol (an
# import-everything index), ERC1967FactoryConstants (constants only) and the src/utils/g/ copies
# (the same libraries with file-level struct declarations).
LIBRARIES = ["Base58", "Base64", "DateTimeLib", "ECDSA", "EnumerableMapLib", "EnumerableSetLib",
             "FixedPointMathLib", "JSONParserLib", "LibBit", "LibBitmap", "LibMap", "LibPRNG", "LibRLP",
             "MerkleTreeLib", "SafeCastLib", "SemVerLib", "SignatureCheckerLib"]
# contract -> (its source, what the harness deploys: a mock under test/utils/mocks, or the contract)
CONTRACTS = {
    "ERC20": ("src/tokens/ERC20.sol", "test/utils/mocks/MockERC20.sol"),
    "ERC20Votes": ("src/tokens/ERC20Votes.sol", "test/utils/mocks/MockERC20Votes.sol"),
    "ERC2981": ("src/tokens/ERC2981.sol", "test/utils/mocks/MockERC2981.sol"),
    "ERC4626": ("src/tokens/ERC4626.sol", "test/utils/mocks/MockERC4626.sol"),
    "ERC6909": ("src/tokens/ERC6909.sol", "test/utils/mocks/MockERC6909.sol"),
    "WETH": ("src/tokens/WETH.sol", "src/tokens/WETH.sol"),
    "EIP712": ("src/utils/EIP712.sol", "test/utils/mocks/MockEIP712.sol"),
    "Initializable": ("src/utils/Initializable.sol", "test/utils/mocks/MockInitializable.sol"),
    "EnumerableRoles": ("src/auth/EnumerableRoles.sol", "test/utils/mocks/MockEnumerableRoles.sol"),
    "TimedRoles": ("src/auth/TimedRoles.sol", "test/utils/mocks/MockTimedRoles.sol"),
    "CallContextChecker": ("src/utils/CallContextChecker.sol", "test/utils/mocks/MockCallContextChecker.sol"),
    "UpgradeableBeacon": ("src/utils/UpgradeableBeacon.sol", "src/utils/UpgradeableBeacon.sol"),
}
# solc's legacy pipeline cannot encode a call with more word arguments (the port's benchmark bound).
MAX_WRAPPER_PARAMS = 12
ASSEMBLY = re.compile(r'\bassembly\s*(\("memory-safe"\)\s*)?\{')
IMPORT = re.compile(r'\bimport\s+(?:[^;]*?from\s+)?["\']([^"\']+)["\']')


def sha256(text: str) -> str:
    return hashlib.sha256(text.encode()).hexdigest()


def closure(read, roots: list[str]) -> dict[str, str]:
    out: dict[str, str] = {}
    pending = list(roots)
    while pending:
        path = pending.pop()
        if path in out:
            continue
        out[path] = read(path)
        for imp in IMPORT.findall(out[path]):
            pending.append(posixpath.normpath(posixpath.join(posixpath.dirname(path), imp))
                           if imp.startswith(".") else imp)
    return dict(sorted(out.items()))


def solc_ast(solc: Path, sources: dict[str, str]) -> dict:
    payload = {"language": "Solidity", "sources": {p: {"content": c} for p, c in sources.items()},
               "settings": {"outputSelection": {"*": {"": ["ast"]}}}}
    out = json.loads(subprocess.run([str(solc), "--standard-json"], input=json.dumps(payload),
                                    capture_output=True, text=True, check=True).stdout)
    errors = [e["formattedMessage"] for e in out.get("errors", []) if e["severity"] == "error"]
    if errors:
        raise SystemExit("\n".join(errors))
    return out["sources"]


def type_name(p: dict) -> str:
    return re.sub(r" (memory|calldata|storage)( (ref|pointer))?$", "", p["typeDescriptions"]["typeString"])


def solidity_type(name: str) -> str:
    return re.sub(r"^(struct|enum) ", "", name)


def apis(ast: dict, library: str) -> list[dict]:
    rows = []
    for node in ast["nodes"]:
        if node.get("nodeType") != "ContractDefinition" or node["name"] != library:
            continue
        for fn in node["nodes"]:
            if fn.get("nodeType") != "FunctionDefinition" or fn["visibility"] == "private":
                continue
            params = [(type_name(p), p["storageLocation"]) for p in fn["parameters"]["parameters"]]
            returns = [(type_name(p), p["storageLocation"]) for p in fn["returnParameters"]["parameters"]]
            rows.append({"name": fn["name"], "params": params, "returns": returns,
                         "mutability": fn["stateMutability"],
                         "signature": f"{fn['name']}({','.join(t for t, _ in params)})"})
    return rows


def recursive_structs(ast: dict) -> set[str]:
    """`struct L.S` type strings of structs that contain themselves (no ABI encoding, so no wrapper)."""
    edges: dict[str, set[str]] = {}
    for node in ast["nodes"]:
        for d in node.get("nodes", []) if node.get("nodeType") == "ContractDefinition" else [node]:
            if d.get("nodeType") == "StructDefinition":
                name = f"struct {node['name']}.{d['name']}" if node is not d else f"struct {d['name']}"
                edges[name] = {m for member in d["members"]
                               for m in re.findall(r"struct [\w.]+", member["typeDescriptions"]["typeString"])}
    def reaches(start: str) -> bool:
        seen, todo = set(), list(edges.get(start, ()))
        while todo:
            t = todo.pop()
            if t == start:
                return True
            if t not in seen:
                seen.add(t)
                todo += edges.get(t, ())
        return False
    return {name for name in edges if reaches(name)}


def unwrappable(row: dict, recursive: set[str]) -> str | None:
    for t, _ in row["params"] + row["returns"]:
        if t.startswith(("function ", "contract ", "mapping(")):
            return f"type {t}"
        if t.removesuffix("[]") in recursive:
            return f"recursive {t} (in either leg)"
    if any(loc == "storage" for _, loc in row["returns"]):
        return "returns a storage pointer"
    if sum(1 for _, loc in row["params"] if loc != "storage") > MAX_WRAPPER_PARAMS:
        return "too many parameters"
    if sum(1 for _, loc in row["params"] if loc == "storage") > 1:
        return "several storage parameters"
    return None


def wrapper(library: str, row: dict, fname: str, state: str | None) -> tuple[str, str]:
    """(state variable declaration, wrapper function) forwarding to `library.row`."""
    params, args, observed = [], [], []
    for i, (t, loc) in enumerate(row["params"]):
        if loc == "storage":
            args.append(state)
            continue
        params.append(f"{solidity_type(t)}{'' if loc == 'default' else ' ' + loc} a{i}")
        args.append(f"a{i}")
        if loc == "memory":
            observed.append((i, t))
    returns = [(solidity_type(t), loc) for t, loc in row["returns"]]
    call = f"{library}.{row['name']}({', '.join(args)})"
    if returns:
        body = f"return {call};"
    elif observed and not state:
        # An in-place update of a memory argument is the function's result: return it.
        returns = [(solidity_type(t), "memory") for _, t in observed]
        body = f"{call}; return ({', '.join(f'a{i}' for i, _ in observed)});"
    else:
        body = f"{call};"
    mutability = {"pure": " pure", "view": " view"}.get(row["mutability"], "")
    if state:
        mutability = " view" if row["mutability"] == "view" else ""
    rets = ", ".join(t + ("" if loc == "default" else " " + loc) for t, loc in returns)
    decl = ""
    if state:
        struct = next(solidity_type(t) for t, loc in row["params"] if loc == "storage")
        decl = f"    {struct} internal {state};\n"
    fn = (f"    function {fname}({', '.join(params)}) external{mutability}"
          f"{f' returns ({rets})' if rets else ''} {{ {body} }}\n")
    return decl, fn


def library_harness(library: str, path: str, rows: list[dict]) -> str:
    names: dict[str, int] = {}
    entries = []
    for row in rows:
        k = names.get(row["name"], 0)
        names[row["name"]] = k + 1
        entries.append((row, row["name"] if k == 0 else f"{row['name']}_{k}"))
    out = ["// SPDX-License-Identifier: MIT", "// Generated by tests/solar/safe-solady/generate.py; do not edit.",
           "pragma solidity ^0.8.4;", "", f'import "{path}";', ""]
    # One state variable per storage type: the APIs of a set share the set, as in a real contract.
    def state(row):
        t = next((solidity_type(t) for t, loc in row["params"] if loc == "storage"), None)
        return t and "s" + t.split(".")[-1]
    decls, fns = {}, []
    for row, fname in entries:
        d, f = wrapper(library, row, fname, state(row))
        decls[d] = None
        fns.append(f)
    out.append(f"contract {library}All {{\n{''.join(decls)}{''.join(fns)}}}\n")
    for row, fname in entries:
        d, f = wrapper(library, row, fname, state(row))
        out.append(f"contract {library}__{fname} {{\n{d}{f}}}\n")
    return "\n".join(out)


def main() -> int:
    ap = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    ap.add_argument("--port", type=Path, required=True)
    ap.add_argument("--solc", type=Path, default=DEFAULT_SOLC)
    args = ap.parse_args()
    port = args.port.resolve()
    head = subprocess.run(["git", "-C", str(port), "rev-parse", "HEAD"], capture_output=True, text=True,
                          check=True).stdout.strip()
    if not head.startswith(PORT_COMMIT):
        raise SystemExit(f"port clone is at {head[:12]}, expected {PORT_COMMIT}")
    archive = json.loads(gzip.decompress((port / ARCHIVE).read_bytes()))["sources"]

    lib_paths = {lib: f"src/utils/{lib}.sol" for lib in LIBRARIES}
    roots = list(lib_paths.values()) + sorted({p for pair in CONTRACTS.values() for p in pair})
    # The mocks are test code: both legs take upstream's, so a contract's harness is identical too.
    legs = {"upstream": closure(lambda p: archive[p]["content"], roots),
            "safe": closure(lambda p: archive[p]["content"] if p.startswith("test/")
                            else (port / p).read_text(), roots)}
    for lib, path in lib_paths.items():
        if ASSEMBLY.search(legs["safe"][path]):
            raise SystemExit(f"{path} has inline assembly in the port")
    for name, (path, _) in CONTRACTS.items():
        if ASSEMBLY.search(legs["safe"][path]):
            raise SystemExit(f"{path} has inline assembly in the port")

    for leg, sources in legs.items():
        shutil.rmtree(HERE / leg, ignore_errors=True)
        for path, content in sources.items():
            (HERE / leg / path).parent.mkdir(parents=True, exist_ok=True)
            (HERE / leg / path).write_text(content)
    shutil.copy(port / "LICENSE.txt", HERE / "LICENSE.txt")

    asts = {leg: solc_ast(args.solc, sources) for leg, sources in legs.items()}
    shutil.rmtree(HERE / "harness", ignore_errors=True)
    (HERE / "harness").mkdir()
    manifest = {"port": {"repo": "https://github.com/paradigmxyz/solady", "branch": "feat/safe-solady-no-assembly",
                         "commit": head},
                "upstream": {"version": "solady 0.1.26", "archive": ARCHIVE,
                             "archive_sha256": hashlib.sha256((port / ARCHIVE).read_bytes()).hexdigest()},
                "legs": {leg: {p: {"sha256": sha256(c), "assembly_blocks": len(ASSEMBLY.findall(c))}
                               for p, c in sources.items()} for leg, sources in legs.items()},
                "libraries": {}, "contracts": {}}
    recursive = {t for ast in asts.values() for src in ast.values() for t in recursive_structs(src["ast"])}
    for lib, path in lib_paths.items():
        up = {r["signature"]: r for r in apis(asts["upstream"][path]["ast"], lib)}
        safe = {r["signature"]: r for r in apis(asts["safe"][path]["ast"], lib)}
        wrapped, skipped = [], {}
        for sig in sorted(up):
            reason = None if sig in safe else "not in the port"
            if not reason and up[sig] != safe[sig]:
                reason = "declaration differs in the port"
            reason = reason or unwrappable(up[sig], recursive)
            if reason:
                skipped[sig] = reason
            else:
                wrapped.append(up[sig])
        for sig in sorted(set(safe) - set(up)):
            skipped[sig] = "only in the port"
        (HERE / "harness" / f"{lib}.sol").write_text(library_harness(lib, path, wrapped))
        manifest["libraries"][lib] = {"source": path, "wrapped": [r["signature"] for r in wrapped],
                                      "skipped": skipped}
    for name, (path, deploy) in CONTRACTS.items():
        manifest["contracts"][name] = {"source": path, "harness": deploy}
    (HERE / "manifest.json").write_text(json.dumps(manifest, indent=1) + "\n")
    n = sum(len(v["wrapped"]) for v in manifest["libraries"].values())
    s = sum(len(v["skipped"]) for v in manifest["libraries"].values())
    print(f"{len(LIBRARIES)} libraries: {n} APIs wrapped, {s} skipped; {len(CONTRACTS)} contracts", file=sys.stderr)
    return 0


if __name__ == "__main__":
    sys.exit(main())
