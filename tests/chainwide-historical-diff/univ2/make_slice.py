#!/usr/bin/env python3
"""make_slice.py : cut the Uniswap V2 replay's fixture from the chainwide-diff branch's fetched data.

  python3 make_slice.py SOURCE_DIR [--eoa-roots N] [--out fixture]
  python3 make_slice.py SOURCE_DIR --until-root I --pairs-of-roots I [I ...] --out fixture_flash

SOURCE_DIR is the branch's uniswap-v2-chaindiff/ (roots.jsonl.gz, cache/{pairs,block_ts,trees}.json[l], src_fetch/).
The slice is the history's first roots up to the N-th EOA root (contract roots inside it are kept: the replay
skips them on both legs until the oracle lane runs ReplayRouters). Writes fixture/: roots.jsonl.gz, pairs.json
(every pair created up to the slice's last block), block_ts.json, trees.jsonl (the slice's transactions),
summary.json (tokens, EOAs, integrators of the slice) and view_selectors.json. Re-run only to change the slice.

--pairs-of-roots cuts a pair-filtered slice instead: the history's roots up to --until-root that touch only the
pairs the given roots touch (their creations included), so a late root (a flash swap) replays without the rest of
the history. Both legs replay the same subset, so the comparison stays exact. The pool state is mainnet's only
when the chosen pairs' history is closed: no dropped transaction up to --until-root touches a chosen pair (the cut
reports it). --closed grows the chosen pairs until it is (every pair a transaction shares with a chosen one), and
--expect writes the given roots' mainnet outputs to expect.json (univ2/expect.py checks both legs against them).
"""
from __future__ import annotations

import argparse
import gzip
import json
import pathlib

from eth_utils import keccak

HERE = pathlib.Path(__file__).resolve().parent
WETH9 = "0xc02aaa39b223fe8d0a0e5c4f27ead9083c756cc2"
ROUTERS = {"0xf164fc0ec4e93095b804a4795bbe1e041497b92a", "0x7a250d5630b4cf539739df2c5dacb4c659f2488d"}


def touched_pairs(r: dict, pairs: dict, by_tokens: dict) -> set:
    """the pairs a root reaches: the pairs it or its actions call, and every pair of two tokens it names (a router
    path, addLiquidity's tokens)"""
    calls = [r["root"]] + r["actions"] + r.get("pre", []) + r.get("post", [])
    out = {c["to"].lower() for c in calls if c["to"].lower() in pairs}
    words = set()
    for c in calls:
        d = (c["input"] or "0x")[2:]
        words |= {"0x" + d[8 + k + 24:8 + k + 64] for k in range(0, len(d) - 8, 64) if d[8 + k:8 + k + 24] == "0" * 24}
    words |= {c["to"].lower() for c in calls}
    out |= {by_tokens[(t0, t1)] for t0 in words for t1 in words if (t0, t1) in by_tokens}
    # a router's ETH function names only the token: its pair with WETH (the ETH side) is reached too
    if any(c["to"].lower() in ROUTERS for c in calls):
        out |= {by_tokens[k] for t in words for k in ((t, WETH9), (WETH9, t)) if k in by_tokens}
    return out


def tree_pairs(src: pathlib.Path, txs: set, pairs: dict) -> dict:
    """tx -> the pairs its transfers into pairs (cache/trees.jsonl) pay: a transaction paying a chosen pair touches it"""
    out = {}
    for line in open(src / "cache" / "trees.jsonl"):
        t = json.loads(line)
        if t["tx"] not in txs:
            continue
        for x in t["xfers"]:
            d = x["input"][2:]
            a = "0x" + (d[8 + 24:8 + 64] if d[:8] == "a9059cbb" else d[8 + 64 + 24:8 + 128])
            if a in pairs:
                out.setdefault(t["tx"], set()).add(a)
    return out


def pair_filtered(src: pathlib.Path, all_pairs: list, until: int, keep_roots: set, closed: bool = False) -> list:
    pairs = {p["pair"]: p for p in all_pairs}
    by_tokens = {(p["token0"], p["token1"]): p["pair"] for p in all_pairs}
    history = []
    with gzip.open(src / "roots.jsonl.gz", "rt") as f:
        for i, line in enumerate(f):
            if i > until:
                break
            history.append(json.loads(line))
    # every root of a kept transaction or none: a transaction's roots share its transfers into pairs
    by_tx: dict = {}
    for r in history:
        by_tx.setdefault(r["tx"], []).append(r)
    paid = tree_pairs(src, set(by_tx), pairs)
    # a pair's creation is a factory frame inside its transaction (pos = block, txpos, trace address)
    created = {}
    for p in pairs.values():
        created.setdefault(tuple(p["pos"][:2]), set()).add(p["pair"])
    touched = {tx: set().union(*(touched_pairs(r, pairs, by_tokens) for r in rs)) | paid.get(tx, set())
               for tx, rs in by_tx.items()}
    chosen = set().union(*(touched_pairs(history[i], pairs, by_tokens) for i in keep_roots))
    while closed:
        grown = chosen.union(*(t for t in touched.values() if t & chosen))
        if grown == chosen:
            break
        chosen = grown
    keep = {tx for tx, t in touched.items() if t and t <= chosen}
    # each chosen pair's creating transaction, even when it also touches other pairs (those roots are skipped on
    # both legs): without it the pair never exists in the replay
    keep |= {r["tx"] for r in history if created.get((r["block"], r["txpos"]), set()) & chosen}
    dropped = sorted({tx for tx, t in touched.items() if t & chosen and tx not in keep})
    print(f"chosen pairs: {sorted(chosen)}; history closed: {'yes' if not dropped else 'NO'}"
          + (f" ({len(dropped)} dropped transactions touch them, e.g. {dropped[:3]})" if dropped else ""))
    return [r for r in history if r["tx"] in keep], chosen


def main() -> int:
    ap = argparse.ArgumentParser()
    ap.add_argument("source", type=pathlib.Path)
    ap.add_argument("--eoa-roots", type=int, default=300)
    ap.add_argument("--until-root", type=int)
    ap.add_argument("--pairs-of-roots", type=int, nargs="*")
    ap.add_argument("--closed", action="store_true")
    ap.add_argument("--expect", type=int, nargs="*", default=[])
    ap.add_argument("--out", default="fixture")
    a = ap.parse_args()
    src = a.source
    out = HERE / a.out
    all_pairs = json.loads((src / "cache" / "pairs.json").read_text())
    roots, eoa = [], 0
    if a.pairs_of_roots:
        roots, chosen = pair_filtered(src, all_pairs, a.until_root, set(a.pairs_of_roots), a.closed)
        eoa = sum(r["who"] == "eoa" for r in roots)
    else:
        with gzip.open(src / "roots.jsonl.gz", "rt") as f:
            for line in f:
                r = json.loads(line)
                if r["who"] == "eoa" and eoa >= a.eoa_roots:
                    break
                # never split a transaction: its roots share transfers (replay_common.attach_transfers)
                roots.append(r)
                eoa += r["who"] == "eoa"
        while roots and roots[-1]["who"] != "eoa" and len(roots) > 1 and roots[-1]["tx"] == roots[-2]["tx"]:
            roots.pop()
    last = roots[-1]["block"]
    txs = {r["tx"] for r in roots}
    # a pair-filtered slice deploys only its chosen pairs' tokens (no other pair is ever created)
    pairs = [p for p in all_pairs if p["block"] <= last and (not a.pairs_of_roots or p["pair"] in chosen)]
    ts = json.loads((src / "cache" / "block_ts.json").read_text())
    blocks = {str(r["block"]) for r in roots}
    trees = [line for line in open(src / "cache" / "trees.jsonl") if json.loads(line)["tx"] in txs]
    tokens = sorted({t for p in pairs for t in (p["token0"], p["token1"])} | {WETH9})
    eoas = sorted({r["root"]["from"].lower() for r in roots if r["who"] == "eoa"})
    integrators = sorted({r["root"]["from"].lower() for r in roots if r["who"] == "contract"})
    views = set()
    for p in sorted((src / "src_fetch").glob("*.json")):
        for x in json.loads(json.loads(p.read_text())["ABI"]):
            if x.get("type") == "function" and x.get("stateMutability") in ("view", "pure"):
                views.add(keccak(text=f"{x['name']}({','.join(i['type'] for i in x['inputs'])})")[:4].hex())
    out.mkdir(exist_ok=True)
    with gzip.open(out / "roots.jsonl.gz", "wt") as f:
        f.writelines(json.dumps(r) + "\n" for r in roots)
    (out / "pairs.json").write_text(json.dumps(pairs, indent=0))
    (out / "block_ts.json").write_text(json.dumps({b: ts[b] for b in sorted(blocks, key=int)}, indent=0))
    (out / "trees.jsonl").write_text("".join(trees))
    (out / "summary.json").write_text(json.dumps({"roots": len(roots), "last_block": last, "tokens": tokens,
                                                  "eoas": eoas, "integrators": integrators}, indent=0))
    (out / "view_selectors.json").write_text(json.dumps(sorted(views)))
    if a.expect:
        want = []
        with gzip.open(src / "roots.jsonl.gz", "rt") as f:
            for i, line in enumerate(f):
                if i > max(a.expect):
                    break
                if i in a.expect:
                    want.append(json.loads(line))
        (out / "expect.json").write_text(json.dumps([
            {"tx": r["tx"], "traceAddress": r["root"]["traceAddress"], "kind": r["kind"], "ok": not r["root"].get("error"),
             "output": r["root"]["output"]} for r in want], indent=1))
    print(f"{len(roots)} roots ({eoa} EOA) to block {last}; {len(pairs)} pairs, {len(tokens)} tokens, "
          f"{len(eoas)} EOAs, {len(integrators)} integrators, {len(trees)} trees")
    return 0


if __name__ == "__main__":
    raise SystemExit(main())
