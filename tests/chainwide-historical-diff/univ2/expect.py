#!/usr/bin/env python3
"""expect.py : both legs against mainnet for the roots a fixture's expect.json names (make_slice.py --expect).

  expect.py [-v]                              (UNI_FIXTURE / UNI_OUT as the other scripts; no expect.json: nothing to do)

diff.py compares the legs with each other; this checks that they also reproduce mainnet where the slice's state is
mainnet's (a pair-filtered slice whose pairs' history is closed): each named root has mainnet's status on both legs,
and its return data, read back to mainnet addresses (stand-in tokens, EOAs, this leg's pairs), equals mainnet's
output word for word. A contract root's return is its ReplayRouter run's `bytes` (the root's own return data).
A pair's getReserves equal to mainnet's (reserves and blockTimestampLast) proves the flash swap after it ran on
mainnet's reserves: its K check is mainnet's. Exit status 1 on any mismatch.
"""
import json
import sys
import pathlib

from eth_abi import decode

HERE = pathlib.Path(__file__).resolve().parent
sys.path.insert(0, str(HERE))
import common as C  # noqa: E402

VERBOSE = "-v" in sys.argv[1:]


def mainnet_words(ret: bytes, amap: C.AddressMap) -> str:
    out = bytearray(ret)
    for k in range(0, len(out) - 31, 32):
        w = bytes(out[k:k + 32])
        if w[:12] == bytes(12) and any(w[12:]):
            m = amap.mainnet(w[12:])
            out[k + 12:k + 32] = bytes.fromhex(m[2:])
    return "0x" + out.hex()


def main() -> int:
    path = C.FIXTURE / "expect.json"
    if not path.exists():
        return 0
    want = json.loads(path.read_text())
    index = {(r["tx"], tuple(r["root"]["traceAddress"] or [])): (i, r) for i, r in C.load_roots()}
    legs = {}
    for leg in ("evm", "avm"):
        recs = {x["i"]: x for x in map(json.loads, open(C.OUT / f"{leg}.jsonl"))}
        legs[leg] = (recs, C.AddressMap(leg))
    bad = 0
    for w in want:
        i, r = index[(w["tx"], tuple(w["traceAddress"] or []))]
        for leg, (recs, amap) in legs.items():
            x = recs.get(i, {})
            why = None
            if "skip" in x or not x:
                why = f"not replayed ({x.get('skip')})"
            elif x["ok"] != w["ok"]:
                why = f"status {x['ok']} (mainnet {w['ok']}): {x.get('error')}"
            elif w["ok"]:
                ret = bytes.fromhex(x.get("ret") or "")
                if r["who"] == "contract":
                    ret = decode(["bytes"], ret)[0]
                got = mainnet_words(ret, amap)
                if got != (w["output"] or "0x"):
                    why = f"return {got} (mainnet {w['output']})"
            bad += why is not None
            if why or VERBOSE:
                print(f"root {i} {w['kind']} [{leg}]: {why or 'mainnet status and return data'}")
    print(f"mainnet ({C.FIXTURE.name}/expect.json): {len(want)} roots x 2 legs, mismatches: {bad}")
    return 1 if bad else 0


if __name__ == "__main__":
    raise SystemExit(main())
