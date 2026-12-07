#!/usr/bin/env python3
"""diff.py : frame-by-frame diff of the ConditionalTokens replay's two legs (OUT/evm.jsonl vs OUT/avm.jsonl), plus
the EVM leg against mainnet.

  diff.py [--evm OUT/evm.jsonl] [--avm OUT/avm.jsonl] [--out OUT/diff.json]

Findings (the compiler under test, EVM leg vs AVM leg): per frame the status, the return data (EVM ABI on both
legs: byte-equal) and the events per emitting contract in emission order (CTF and collateral stand-ins). EVM events
are decoded from topics + data with the Solidity event ABIs; AVM events are puya-sol's ARC-28 logs (4-byte selector
++ ARC-4 struct of every field), decoded and folded to EVM values (20-byte addresses, an indexed dynamic value as
its keccak hash). The final-state probes (CTF balances, payout denominators, slot counts) compare return data.

Fidelity (the replay against mainnet, never a compiler finding): per frame the EVM leg's status against the
frame's mainnet outcome, its return data against mainnet's output and its CTF events against the CTF logs mainnet
emitted in that frame (position ids and the CTF / collateral addresses translated to the replay's identities).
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
    evm = {}
    eprobe = {}
    for line in open(a.evm):
        r = json.loads(line)
        if "probe" in r:
            eprobe[r["probe"]] = r
        else:
            evm[r["i"]] = r
    n = len(evm)
    frames = {f["i"]: f for f in C.load_frames(n)}
    amap = C.AddressMap(list(frames.values()))
    ctf = "0x" + C.app_identity(C.CTF_APP).hex()
    cats, fid, examples = collections.Counter(), collections.Counter(), collections.defaultdict(list)
    by_kind = collections.Counter()
    events_compared = collections.Counter()
    probes = collections.Counter()
    seen = set()
    for line in open(a.avm):
        v = json.loads(line)
        if "probe" in v:
            e = eprobe.get(v["probe"])
            if e is None:
                continue
            same = e["ok"] == v["ok"] and (not e["ok"] or e.get("ret") == v.get("ret"))
            probes["match" if same else "differs"] += 1
            if not same and len(examples["probe differs"]) < 20:
                examples["probe differs"].append({"probe": v["probe"], "evm": e.get("ret"), "avm": v.get("ret") or v.get("error")})
            continue
        i = v["i"]
        e = evm.get(i)
        if e is None:
            continue
        seen.add(i)
        fr = frames[i]
        if v.get("harness_error"):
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
            ee, ve = per_emitter(de), per_emitter(dv)
            cat = "match" if ee == ve else "events differ"
            if cat == "match":
                for x in de:
                    events_compared[("CTF " if x[0] == ctf else "collateral ") + x[1]] += 1
        cats[cat] += 1
        by_kind[f"{v.get('kind')} {'committed' if v.get('committed') else 'evaluated'}: {cat}"] += 1
        if cat not in ("match", "both revert") and len(examples[cat]) < int(os.environ.get("PMCTF_EXAMPLES", 20)):
            examples[cat].append({"i": i, "tx": v.get("tx"), "kind": v.get("kind"), "avm_error": v.get("error"),
                                  "evm_error": e.get("error")})
        # fidelity: the EVM leg against mainnet
        if fr["undone"] and not fr["error"]:
            f = "rolled back on mainnet (evaluated)" + (": ok" if e["ok"] else ": reverts")
        elif e["ok"] != (not fr["error"]):
            f = f"status: mainnet {'ok' if not fr['error'] else 'revert'}, replay {'ok' if e['ok'] else 'revert'}"
        elif not e["ok"]:
            f = "both revert"
        else:
            out = (fr.get("output") or "0x")[2:]
            if C.committed(fr) or fr["type"] == "STATICCALL":
                out = amap.rewrite_hex(out) if len(out) % 64 == 0 else out
            mine = [x for x in (decode_evm(l, et) for l in e["logs"]) if x[0] == ctf]
            hist = [decode_evm([ctf, [amap.rewrite_hex(t[2:]) for t in topics], amap.rewrite_hex(data) if len(data) % 64 == 0 else data], et)
                    for addr, topics, data in fr["logs"] if addr == C.CTF]
            if (e.get("ret") or "") != out:
                f = "return data differs from mainnet"
            elif mine != hist:
                f = "CTF events differ from mainnet"
            else:
                f = "matches mainnet"
        fid[f] += 1
        if f not in ("matches mainnet", "both revert") and len(examples["fidelity: " + f]) < 10:
            examples["fidelity: " + f].append({"i": i, "tx": fr["tx"], "kind": C.kind(fr), "evm_error": e.get("error")})
    findings = sum(n for k, n in cats.items() if k not in ("match", "both revert")) + probes["differs"]
    res = {"frames": len(seen), "categories": dict(cats.most_common()), "probes": dict(probes),
           "findings": findings, "events_compared": dict(events_compared.most_common()),
           "by_kind": dict(sorted(by_kind.items())), "fidelity": dict(fid.most_common()),
           "position_ids_mapped": len(amap.ids), "collaterals": amap.collaterals, "examples": examples}
    pathlib.Path(a.out).write_text(json.dumps(res, indent=1, default=str))
    print(json.dumps({k: res[k] for k in ("frames", "categories", "probes", "findings", "fidelity")}, indent=1))
    return 1 if findings else 0


if __name__ == "__main__":
    sys.exit(main())
