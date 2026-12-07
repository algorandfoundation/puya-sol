#!/usr/bin/env python3
"""evm_leg.py : the EVM leg of the Uniswap V2 oracle replay (py-evm, in memory; run with the EVM venv python).

  evm_leg.py [--limit N]                      -> out/evm.jsonl

The branch's evm_leg.py on the fixture: every contract at its replay identity (12 zero bytes ++ app id, common.py),
the 0.8 port's bytecode (build.py evm); EOAs as their replay identities; pairs where this leg's factory creates
them. Roots translated as on the AVM leg (common.translate), each mainnet block one EVM block at its mainnet
timestamp; a root's setup calls (pre) and trailing transfers (post) committed around it; mainnet-reverted roots
evaluated without committing. One JSON line per root: status, return data, logs as [address, topics, data].
"""
import json
import pathlib
import sys

from eth_abi import decode, encode

HERE = pathlib.Path(__file__).resolve().parent
sys.path.insert(0, str(HERE))
sys.path.append(str(HERE.parent))
from evmchain import Chain  # noqa: E402
import common as C  # noqa: E402
from lanes import record  # noqa: E402
import lanes as L  # noqa: E402

DEPLOYER = bytes.fromhex("48e516b34a1274f49457b9c6182097796d0498cb")     # deploys the other contracts
TX_GAS = 30_000_000
ROUTER_CALLER = bytes.fromhex("000000000000000000000000000000000000dead")


def genesis(amap: C.AddressMap):
    first = next(C.load_roots(1))[1]["block"]
    chain = Chain(C.block_ts(first) - 3600, gas_limit=10 ** 10)
    chain.fund(DEPLOYER)
    at = amap.identity

    def deploy(name, address, args=b""):
        comp = chain.create_at(at(address), bytes.fromhex(L.artifact(C.OUT, name)["bytecode"]) + args, DEPLOYER)
        assert not comp.is_error, (name, address, comp.error)
    summary = json.loads(C.SUMMARY.read_text())
    for t in C.stand_in_tokens(summary):
        deploy("StandInERC20", t)
    deploy("UniswapV2Factory", C.FACTORY, encode(["address"], [at(C.FEE_TO_SETTER)]))
    for r, name in ((C.ROUTER01, "UniswapV2Router01"), (C.ROUTER02, "UniswapV2Router02")):
        deploy(name, r, encode(["address", "address"], [at(C.FACTORY), at(C.WETH9)]))
    if C.CONTRACT_ROOTS:
        for x in C.replay_routers(summary):
            deploy("ReplayRouter", x)
    chain.mine()
    return chain


def learn(amap, logs, factory):
    """pairs this root created (PairCreated)"""
    pc = int.from_bytes(C.PAIR_CREATED, "big")
    for ad, topics, data in logs:
        if bytes(ad) == factory and topics and topics[0] == pc:
            pair, _ = decode(["address", "uint256"], bytes(data))
            amap.learn_pair(topics[1].to_bytes(32, "big")[12:], topics[2].to_bytes(32, "big")[12:],
                            bytes.fromhex(pair[2:]))


def main():
    import argparse
    ap = argparse.ArgumentParser()
    ap.add_argument("--limit", type=int)
    a = ap.parse_args()
    C.OUT.mkdir(parents=True, exist_ok=True)
    (C.OUT / "pairs_evm.json").unlink(missing_ok=True)
    amap = C.AddressMap("evm")
    factory = amap.identity(C.FACTORY)
    chain = genesis(amap)
    block, pending = None, False

    def send(unit, commit):
        kind, who, to, data, note = unit
        sender = C.eoa_key(who)[2] if kind == "eoa" else ROUTER_CALLER
        comp = (chain.transact if commit else chain.evaluate)(sender, to, data, 0, TX_GAS)
        if commit and not comp.is_error:
            learn(amap, comp.get_log_entries(), factory)
        return comp

    with (C.OUT / "evm.jsonl").open("w") as f:
        for i, r in C.load_roots(a.limit):
            if r["block"] != block:
                if pending:
                    chain.mine(); pending = False
                chain.set_time(C.block_ts(r["block"])); block = r["block"]
            try:
                pre, main_unit, post = C.translate(r, amap)
            except C.Skip as e:
                f.write(json.dumps({"i": i, "tx": r["tx"], "kind": r["kind"], "skip": str(e)}) + "\n")
                continue
            res = {"i": i, "tx": r["tx"], "kind": r["kind"], "who": r["who"], "note": main_unit[4]}
            if pre:
                res["pre"] = [not send(u, True).is_error for u in pre]
                pending = True
            evaluate = bool(r["root"].get("error"))
            comp = send(main_unit, not evaluate)
            pending = pending or not evaluate
            res.update(mainnet_ok=not evaluate, **record(comp))
            if post:
                res["post"] = [not send(u, True).is_error for u in post]
                pending = True
            f.write(json.dumps(res) + "\n")
        if pending:
            chain.mine()
    amap.save_pairs()
    print(f"evm leg: {sum(1 for _ in open(C.OUT / 'evm.jsonl'))} records, {len(amap.pairs)} pairs", flush=True)


if __name__ == "__main__":
    main()
