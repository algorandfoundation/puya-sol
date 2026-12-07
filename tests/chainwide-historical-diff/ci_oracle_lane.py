#!/usr/bin/env python3
"""CI entry point for the chainwide diff on the oracle lane (no LocalNet).

Replays each tracked case through avm-prover's oracle (`oracle_case.py`), diffs
it against the recorded EVM leg (`differ.py`) and fails when any REAL divergence
bucket is non-zero, a coverage bucket exceeds its recorded allowance, a case
replays fewer txns than its recorded floor, selftest's map-shape check fails,
or a case could not be replayed at all.

    python3 ci_oracle_lane.py [--prover-root DIR] [--oracle BIN] [tag ...]

Cases default to the ones whose inputs are tracked in git (see .gitignore):
selftest, vanry, eul and pol.
"""
from __future__ import annotations
import argparse
import json
import os
import subprocess
import sys
import time
from pathlib import Path

HERE = Path(__file__).resolve().parent
# tag -> extra oracle_case.py arguments (the compile mode must match the EVM run)
# Slot storage is the only model: every case reads storage with the slot reader.
DEFAULT_CASES = {
    "selftest": [],
    "pol": [],
    "vanry": [],
    "eul": [],
}
# Recorded replay floors (replayed/window). Low ratios are closed-world skips
# (calls into contracts outside the case), fixed by the tracked EVM leg.
MIN_REPLAYED = {"selftest": 17, "pol": 21, "vanry": 9, "eul": 245}
# Coverage buckets = state NOT compared; a green REAL count over them is vacuous.
# Gated at zero beyond per-case recorded allowances (sized in slots/boxes/maps).
COVERAGE_BUCKETS = ("storage_maps_unavailable", "storage_maps_uncompared",
                    "storage_boxes_unattributed", "storage_blind_slots",
                    "probe_platform_limits")
COVERAGE_ALLOW: dict[str, dict[str, int]] = {}
sys.path.insert(0, str(HERE))
from differ import _REAL_BUCKETS as REAL_BUCKETS  # noqa: E402  (the differ's own definition)


def _size(entries: list) -> int:
    n = 0
    for e in entries:
        v = e.get("slots") or e.get("boxes") or e.get("maps") or 1
        n += len(v) if isinstance(v, list) else int(v)
    return n


def gate(tag: str, report: dict, case_dir: Path) -> list[str]:
    """Coverage, replay-floor and selftest failures for one case's report."""
    out = []
    findings, allow = report.get("findings") or {}, COVERAGE_ALLOW.get(tag, {})
    for k in COVERAGE_BUCKETS:
        if _size(findings.get(k) or []) > allow.get(k, 0):
            out.append(f"{tag}: coverage {k}={_size(findings[k])} > {allow.get(k, 0)}")
    if int(report.get("replayed") or 0) < MIN_REPLAYED.get(tag, 1):
        out.append(f"{tag}: replayed {report.get('replayed')} < floor {MIN_REPLAYED.get(tag, 1)}")
    if tag == "selftest":
        import selftest
        try:
            bad = selftest.check(case_dir)
        except (KeyError, OSError, ValueError) as error:
            bad = f"{type(error).__name__}: {error}"
        if bad:
            out.append(f"{tag}: selftest.check() failed ({bad})")
    return out


def run(cmd: list[str]) -> int:
    print("$", " ".join(cmd), flush=True)
    return subprocess.call(cmd, cwd=HERE)


def main() -> int:
    parser = argparse.ArgumentParser(description=__doc__.split("\n\n")[0])
    parser.add_argument("--prover-root", default=os.environ.get("AVM_PROVER_ROOT"))
    parser.add_argument("--oracle", default=os.environ.get("AVM_ORACLE_BIN"))
    parser.add_argument("tags", nargs="*")
    args = parser.parse_args()
    tags = args.tags or list(DEFAULT_CASES)
    extra: list[str] = []
    if args.prover_root:
        extra += ["--prover-root", args.prover_root]
    if args.oracle:
        extra += ["--oracle", args.oracle]

    failures: list[str] = []
    summary: list[tuple[str, str]] = []
    for tag in tags:
        case_dir = HERE / "cases" / tag
        if not (case_dir / "case.json").exists():
            failures.append(f"{tag}: missing cases/{tag}/case.json")
            continue
        started = time.time()
        rc = run([sys.executable, "oracle_case.py", str(case_dir),
                  *DEFAULT_CASES.get(tag, []), *extra])
        if rc != 0:
            failures.append(f"{tag}: oracle_case.py exited {rc}")
            continue
        rc = run([sys.executable, "differ.py", str(case_dir)])
        if rc != 0:
            failures.append(f"{tag}: differ.py exited {rc}")
            continue
        report = json.loads((case_dir / "report.json").read_text())
        counts = report.get("counts") or {}
        real = {k: int(counts.get(k, 0) or 0) for k in REAL_BUCKETS}
        total_real = sum(real.values())
        replayed = report.get("replayed", "?")
        line = (f"{tag}: replayed={replayed} real={total_real} "
                f"({', '.join(f'{k}={v}' for k, v in real.items() if v)}) "
                f"{time.time() - started:.0f}s")
        summary.append((tag, line))
        if total_real:
            failures.append(line)
        elif not counts:
            failures.append(f"{tag}: report.json has no counts (keys: {sorted(report)[:8]})")
        failures += gate(tag, report, case_dir)

    print("\n== oracle lane summary")
    for _, line in summary:
        print("  ", line)
    if failures:
        print("\n== FAILURES")
        for f in failures:
            print("  ", f)
        return 1
    print("  ✅ no real divergences")
    return 0


if __name__ == "__main__":
    sys.exit(main())
