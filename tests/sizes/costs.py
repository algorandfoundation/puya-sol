#!/usr/bin/env python3
"""costs.py: the committed table of executed opcode costs, measured on the replay steps of
tests/chainwide-historical-diff/oracle_lane.sh.

  python3 tests/sizes/costs.py extract <kind> <file> <label>   rows of one replay step, to stdout
        kind: case   a case's avm_results.json (oracle_case.py: the deployment and every replayed call)
              cctp   oracle_cctp_historical.py --output (every historical call)
              univ2  univ2's avm.jsonl (every root's call, and the calls before and after it)
  python3 tests/sizes/costs.py --check <rows>    the rows against tests/sizes/opcode-costs.txt (exit 1 on a change)
  python3 tests/sizes/costs.py --write <rows>    tests/sizes/opcode-costs.txt from the rows
  python3 tests/sizes/costs.py --compare <old> <new>   two tables or row files, per lane

A row is `lane call result cost method`. The cost is the opcode cost the compiled programs executed in that call:
go-algorand's own count per program, which avm-prover's oracle reports per application (`app_costs`); the lanes'
forwarding and budget-helper programs are left out (lanes.program_cost). `deploy` is every call of the deployment
together. A cost is `-` when no program ran (a call the lane refused before the oracle). AVM execution is
deterministic, so for one compiler and one set of inputs every cost is the same in every run.
"""
from __future__ import annotations

import argparse
import json
import re
import sys
from pathlib import Path

TABLE = Path(__file__).resolve().parent / "opcode-costs.txt"
HEADER = ("# puya-sol executed opcode costs v1: the replay steps of tests/chainwide-historical-diff/oracle_lane.sh\n"
          "# cost: opcodes the compiled programs executed in the call (go-algorand's count per program, through\n"
          "#   avm-prover's oracle; the lanes' forwarding and budget-helper programs left out); deploy: the whole deployment\n"
          "# regenerate: LANE_OUT=<dir> bash tests/chainwide-historical-diff/oracle_lane.sh <tag>, then\n"
          "#   python3 tests/sizes/costs.py --write <dir>/costs-<tag>.txt\n")


def _cost(value, result: str, where: str) -> str:
    if value is None:
        if result == "ACCEPT":
            raise SystemExit(f"{where}: an accepted call without a cost: the oracle reports no app_costs "
                             "(build avm-prover's oracle with its cost tracer)")
        return "-"
    return str(int(value))


def extract(kind: str, path: Path, label: str) -> list[tuple[str, str, str, str, str]]:
    rows = []
    if kind == "case":
        costs = json.loads(path.read_text()).get("costs")
        if costs is None:
            raise SystemExit(f"{path}: no costs (written by an oracle_case.py that does not record them)")
        for call, c in costs.items():
            result = c.get("result") or "PANIC"
            rows.append((label, call, result, _cost(c.get("cost"), result, f"{path} {call}"), c.get("sig") or "-"))
    elif kind == "cctp":
        for r in json.loads(path.read_text()).get("results") or []:
            if r.get("status") == "not-replayed" or r.get("oracle_result") is None:
                continue
            result = r["oracle_result"]
            call = f"{r['tag']}:{r['case_index']}"
            if "cost" not in r:
                raise SystemExit(f"{path} {call}: no cost (an oracle_cctp_historical.py that does not record it)")
            rows.append((label, call, result, _cost(r.get("cost"), result, f"{path} {call}"), r.get("signature") or "-"))
    elif kind == "univ2":
        for line in path.read_text().splitlines():
            r = json.loads(line)
            if "skip" in r:
                continue
            result = "ACCEPT" if r.get("ok") else "FAIL"
            rows.append((label, str(r["i"]), result, _cost(r.get("cost"), result, f"{path} {r['i']}"),
                         r.get("note") or "-"))
            for part in ("pre", "post"):
                for k, (ok, cost) in enumerate(zip(r.get(part) or [], r.get(f"{part}_cost") or [])):
                    result = "ACCEPT" if ok else "FAIL"
                    rows.append((label, f"{r['i']}.{part}{k}", result,
                                 _cost(cost, result, f"{path} {r['i']}.{part}{k}"), "-"))
    else:
        raise SystemExit(f"unknown kind {kind!r}")
    seen = set()
    for row in rows:
        if row[:2] in seen:
            raise SystemExit(f"{path}: call {row[1]} appears twice")
        seen.add(row[:2])
    return rows


def _order(row) -> tuple:
    call = row[1]
    parts = tuple((0, int(p), "") if p.isdigit() else (1, 0, p) for p in re.split(r"(\d+)", call) if p)
    return (row[0], call != "deploy", parts)


def read_rows(path: Path) -> dict[tuple[str, str], tuple[str, str, str]]:
    out = {}
    for line in path.read_text().splitlines():
        if not line.strip() or line.startswith("#"):
            continue
        f = line.split(None, 4)
        if len(f) < 5:
            raise SystemExit(f"{path}: malformed row: {line!r}")
        if (f[0], f[1]) in out:
            raise SystemExit(f"{path}: {f[0]} {f[1]} appears twice")
        out[(f[0], f[1])] = (f[2], f[3], f[4])
    return out


def render(rows: dict) -> str:
    items = sorted(((k[0], k[1], *v) for k, v in rows.items()), key=_order)
    w0 = max([len(r[0]) for r in items] + [4])
    w1 = max([len(r[1]) for r in items] + [4])
    body = "".join(f"{r[0]:<{w0}}  {r[1]:<{w1}}  {r[2]:<6}  {r[3]:>8}  {r[4]}\n" for r in items)
    return HEADER + f"{'# lane':<{w0}}  {'call':<{w1}}  {'result':<6}  {'cost':>8}  method\n" + body


def compare(old: dict, new: dict) -> tuple[bool, str]:
    lines, changed = [], False
    for lane in sorted({k[0] for k in old} | {k[0] for k in new}):
        o = {k[1]: v for k, v in old.items() if k[0] == lane}
        n = {k[1]: v for k, v in new.items() if k[0] == lane}
        common = [c for c in o if c in n and o[c][1] != "-" and n[c][1] != "-"]
        before = sum(int(o[c][1]) for c in common)
        after = sum(int(n[c][1]) for c in common)
        up = [(int(n[c][1]) - int(o[c][1]), c) for c in common if int(n[c][1]) > int(o[c][1])]
        down = [(int(n[c][1]) - int(o[c][1]), c) for c in common if int(n[c][1]) < int(o[c][1])]
        status = [c for c in o if c in n and o[c][0] != n[c][0]]
        gone, added = sorted(set(o) - set(n)), sorted(set(n) - set(o))
        if up or down or status or gone or added or any(o[c][1] != n[c][1] for c in o if c in n):
            changed = True
        pct = f" ({100 * (after - before) / before:+.2f}%)" if before else ""
        line = (f"{lane}: {len(common)} calls, {before:,} -> {after:,} opcodes ({after - before:+,}){pct}; "
                f"costlier {len(up)}" + (f" (+{sum(d for d, _ in up):,}, at most +{max(up)[0]:,} at call {max(up)[1]})" if up else "")
                + f", cheaper {len(down)}" + (f" ({sum(d for d, _ in down):,}, at most {min(down)[0]:,} at call {min(down)[1]})" if down else ""))
        if status:
            line += f"; result changed at {len(status)} calls ({', '.join(status[:5])})"
        if gone or added:
            line += f"; calls only before {len(gone)}, only after {len(added)}"
        lines.append(line)
    return changed, "\n".join(lines)


def main() -> int:
    if len(sys.argv) > 1 and sys.argv[1] == "extract":
        if len(sys.argv) != 5:
            raise SystemExit("usage: costs.py extract <case|cctp|univ2> <file> <label>")
        for row in extract(sys.argv[2], Path(sys.argv[3]), sys.argv[4]):
            print("  ".join(row))
        return 0
    ap = argparse.ArgumentParser(description=__doc__.split("\n\n")[0])
    g = ap.add_mutually_exclusive_group(required=True)
    g.add_argument("--check", type=Path, metavar="ROWS")
    g.add_argument("--write", type=Path, metavar="ROWS")
    g.add_argument("--compare", type=Path, nargs=2, metavar=("OLD", "NEW"))
    a = ap.parse_args()
    if a.compare:
        _changed, text = compare(read_rows(a.compare[0]), read_rows(a.compare[1]))
        print(text)
        return 0
    rows = read_rows(a.check or a.write)
    if a.write:
        TABLE.write_text(render(rows))
        print(f"{TABLE.relative_to(TABLE.parents[2])}: {len(rows)} calls written")
        return 0
    changed, text = compare(read_rows(TABLE), rows)
    print(text)
    print(f"{TABLE.relative_to(TABLE.parents[2])} is {'NOT up to date' if changed else 'up to date'}")
    return 1 if changed else 0


if __name__ == "__main__":
    sys.exit(main())
