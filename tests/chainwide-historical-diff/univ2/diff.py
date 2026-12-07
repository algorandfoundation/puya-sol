#!/usr/bin/env python3
"""diff.py : root-by-root diff of the Uniswap V2 oracle replay's two legs (out/evm.jsonl vs out/avm.jsonl); the
chainwide-diff branch's uniswap-v2-chaindiff/diff.py on this lane's outputs.

  diff.py [--evm out/evm.jsonl] [--avm out/avm.jsonl] [--out out/diff.json]

Per root: status (success / revert on each leg), the return data (EVM ABI on both legs: byte-equal) and the
events per emitting contract in emission order. EVM events are decoded from topics + data with the Solidity event
ABIs; AVM events are puya-sol's ARC-28 logs (4-byte selector ++ ARC-4 struct of every field), decoded with the
arc56 specs and folded to EVM values (two's-complement ints, 20-byte addresses; an indexed dynamic value is its
keccak hash, as the EVM topic). Both legs share one address space but for the pairs (created during the replay: an
EVM CREATE address, an AVM app id): each leg's pair identities (out/pairs_<leg>.json) read as the mainnet pair in
emitters, address values and address-word return data. A root's setup calls (pre) and trailing transfers (post)
must have the same statuses on both legs.
"""
import collections
import json
import os
import pathlib
import sys

HERE = pathlib.Path(__file__).resolve().parent
sys.path.insert(0, str(HERE))
sys.path.append(str(HERE.parent))
import common as C  # noqa: E402
from lanes import GROUP_LIMITS, decode_avm, decode_evm, per_emitter  # noqa: E402
import lanes as L  # noqa: E402


def pool_maps():
    """identity hex (0x + 40) -> mainnet pair, per leg"""
    out = {}
    for leg in ("evm", "avm"):
        p = C.OUT / f"pairs_{leg}.json"
        out[leg] = {v.lower(): k for k, v in (json.loads(p.read_text()) if p.exists() else {}).items()}
    return out


def norm_event(ev, pools):
    """a decoded event with this leg's pool identities read as mainnet pools"""
    def n(v):
        if isinstance(v, str) and len(v) == 42:
            return pools.get(v.lower(), v)
        if isinstance(v, list):
            return [n(x) for x in v]
        return v
    return [n(ev[0])] + [ev[1]] + [n(x) for x in ev[2:]]


def same_ret(he, hv, pe, pv):
    """return data equal word by word, where a word may be a pair identity on both legs naming the same mainnet pair
    (createPair, getPair, allPairs); a word that is a pair identity on one leg only is a value (an AVM pair identity
    is a small number: an amount can equal one)"""
    if len(he) != len(hv):
        return False
    pool = lambda w, m: m.get("0x" + w[24:]) if w[:24] == "0" * 24 else None
    return all(we == wv or (pool(we, pe) is not None and pool(we, pe) == pool(wv, pv))
               for we, wv in ((he[k:k + 64], hv[k:k + 64]) for k in range(0, len(he), 64)))


def main():
    import argparse
    ap = argparse.ArgumentParser()
    ap.add_argument("--evm", default=str(C.OUT / "evm.jsonl"))
    ap.add_argument("--avm", default=str(C.OUT / "avm.jsonl"))
    ap.add_argument("--out", default=str(C.OUT / "diff.json"))
    a = ap.parse_args()
    et = L.evm_events(C.OUT)
    at = L.avm_events(et)
    pm = pool_maps()
    by_name = {(e["name"], len(e["inputs"])): e for e in et.values()}
    evm = {}
    for line in open(a.evm):
        r = json.loads(line); evm[r["i"]] = r
    cats, examples, reent, depth = collections.Counter(), collections.defaultdict(list), collections.Counter(), \
        collections.Counter()
    depths = {}
    import gzip
    for k, line in enumerate(gzip.open(C.ROOTS, "rt")):
        depths[k] = json.loads(line).get("reentry")
    for line in open(a.avm):
        v = json.loads(line)
        i = v["i"]
        e = evm.get(i)
        if e is None:
            continue
        if v.get("skip") or e.get("skip"):
            cat = "skipped: " + (v.get("skip") or e.get("skip"))
        elif v.get("harness_error"):
            cat = "harness error"
        elif e["ok"] and not v["ok"] and any(t in (v.get("error") or "") for t in GROUP_LIMITS):
            # a root the AVM could not run within one group (mainnet-reverted ones are only evaluated: never
            # skipped on the EVM leg)
            cat = "AVM group limits (evaluated root)"
        elif e.get("pre") != v.get("pre") or e.get("post") != v.get("post"):
            cat = "setup calls differ"
        elif e["ok"] != v["ok"]:
            cat = f"status: evm {'ok' if e['ok'] else 'revert'}, avm {'ok' if v['ok'] else 'revert'}"
        elif not e["ok"]:
            cat = "both revert"
        else:
            de = [decode_evm(l, et) for l in e["logs"]]
            dv = [x for x in (decode_avm(l, at, by_name) for l in v["logs"]) if x]
            # pairs this root created: named by their tokens (a mainnet-reverted root's pairs are in no leg's map)
            pe, pv = dict(pm["evm"]), dict(pm["avm"])
            for evs, m in ((de, pe), (dv, pv)):
                for x in evs:
                    if x[1] == "PairCreated" and len(x[2]) == 4:
                        t0, t1, pair, _ = x[2]
                        # a token may itself be a pair (an LP token): named by its mainnet pair too
                        t0, t1 = (m.get(t.lower(), t) for t in (t0, t1))
                        m[pair.lower()] = f"pair({t0},{t1})"      # an evaluated root's identity is reused later
            if not same_ret(e.get("ret") or "", v.get("ret") or "", pe, pv):
                cat = "return data differs"
            else:
                ee = per_emitter(norm_event(x, pe) for x in de)
                ve = per_emitter(norm_event(x, pv) for x in dv)
                cat = "match" if ee == ve else "events differ"
        if v.get("enacted") and not cat.startswith(("skipped", "harness")):
            # failed on the AVM at the 4 KB argument limit (recorded under "enacted"), then rerun with its swap
            # callback data cut: the verdict is the rerun's
            cat = "AVM limit: swap data over 4 KB, enacted: " + cat
        cats[cat] += 1
        if cat not in ("match", "both revert") and len(examples[cat]) < int(os.environ.get("UNI_EXAMPLES", 20)):
            examples[cat].append({"i": i, "tx": v.get("tx"), "kind": v.get("kind"), "avm_error": v.get("error"),
                                  "evm_error": e.get("error")})
        reent[(v.get("kind"), cat == "match")] += 1
        depth[(depths.get(i), cat)] += 1
    res = {"categories": dict(cats.most_common()), "examples": examples,
           "by_kind": {f"{k} {'match' if m else 'other'}": n for (k, m), n in reent.most_common()},
           "by_reentry_depth": {f"depth {d}: {c}": n for (d, c), n in sorted(depth.items(), key=lambda kv: (kv[0][0] or 0, -kv[1]))}}
    pathlib.Path(a.out).write_text(json.dumps(res, indent=1, default=str))
    print(json.dumps(res["categories"], indent=1))
    print(json.dumps(res["by_reentry_depth"], indent=1))


if __name__ == "__main__":
    main()
