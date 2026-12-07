#!/usr/bin/env python3
"""AVM program sizes of upstream Solady 0.1.26 vs Paradigm's assembly-free port, per contract.

    python3 tests/solar/safe-solady/compare.py [--jobs 2] [--only Base64 ...] [--write | --check | --out FILE]

Compiles every harness (and contract mock) of manifest.json against both legs with puya-sol and prints
one row per contract: approval bytes and static TEAL instructions for each leg, and the safe/upstream
ratio. --write replaces sizes.txt, the committed table; --check fails when it differs from today's compile (its
compiler line aside). Compilation reuses tests/sizes/sizes.py (same
flags, backend cache, size accounting), so a row here equals what that tool would report.
"""
from __future__ import annotations

import argparse
import concurrent.futures
import json
import re
import shutil
import sys
import tempfile
from pathlib import Path

HERE = Path(__file__).resolve().parent
ROOT = HERE.parents[2]
sys.path.insert(0, str(ROOT / "tests/sizes"))
import sizes  # noqa: E402

LEGS = ("upstream", "safe")
# Solady is EVM code (uint160(address), addresses packed into slots): keep 160-bit addresses and the EVM ABI.
FLAGS = ("--contract-abi", "evm")
TABLE = HERE / "sizes.txt"


def units(only: set[str]) -> list[tuple[str, str, sizes.Unit]]:
    manifest = json.loads((HERE / "manifest.json").read_text())
    out = []
    for leg in LEGS:
        base = HERE / leg
        for lib in manifest["libraries"]:
            if not only or lib in only:
                source = HERE / "harness" / f"{lib}.sol"
                args = (*FLAGS, "--source", str(source), "--import-path", str(base), *sizes.self_calls([source]))
                out.append((lib, leg, sizes.Unit(f"{leg}/{lib}", args)))
        for name, spec in manifest["contracts"].items():
            if not only or name in only:
                source = base / spec["harness"]
                args = (*FLAGS, "--source", str(source), "--import-path", str(base), "--import-path", str(source.parent),
                        *sizes.self_calls([source]))
                out.append((name, leg, sizes.Unit(f"{leg}/{name}", args)))
    return out


def ratio(a: str, b: str) -> str:
    return f"{int(b) / int(a):.2f}" if a.isdigit() and b.isdigit() and int(a) else "-"


def main() -> int:
    ap = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    ap.add_argument("--jobs", type=int, default=2)
    ap.add_argument("--only", nargs="*", default=[])
    ap.add_argument("--timeout", type=int, default=900)
    group = ap.add_mutually_exclusive_group()
    group.add_argument("--write", action="store_true")
    group.add_argument("--check", action="store_true")
    group.add_argument("--out", type=Path)
    args = ap.parse_args()
    if (args.write or args.check) and args.only:
        ap.error("--write and --check need the whole corpus")
    compiler, puya = sizes.default_compiler(), sizes.default_puya()
    if puya is None:
        ap.error("no puya backend found (set PUYA_SOL_PUYA)")
    todo = units(set(args.only))
    identity = sizes.compiler_identity(compiler)
    cache = sizes.BackendCache(sizes.DEFAULT_BACKEND_CACHE_DIR, sizes.puya_signature(puya),
                               sizes.backend_wrapper_identity(compiler))
    rows: dict[tuple[str, str], dict[str, sizes.Row]] = {}
    failed: dict[tuple[str, str], str] = {}
    contracts = json.loads((HERE / "manifest.json").read_text())["contracts"]
    keep = {name: Path(spec["harness"]).stem for name, spec in contracts.items()}
    logs = ROOT / "build/solar-safe-solady/logs"
    shutil.rmtree(logs, ignore_errors=True)
    with tempfile.TemporaryDirectory(prefix="safe-solady-") as work, \
            concurrent.futures.ThreadPoolExecutor(args.jobs) as pool:
        futures = {pool.submit(sizes.compile_unit, unit, compiler, puya, Path(work), args.timeout, logs, None,
                               cache): (group, leg) for group, leg, unit in todo}
        for future in concurrent.futures.as_completed(futures):
            group, leg = futures[future]
            for row in future.result()[0]:
                if row.name == "*":  # the unit failed; its contracts read the status below
                    failed[(group, leg)] = row.approval
                    continue
                name = row.name.split("/")[-1]
                if group in keep and name != keep[group]:
                    continue  # another contract in the mock's file (Solady's Brutalizer)
                rows.setdefault((group, name), {})[leg] = row
            print(f"{leg}/{group} done", file=sys.stderr)

    for group, _ in failed:
        if not any(g == group for g, _ in rows):
            rows[(group, "*")] = {}
    lines = ["# AVM sizes: upstream Solady 0.1.26 vs paradigmxyz/solady feat/safe-solady-no-assembly",
             "# approval: assembled bytes; ops: static TEAL instructions (not runtime cost); x = safe/upstream",
             "# regenerate: python3 tests/solar/safe-solady/compare.py --write",
             f"# flags: {' '.join(FLAGS)} (plus tests/sizes RESEARCH_FLAGS)",
             f"# compiler: {json.dumps(identity, sort_keys=True)}",
             f"# {'group':<20} {'contract':<44} {'up':>7} {'safe':>7} {'x':>5} {'up_ops':>7} {'safe_ops':>8}"]
    for (group, name), legs in sorted(rows.items()):
        up, safe = legs.get("upstream"), legs.get("safe")
        ua = up.approval if up else failed.get((group, "upstream"), "MISSING")
        sa = safe.approval if safe else failed.get((group, "safe"), "MISSING")
        uo, so = (up.ops if up else "-"), (safe.ops if safe else "-")
        lines.append(f"{group:<22} {name:<44} {ua:>7} {sa:>7} {ratio(ua, sa):>5} {uo:>7} {so:>8}")
    errors = []
    for group, leg, unit in sorted(todo, key=lambda t: t[2].id):
        log = logs / f"{unit.id}.log"
        if log.is_file():
            first = next((line for line in log.read_text().splitlines() if "error:" in line), "?")
            errors.append(f"# {unit.id}: {re.sub(r'^.*?/(?=(src|test)/)', '', first)}")
    if errors:
        lines += ["#", "# failures (first error line):", *errors]
    text = "\n".join(lines) + "\n"
    if args.write:
        TABLE.write_text(text)
    elif args.check:
        def rows(table: str) -> list[str]:
            return [line for line in table.splitlines() if not line.startswith("# compiler:")]
        committed, current = rows(TABLE.read_text()), rows(text)
        if committed != current:
            changed = len(set(committed) ^ set(current))
            print(f"stale table: {TABLE.relative_to(ROOT)} ({changed} lines differ); run --write")
            return 1
        print(f"{TABLE.relative_to(ROOT)} is up to date")
    elif args.out:
        args.out.write_text(text)
    else:
        sys.stdout.write(text)
    return 0


if __name__ == "__main__":
    sys.exit(main())
