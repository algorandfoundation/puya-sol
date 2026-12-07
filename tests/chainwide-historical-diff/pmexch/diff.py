#!/usr/bin/env python3
"""diff.py : frame-by-frame diff of the CTFExchange replay's two legs (OUT/evm.jsonl vs OUT/avm.jsonl), plus the EVM
leg against mainnet.

  diff.py [--evm OUT/evm.jsonl] [--avm OUT/avm.jsonl] [--out OUT/diff.json]

Findings (the compiler under test, EVM leg vs AVM leg): per frame the status, the return data (EVM ABI on both legs:
byte-equal) and the events per emitting contract in emission order (exchange, CTF, stand-in; lanes.decode_evm /
decode_avm); per transaction the word of every slot mainnet changed in it; at the end every slot the window seeded,
drifted or changed (the AVM apps' other nonzero words, constructor leftovers, are counted apart). A frame the
AVM could not run within one group (lanes.GROUP_LIMITS) is a platform limit, reported apart.

Fidelity (the replay against mainnet, never a compiler finding): per frame the EVM leg's status against the frame's
mainnet outcome and its logs against mainnet's (contract addresses as replay identities); per transaction the EVM
leg's words against mainnet's post-state.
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

LIMIT_EXAMPLES = int(os.environ.get("PMEXCH_EXAMPLES", 20))


RESYNCED = {}


def load(path):
    frames, storage, final, avm_slots = {}, {}, None, None
    for line in open(path):
        r = json.loads(line)
        if "i" in r:
            frames[r["i"]] = r
        elif "storage" in r:
            storage[r["storage"]] = r["slots"]
            RESYNCED[path] = RESYNCED.get(path, 0) + bool(r.get("resynced"))
        elif "final" in r:
            final = r["final"]
        elif "avm_slots" in r:
            avm_slots = r["avm_slots"]
    return frames, storage, final, avm_slots


def main():
    import argparse
    ap = argparse.ArgumentParser()
    ap.add_argument("--evm", default=str(C.OUT / "evm.jsonl"))
    ap.add_argument("--avm", default=str(C.OUT / "avm.jsonl"))
    ap.add_argument("--out", default=str(C.OUT / "diff.json"))
    a = ap.parse_args()
    et = L.evm_events(C.OUT)
    at = L.avm_events(et)
    by_name = {(e["name"], len(e["inputs"])): e for e in et.values()}
    evm, estore, efinal, _ = load(a.evm)
    avm, astore, afinal, avm_slots = load(a.avm)
    frames = {f["i"]: f for f in C.load_frames(len(evm))}
    state = C.load_state()
    ident = C.Identity()
    cats, fid, sfid = collections.Counter(), collections.Counter(), collections.Counter()
    by_kind, sigtypes, events = collections.Counter(), collections.Counter(), collections.Counter()
    examples = collections.defaultdict(list)

    def example(key, item):
        if len(examples[key]) < LIMIT_EXAMPLES:
            examples[key].append(item)

    for i, e in sorted(evm.items()):
        v = avm.get(i)
        fr = frames[i]
        if v is None:
            cat = "missing on AVM leg"
        elif v.get("harness_error"):
            cat = "harness error"
        elif e["ok"] and not v["ok"] and any(t in (v.get("error") or "") for t in GROUP_LIMITS):
            cat = "AVM group limits"
        elif e["ok"] != v["ok"]:
            cat = f"status: evm {'ok' if e['ok'] else 'revert'}, avm {'ok' if v['ok'] else 'revert'}"
        elif not e["ok"]:
            cat = "both revert"
        elif (e.get("ret") or "") != (v.get("ret") or ""):
            cat = "return data differs"
        else:
            de = [decode_evm(x, et) for x in e["logs"]]
            dv = [x for x in (decode_avm(x, at, by_name) for x in v["logs"]) if x]
            cat = "match" if per_emitter(de) == per_emitter(dv) else "events differ"
            if cat == "match":
                for x in de:
                    events[f"{C.NAMES.get(next((k for k in C.KEPT if ident.addr_hex(k) == x[0]), ''), x[0])} {x[1]}"] += 1
            else:
                example("events differ", {"i": i, "evm": per_emitter(de), "avm": per_emitter(dv)})
        cats[cat] += 1
        by_kind[f"{e.get('kind')} {'committed' if e.get('committed') else 'evaluated'}: {cat}"] += 1
        for st in C.order_signature_types(fr):
            sigtypes[f"{['EOA', 'POLY_PROXY', 'POLY_GNOSIS_SAFE'][st] if st < 3 else st} ({cat})"] += 1
        if cat not in ("match", "both revert"):
            example(cat, {"i": i, "tx": fr["tx"], "kind": e.get("kind"), "avm_error": (v or {}).get("error"),
                          "evm_error": e.get("error"), "avm_resources": (v or {}).get("resources")})
        # fidelity: the EVM leg against mainnet
        if fr["undone"] and not fr["error"]:
            f = "rolled back on mainnet (evaluated)" + (": ok" if e["ok"] else ": reverts")
        elif e["ok"] != (not fr["error"]):
            f = f"status: mainnet {'ok' if not fr['error'] else 'revert'}, replay {'ok' if e['ok'] else 'revert'}"
        elif not e["ok"]:
            f = "both revert"
        else:
            out = (fr.get("output") or "0x")[2:]
            mine = [[x[0], [t.removeprefix("0x") for t in x[1]], x[2]] for x in e["logs"]]
            hist = [[ident.addr_hex(addr), [ident.rewrite_hex(t[2:]) for t in topics],
                     ident.rewrite_hex(data) if len(data) % 64 == 0 else data]
                    for addr, topics, data in fr["logs"]]
            if (e.get("ret") or "") != ident.rewrite_hex(out):
                f = "return data differs from mainnet"
            elif mine != hist:
                f = "logs differ from mainnet"
                example("fidelity: logs", {"i": i, "tx": fr["tx"], "replay": mine[:6], "mainnet": hist[:6]})
            else:
                f = "matches mainnet"
        fid[f] += 1
        if f not in ("matches mainnet", "both revert") and len(examples["fidelity: " + f]) < 10:
            examples["fidelity: " + f].append({"i": i, "tx": fr["tx"], "kind": e.get("kind"), "evm_error": e.get("error")})

    # storage: per transaction (EVM vs AVM, EVM vs mainnet), then the window's final words
    storage = collections.Counter()
    limited = {frames[i]["t"] for i, v in avm.items() if i in evm and evm[i]["ok"] and not v["ok"]
               and any(x in (v.get("error") or "") for x in GROUP_LIMITS)}
    for t, eslots in sorted(estore.items()):
        aslots = {(x[0], x[1]): x[2] for x in astore.get(t, [])}
        want = C.post_values(state, t, ident)
        for acc, slot, ev in eslots:
            av = aslots.get((acc, slot))
            same = av is not None and int(av, 16) == int(ev, 16)
            storage["tx slot match" if same else
                    "tx slot differs (platform-limited transaction)" if t in limited else "tx slot differs"] += 1
            if not same and t not in limited:
                example("tx slot differs", {"t": t, "contract": C.NAMES[acc], "slot": slot, "evm": ev, "avm": av})
            m = want.get((acc, int(slot, 16)))
            if m is not None:
                ok = m == int(ev, 16)
                sfid["tx slot as mainnet" if ok else "tx slot differs from mainnet"] += 1
                if not ok:
                    example("fidelity: storage", {"t": t, "tx": state["txns"][t]["hash"], "contract": C.NAMES[acc],
                                                  "slot": slot, "replay": ev, "mainnet": "%064x" % m})
    final = collections.Counter()
    if efinal is not None and afinal is not None:
        av = {(x[0], x[1]): int(x[2], 16) for x in afinal}
        for acc, slot, ev in efinal:
            same = av.get((acc, slot)) == int(ev, 16)
            final["window slot match" if same else "window slot differs"] += 1
            if not same:
                example("window slot differs", {"contract": C.NAMES[acc], "slot": slot, "evm": ev,
                                                "avm": "%064x" % av.get((acc, slot), 0)})
        covered = {(acc, int(slot, 16)) for acc, slot, _ in efinal}
        extra = [(acc, s, w) for acc, words in (avm_slots or {}).items() for s, w in words
                 if (acc, int(s, 16)) not in covered]
        final["AVM words outside the window's slots"] = len(extra)
        for acc, s, w in extra[:LIMIT_EXAMPLES]:
            example("AVM words outside the window's slots", {"contract": C.NAMES[acc], "slot": s, "word": w})
    findings = sum(n for k, n in cats.items() if k not in ("match", "both revert", "AVM group limits")) \
        + storage["tx slot differs"] + final["window slot differs"]
    res = {"frames": len(evm), "categories": dict(cats.most_common()), "findings": findings,
           "platform_limits": cats["AVM group limits"], "storage": dict(storage), "final_storage": dict(final),
           "avm_resynced_txns": RESYNCED.get(a.avm, 0),
           "events_compared": dict(events.most_common()), "signature_types": dict(sigtypes.most_common()),
           "by_kind": dict(sorted(by_kind.items())), "fidelity": dict(fid.most_common()),
           "storage_fidelity": dict(sfid), "examples": examples}
    pathlib.Path(a.out).write_text(json.dumps(res, indent=1, default=str))
    print(json.dumps({k: res[k] for k in ("frames", "categories", "findings", "platform_limits", "storage", "avm_resynced_txns",
                                          "final_storage", "signature_types", "fidelity", "storage_fidelity")},
                     indent=1))
    return 1 if findings else 0


if __name__ == "__main__":
    sys.exit(main())
