#!/usr/bin/env python3
"""oracle_leg.py : the AVM leg of the Uniswap V2 replay on avm-prover's oracle (go-algorand's evaluator over an
in-memory ledger, no LocalNet), the AVM counterpart of evm_leg.py.

  oracle_leg.py [--limit N] [--prover-root PATH] [--oracle PATH]     -> out/avm.jsonl

Deploy: every stand-in token, the factory and both routers are created and initialized (__postInit, EVM lifecycle
route) in a scratch ledger as the oracle's app 9001, then imported at their fixed app ids (common.address_map), as
the CCTP joint lane does. The factory's "__cp_UniswapV2Pair" box is seeded with the pair's compiled program (what
__provisionChildProg streams on chain); `new UniswapV2Pair()` then creates pairs as inner applications, numbered from
common.PAIR_COUNTER.

Replay: roots in order (common.translate), each at its block's mainnet timestamp; an EOA is its 32-byte replay
account, rekeyed to the outer app so the outer program's inner call carries it as Sender. The root runs as an
inner call from app 9001 in a 16-transaction group (budget pooling); box references are discovered from the
oracle's own panics. Mainnet-reverted roots are evaluated without committing. Account funding is environmental
(MBR is never a finding): every application account is seeded with FUNDING.
"""
from __future__ import annotations

import argparse
import hashlib
import json
import os
import pathlib
import re
import sys

from eth_abi import encode as abi_encode

HERE = pathlib.Path(__file__).resolve().parent
LANE = HERE.parent
sys.path.insert(0, str(HERE))
sys.path.insert(0, str(LANE))
import common as C  # noqa: E402
import lanes as L  # noqa: E402
from oracle_cctp_historical import flatten_inner_logs, outer_call  # noqa: E402

DEFAULT_PROVER_ROOT = LANE.parents[1] / "avm-prover"
FUNDING = 10 ** 12
RET_PREFIX = "151f7c75"
PAIR = "UniswapV2Pair"
FRAMES = 3                                       # re-entry frames per ReplayRouter (the branch's replay)
# An exact 160-bit identity (12 zero bytes ++ 20): the EVM profile has no msg.sender for any other account.
DEPLOYER = (bytes(12) + hashlib.sha256(b"univ2-deployer").digest()[-20:]).hex()


class Leg:
    def __init__(self, api, oracle_binary: pathlib.Path):
        self.api = api
        self.client = api.OracleClient(oracle_binary)
        self.world = api.OracleState()
        self.world.txn_counter = C.PAIR_COUNTER
        self.amap = C.AddressMap("avm")
        self.events = L.avm_events(L.evm_events(C.OUT))
        self.fac = self.amap.apps[C.FACTORY]

    # -- deployment ---------------------------------------------------------------------------------------------
    def artifact(self, name: str, sub: str | None = None) -> dict:
        d = C.OUT / "avm" / (sub or name)
        source = (d / f"{name}.approval.teal").read_text()
        lifecycle = (json.loads((d / "artifact-manifest.json").read_text()).get("lifecycle") or {}).get(name) or {}
        art = {"name": name, "source": source, "clear": (d / f"{name}.clear.teal").read_text(),
               "approval_size": (d / f"{name}.approval.bin").stat().st_size,
               "clear_size": (d / f"{name}.clear.bin").stat().st_size, "lifecycle": lifecycle, "dir": d}
        if (lifecycle.get("__postInit") or {}).get("completion") == "UpdateApplication":
            # --creation-runtime-separation: the runtime program __postInit installs
            # (the update carries the assembled program; the ledger then runs its source, which is what the import
            # at the app's id registers)
            runtime = f"{name}__runtime"
            art["runtime"] = {"source": (d / f"{runtime}.approval.teal").read_text(),
                              "clear": (d / f"{runtime}.clear.teal").read_text(),
                              "approval_program": (d / f"{runtime}.approval.bin").read_bytes(),
                              "clear_state_program": (d / f"{runtime}.clear.bin").read_bytes()}
        return art

    def app_spec(self, app_id: int, art: dict, creator: str, *, current=False) -> dict:
        return {"app": self.api.ORACLE_APP_ID if current else app_id, "creator": creator,
                "approval_source": art["source"], "clear_state_source": art["clear"],
                "global_num_uint": 32, "global_num_byteslice": 32, "extra_program_pages": 7}

    def run(self, state, name, source, **fields):
        """run_with_resources, with box READ budget re-provisioned on demand (oracle_cctp_historical)"""
        fields["version"] = 13
        response, record = self.api.run_with_resources(self.client, state, name, source, **fields)
        m = re.search(r"(?:read|write) budget exceeded \((\d+) > (\d+)\)", str(response.get("error") or ""))
        if response.get("result") == "PANIC" and m:
            extra = [("ff" * 7) + f"{k:02x}" for k in range((int(m.group(1)) + 2047) // 2048 + 1)]
            for key in extra:
                if key not in state.box_refs:
                    state.box_refs.append(key)
            response, record = self.api.run_with_resources(self.client, state, name, source, **fields)
        return response, record

    def initialize(self, app_id: int, art: dict, ctor_args: list[bytes] | None, *, delegate_program: bytes = b""):
        """create + __postInit as app 9001 in a scratch ledger, imported at `app_id`. A --delegatable program
        (delegate_program: its runtime-only program) is created by a fresh creator, its program streamed into
        "__cp_$delegate" through __provisionChildProg, and the creator rekeyed to the app for good, as
        framework/deploy.py does."""
        creator = hashlib.sha256(b"univ2-creator:" + app_id.to_bytes(8, "big")).hexdigest() \
            if delegate_program else self.api.CONTROLLER
        state = self.api.OracleState()
        state.register_application(self.app_spec(app_id, art, creator, current=True))
        state.balances[(self.api.CONTROLLER,)] = {"account": "app", "amount": FUNDING}
        state.balances[(creator,)] = {"account": creator, "amount": FUNDING}
        quota = (max(0, art["approval_size"] + art["clear_size"] - 4 * 2048) + 2047) // 2048
        # the designated deployer (the constructor's msg.sender) rides in Accounts when a fresh creator creates
        extra = {"accounts": [self.api.CONTROLLER]} if delegate_program else {}
        created, rec = self.run(state, f"create {art['name']}", art["source"], creating=True,
                                sender=creator, fee=8_000, box_refs=[""] * quota, **extra)
        if not state.carry(created):
            raise RuntimeError(f"{art['name']} creation failed: {rec}")
        final = created
        provision = art["lifecycle"].get("__provisionChildProg")
        for off in range(0, len(delegate_program), 1900):
            body = abi_encode(["bytes", "uint64", "uint64", "bytes"],
                              [b"__cp_$delegate", len(delegate_program), off, delegate_program[off:off + 1900]])
            final, rec = self.run(state, f"provision {art['name']}", art["source"], sender=creator, fee=16_000,
                                  app_args=[provision["selector"][2:], body.hex()],
                                  group=self.api.budget_group(), group_index=0)
            if not state.carry(final):
                raise RuntimeError(f"{art['name']} provisioning failed: {rec}")
        route = art["lifecycle"].get("__postInit")
        runtime = art.get("runtime")
        if route is not None:
            args = [route["selector"][2:]] + ([b.hex() for b in ctor_args] if ctor_args else [])
            # A creation program's __postInit is the UpdateApplication that installs its runtime program.
            install = ({"on_completion": 4, "update_approval_program": runtime["approval_program"].hex(),
                        "update_clear_state_program": runtime["clear_state_program"].hex()} if runtime else {})
            final, rec = self.run(state, f"initialize {art['name']}", art["source"], sender=self.api.CONTROLLER,
                                  fee=16_000, app_args=args, group=self.api.budget_group(), group_index=0, **install)
            if not state.carry(final):
                raise RuntimeError(f"{art['name']} initialization failed: {rec}")
        installed = {**art, "source": runtime["source"], "clear": runtime["clear"]} if runtime else art
        self.world.register_application({**self.app_spec(app_id, installed, creator), **L.creation_box_flags(art)})
        self.world.absorb_current_as(final, app_id)
        self.fund(self.api.app_address(app_id))
        if delegate_program:
            self.fund(creator)
            self.world.auth[(creator,)] = {"account": creator, "auth": self.api.app_address(app_id)}

    def fund(self, account: str):
        self.world.balances[(account,)] = {"account": account, "amount": FUNDING}

    def deploy(self):
        summary = json.loads(C.SUMMARY.read_text())
        at = self.amap.identity
        token = self.artifact("StandInERC20")
        for t in C.stand_in_tokens(summary):
            self.initialize(self.amap.apps[t], token, None)
        fac = self.artifact("UniswapV2Factory")
        self.initialize(self.fac, fac, [abi_encode(["address"], ["0x" + at(C.FEE_TO_SETTER).hex()])])
        # what __provisionChildProg streams into the factory's code box, the program the factory pins by hash
        key = f"__cp_{PAIR}".encode().hex()
        pair_program = (fac["dir"] / f"{PAIR}.approval.bin").read_bytes().hex()
        self.world.foreign_boxes[(self.fac, key)] = {"app": self.fac, "key": key, "bytes": pair_program}
        for r, name in ((C.ROUTER01, "UniswapV2Router01"), (C.ROUTER02, "UniswapV2Router02")):
            self.initialize(self.amap.apps[r], self.artifact(name),
                            [abi_encode(["address", "address"], ["0x" + at(C.FACTORY).hex(), "0x" + at(C.WETH9).hex()])])
        if C.CONTRACT_ROOTS:
            router = self.artifact("ReplayRouter")
            runtime = (router["dir"] / "ReplayRouter__runtime.approval.bin").read_bytes()
            for x in C.replay_routers(summary):
                app = self.amap.apps[x]
                self.initialize(app, router, None, delegate_program=runtime)
                for k in range(FRAMES):        # re-entered by the pairs' flash-swap callbacks
                    ok, response = self.call(DEPLOYER, app, bytes.fromhex("fffffffe"), set(), commit=True)
                    if not ok:
                        raise RuntimeError(f"frame {k + 1} of app {app}: {response.get('error')}")

    # -- calls --------------------------------------------------------------------------------------------------
    def call(self, sender: str, app_id: int, data: bytes, apps: set[int], *, commit: bool):
        w = self.world
        self.fund(sender)
        w.auth[(sender,)] = {"account": sender, "auth": "app"}
        args = [data[:4].hex(), data[4:].hex()]       # [selector, body] as the branch sends every call
        source = outer_call(app_id, args, self.api.app_address(app_id))
        response = self.with_resources(source, {app_id, *apps}, sender=sender, fee=100_000,
                                       group=self.api.budget_group(15), group_index=0)
        ok = response.get("result") == "ACCEPT"
        if ok and commit:
            before = set(w.app_params)
            w.carry(response)
            for app in set(w.app_params) - before:      # a new pair: environmental funding, as every app here
                self.fund(self.api.app_address(app))
        return ok, response

    def with_resources(self, source: str, apps: set[int], **fields) -> dict:
        """One call with the apps it names, the boxes, apps and accounts the oracle's panics ask for, and empty box
        references for I/O budget, packed over the group's 16 transactions (legacy references, group resource
        sharing). Every failed attempt is rolled back by the oracle."""
        apps, boxes, accounts, spare = sorted(apps), [], [], 0
        for _ in range(80):
            request = self.packed(source, apps, boxes, accounts, spare, fields)
            if request is None:
                return {"result": "PANIC", "error": "replay: the group cannot hold every resource reference"}
            response = self.client.run(request)
            err = str(response.get("error") or "")
            if response.get("result") != "PANIC":
                return response
            m = self.api.INVALID_BOX.search(err)
            if m and (int(m.group(2)), m.group(1).lower()) not in boxes:
                app = int(m.group(2))
                boxes.append((app, m.group(1).lower()))
                if app not in apps:
                    apps.append(app)
                continue
            if m:
                # the box is another app's: the error names the running app, and a re-entry frame reads its
                # family's boxes (A's "__ovsub" from a ReplayRouter's frame in a flash-swap callback). Offered
                # under every app the call reaches; the owner's reference is the one that serves.
                owners = [a for a in apps if (a, m.group(1).lower()) not in boxes]
                if owners:
                    boxes.extend((a, m.group(1).lower()) for a in owners)
                    continue
            m = re.search(r"unavailable App (\d+)", err, re.I)
            if m and int(m.group(1)) not in apps:
                apps.append(int(m.group(1)))
                continue
            m = re.search(r"unavailable Account ([A-Z2-7]{58})", err)
            if m:
                from algosdk import encoding
                acct = encoding.decode_address(m.group(1)).hex()
                if acct not in accounts:
                    accounts.append(acct)
                    continue
            m = re.search(r"(?:read|write) budget exceeded \((\d+) > (\d+)\)", err)
            if m:
                spare += (int(m.group(1)) - int(m.group(2)) + 2047) // 2048
                continue
            return response
        return response

    def packed(self, source, apps, boxes, accounts, spare, fields):
        """the request with its references spread over the group: per transaction at most 8 references, 4 of them
        accounts; a foreign box travels with its app"""
        bins = []
        for app in apps:
            names = [k for a, k in boxes if a == app]
            while True:
                bins.append({"foreign_apps": [app], "foreign_box_refs": [{"app": app, "key": k} for k in names[:7]]})
                names = names[7:]
                if not names:
                    break
        for k in range(0, spare, 8):
            bins.append({"box_refs": [("ff" * 7) + f"{j:02x}" for j in range(k, min(spare, k + 8))]})
        for acct in accounts:
            b = next((b for b in bins if len(b.get("accounts", [])) < 4
                      and sum(len(v) for v in b.values()) < 8), None)
            if b is None:
                b = {}
                bins.append(b)
            b.setdefault("accounts", []).append(acct)
        w = self.world
        w.foreign_apps, w.foreign_box_refs, w.box_refs = [], [], []
        request = w.request(source, version=13, **fields)
        group = request.get("group", [])
        if len(bins) > len(group) + 1:
            return None
        for key in ("foreign_apps", "foreign_box_refs", "box_refs", "accounts"):
            request.pop(key, None)
        if bins:
            request.update(bins[0])
        for sibling, resources in zip(group, bins[1:]):
            sibling.update(resources)
        return request

    def unit(self, u, commit: bool):
        kind, who, to, data, note = u
        to_app = int.from_bytes(to[12:], "big") if to[:12] == bytes(12) else None
        if to_app is None or (to_app not in self.amap.apps.values() and to_app not in self.pair_apps()):
            return False, {"skip": "target not deployed"}
        sender = C.eoa_key(who)[1] if kind == "eoa" else self.api.CONTROLLER
        ok, response = self.call(sender, to_app, data, self.named_apps(to_app, data), commit=commit)
        inner = response.get("inners_after") or []
        logs = [[e["app"], log] for e in flatten_inner_logs(inner) for log in e["logs"]]
        if not ok:
            return False, {"ok": False, "error": str(response.get("error") or response.get("result"))[:300],
                           "cost": self.cost(response)}
        top = inner[0].get("logs") or [] if inner else []
        ret = top[-1][8:] if top and top[-1].startswith(RET_PREFIX) else None
        if commit:
            self.learn_pairs(logs)
        return True, {"ok": True, "ret": ret, "logs": logs, "cost": self.cost(response)}

    def cost(self, response: dict) -> int | None:
        """the compiled programs' opcode cost in one call: the forwarding program and its budget siblings at 9001
        left out"""
        return L.program_cost(response, {self.api.ORACLE_APP_ID})

    def named_apps(self, to_app: int, data: bytes) -> set[int]:
        """the apps a call's calldata names (address words of deployed apps), the factory, and every pair of two named
        tokens: what a router or pair call reaches"""
        known = {*self.amap.apps.values(), *self.pair_apps()}
        named = {to_app, self.fac}
        for k in range(4, len(data) - 31):
            w = data[k:k + 32]
            if w[:24] == bytes(24) and int.from_bytes(w[24:], "big") in known:
                named.add(int.from_bytes(w[24:], "big"))
        ids = {self.amap.mainnet(C.app_identity(a)) for a in named}
        for t0 in ids:
            for t1 in ids:
                m = C.PAIR_BY_TOKENS.get((t0, t1))
                if m in self.amap.pairs:
                    named.add(int.from_bytes(bytes.fromhex(self.amap.pairs[m][2:])[12:], "big"))
        return named

    def pair_apps(self):
        return {int.from_bytes(bytes.fromhex(v[2:])[12:], "big") for v in self.amap.pairs.values()}

    def learn_pairs(self, logs):
        from algosdk import encoding
        b = lambda v: encoding.decode_address(v) if isinstance(v, str) else bytes(v)
        for app, data in logs:
            ev = L.avm_event(bytes.fromhex(data), self.events) if app == self.fac else None
            if not ev or ev[0] != "PairCreated":
                continue
            t0, t1, pair, _ = ev[1]
            self.amap.learn_pair(b(t0)[-20:], b(t1)[-20:], b(pair)[-20:])

    def root(self, i, r):
        try:
            pre, main_unit, post = C.translate(r, self.amap)
        except C.Skip as e:
            return {"i": i, "tx": r["tx"], "kind": r["kind"], "skip": str(e)}
        self.world.latest_timestamp = C.block_ts(r["block"])
        self.world.round = int(r["block"])
        out = {"i": i, "tx": r["tx"], "note": main_unit[4], "mainnet_ok": not r["root"].get("error"),
               "kind": r["kind"], "who": r["who"]}
        if pre:
            done = [self.unit(u, True) for u in pre]
            out["pre"] = [ok for ok, _ in done]
            out["pre_cost"] = [res.get("cost") for _, res in done]
        _, res = self.unit(main_unit, not r["root"].get("error"))
        if "skip" in res:
            return {"i": i, "tx": r["tx"], "kind": r["kind"], "skip": res["skip"]}
        out.update(res)
        if post:
            done = [self.unit(u, True) for u in post]
            out["post"] = [ok for ok, _ in done]
            out["post_cost"] = [res.get("cost") for _, res in done]
        return out


def main() -> int:
    ap = argparse.ArgumentParser()
    ap.add_argument("--limit", type=int)
    ap.add_argument("--prover-root", type=pathlib.Path,
                    default=pathlib.Path(os.environ.get("AVM_PROVER_ROOT") or DEFAULT_PROVER_ROOT))
    ap.add_argument("--oracle", type=pathlib.Path, default=os.environ.get("AVM_ORACLE_BIN"))
    a = ap.parse_args()
    api = L.prover_module(a.prover_root, "cctp_replay")
    leg = Leg(api, a.oracle or a.prover_root / "oracle" / "avmoracle")
    (C.OUT / "pairs_avm.json").unlink(missing_ok=True)
    leg.deploy()
    n = 0
    with (C.OUT / "avm.jsonl").open("w") as f:
        for i, r in C.load_roots(a.limit):
            f.write(json.dumps(leg.root(i, r)) + "\n")
            f.flush()
            n += 1
    leg.amap.save_pairs()
    L.dump_boxes(leg.world, C.OUT / "boxes_final.json")
    print(f"avm leg: {n} records, {len(leg.amap.pairs)} pairs", flush=True)
    return 0


if __name__ == "__main__":
    raise SystemExit(main())
