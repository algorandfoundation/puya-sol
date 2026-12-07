#!/usr/bin/env python3
"""evm_leg.py : the EVM leg of the ConditionalTokens replay (py-evm in memory; run with the EVM venv python).

  evm_leg.py [--limit N]                      -> OUT/evm.jsonl

The CTF and the collateral stand-ins at their replay identities (common.py), solc's bytecode (build.py evm). Frames
in mainnet order, each mainnet block one EVM block at its mainnet timestamp, each frame a transaction from its own
msg.sender; a frame mainnet kept is committed, any other (a STATICCALL, a failed or undone frame) is evaluated on a
throwaway copy of the state. One JSON line per frame (status, return data, logs as [address, topics, data]), then
one per final-state probe ("probe": label).
"""
import json
import pathlib
import sys

HERE = pathlib.Path(__file__).resolve().parent
sys.path.insert(0, str(HERE))
sys.path.append(str(HERE.parent / "univ2"))     # evmchain.py: the joint lanes' py-evm driver
sys.path.append(str(HERE.parent))
from evmchain import Chain  # noqa: E402
import common as C  # noqa: E402
from lanes import record  # noqa: E402
import lanes as L  # noqa: E402

DEPLOYER = bytes.fromhex("4df6f457ae69c9310fa34c4b64f15582ea6e1fc8")    # the CTF's mainnet creator
TX_GAS = 30_000_000


def main():
    import argparse
    ap = argparse.ArgumentParser()
    ap.add_argument("--limit", type=int)
    a = ap.parse_args()
    frames = C.load_frames(a.limit)
    amap = C.AddressMap(frames)
    chain = Chain(frames[0]["ts"] - 3600, gas_limit=10 ** 10)
    chain.fund(DEPLOYER)
    for name, app in [("ConditionalTokens", C.CTF_APP)] + [("CollateralStandIn", x) for x in amap.collaterals.values()]:
        comp = chain.create_at(C.app_identity(app), bytes.fromhex(L.artifact(C.OUT, name)["bytecode"]), DEPLOYER)
        assert not comp.is_error, (name, app, comp.error)
    chain.mine()
    C.OUT.mkdir(parents=True, exist_ok=True)
    block, pending = None, False
    ctf = C.app_identity(C.CTF_APP)
    with (C.OUT / "evm.jsonl").open("w") as f:
        for fr in frames:
            if fr["block"] != block:
                if pending:
                    chain.mine()
                    pending = False
                chain.set_time(fr["ts"])
                block = fr["block"]
            data = C.replay_input(fr, amap)
            sender = bytes.fromhex(fr["from"][2:])
            commit = C.committed(fr)
            comp = (chain.transact if commit else chain.evaluate)(sender, ctf, data, 0, TX_GAS)
            pending = pending or commit
            res = {"i": fr["i"], "tx": fr["tx"], "kind": C.kind(fr), "committed": commit, **record(comp)}
            f.write(json.dumps(res) + "\n")
        if pending:
            chain.mine()
        for label, to, data in C.probes(frames, amap):
            comp = chain.call(to, data)
            f.write(json.dumps({"probe": label, **record(comp)}) + "\n")
    print(f"evm leg: {len(frames)} frames", flush=True)


if __name__ == "__main__":
    main()
