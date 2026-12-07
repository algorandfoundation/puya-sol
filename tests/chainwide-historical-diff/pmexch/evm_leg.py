#!/usr/bin/env python3
"""evm_leg.py : the EVM leg of the CTFExchange state-snapshot replay (py-evm in memory; run with the EVM venv python).

  evm_leg.py [--limit N]                      -> OUT/evm.jsonl

The stand-in, the CTF and the exchange at their replay identities (common.py; the exchange constructed with the
stand-in, the CTF and mainnet's two wallet factories), solc's bytecode (build.py evm). Then the pre-window storage
(fixture seed) and, before each transaction, its drift, written slot by slot (common.writes_before). Frames in
mainnet order, each mainnet block one EVM block at its mainnet timestamp, each frame a transaction from its own
msg.sender; a frame mainnet kept is committed, any other (a STATICCALL, a failed or undone frame) is evaluated on a
throwaway copy of the state. One JSON line per frame (status, return data, logs as [address, topics, data]), one per
transaction after its last frame ("storage": the words of every slot mainnet changed in it), and a final one
("final": every slot the window seeded, drifted or changed).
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

TX_GAS = 30_000_000


def main():
    import argparse
    from eth_abi import encode
    ap = argparse.ArgumentParser()
    ap.add_argument("--limit", type=int)
    a = ap.parse_args()
    frames = C.load_frames(a.limit)
    state = C.load_state()
    ident = C.Identity()
    consts = state["consts"]
    deployer = bytes.fromhex(C.EXCHANGE_CREATOR[2:])
    chain = Chain(frames[0]["ts"] - 3600, gas_limit=10 ** 10)
    chain.fund(deployer)
    ex_args = encode(["address"] * 4, ["0x" + C.app_identity(C.USDC_APP).hex(), "0x" + C.app_identity(C.CTF_APP).hex(),
                                       "0x" + consts["proxy_factory"][-40:], "0x" + consts["safe_factory"][-40:]])
    for acc, args in ((C.USDC, b""), (C.CTF, b""), (C.EXCHANGE, ex_args)):
        code = bytes.fromhex(L.artifact(C.OUT, C.NAMES[acc])["bytecode"]) + args
        comp = chain.create_at(ident.account(acc), code, deployer)
        assert not comp.is_error, (acc, comp.error)
    chain.mine()

    def write(items):
        vm = chain.chain.get_vm(chain.chain.header)
        for acc, slot, _box, _off, value in items:
            vm.state.set_storage(ident.account(acc), slot, int.from_bytes(value, "big"))
        chain._commit(vm)

    def read(items):
        vm = chain.chain.get_vm(chain.chain.header)
        return [[acc, C.slot_hex(slot), "%064x" % vm.state.get_storage(ident.account(acc), slot)]
                for acc, slot in items]

    C.OUT.mkdir(parents=True, exist_ok=True)
    block, pending, cur = None, False, None
    first = frames[0]["t"]
    with (C.OUT / "evm.jsonl").open("w") as f:
        def finish(t):
            f.write(json.dumps({"storage": t, "slots": read(C.post_slots(state, t, ident))}) + "\n")
        for fr in frames:
            if fr["t"] != cur:
                if cur is not None:
                    finish(cur)
                if fr["block"] != block:
                    if pending:
                        chain.mine()
                        pending = False
                    chain.set_time(fr["ts"])
                    block = fr["block"]
                cur = fr["t"]
                write(C.writes_before(state, cur, ident, cur == first))
            data = bytes.fromhex(fr["input"][2:])
            sender = bytes.fromhex(fr["from"][2:])
            commit = C.committed(fr)
            comp = (chain.transact if commit else chain.evaluate)(sender, ident.account(C.EXCHANGE), data, 0, TX_GAS)
            pending = pending or commit
            f.write(json.dumps({"i": fr["i"], "tx": fr["tx"], "kind": C.kind(fr), "committed": commit,
                                **record(comp)}) + "\n")
        if pending:
            chain.mine()
        finish(cur)
        f.write(json.dumps({"final": read(C.window_slots(state, ident, cur))}) + "\n")
    print(f"evm leg: {len(frames)} frames", flush=True)


if __name__ == "__main__":
    main()
