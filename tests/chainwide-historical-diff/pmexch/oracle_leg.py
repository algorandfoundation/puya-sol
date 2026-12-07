#!/usr/bin/env python3
"""oracle_leg.py : the AVM leg of the CTFExchange state-snapshot replay on avm-prover's oracle (go-algorand's evaluator
over an in-memory ledger, no LocalNet), the AVM counterpart of evm_leg.py.

  oracle_leg.py [--limit N] [--prover-root PATH] [--oracle PATH]     -> OUT/avm.jsonl

Deploy (univ2/oracle_leg.py's way): the stand-in (app 20002), the CTF (20003) and the exchange (20001) are each
created and initialized (__postInit) as app 9001 in a scratch ledger that already holds the apps deployed before
them, then imported at their ids. The exchange is --delegatable: a fresh creator creates it, its runtime program is streamed into
"__cp_$delegate", the creator is rekeyed to it, and re-entry frames are set up (router case 0xfffffffe) for the
CTF's onERC1155Received callbacks.

State: the fixture's seed and each transaction's drift are written into the apps' boxes (docs/storage-format.md:
a page box named by the slot with its low 6 bits cleared, word k of its 64 at 32 * k once the box is
read back from word 0).

Replay: frames in order, each at its block's mainnet timestamp; the sender is its 32-byte replay account (12 derived
bytes ++ the mainnet address), rekeyed to the outer app 9001, whose program makes the frame an inner call (on a
budget error, after `AMPLIFY` OpUp inner calls to a trivial helper app). The group is 16 transactions; box, app and
account references the oracle's panics ask for are packed over them. Mainnet-kept frames commit, others evaluate.
"""
from __future__ import annotations

import argparse
import copy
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
from chd_box_source import OracleBoxSource, slot_map_from_boxes  # noqa: E402
from oracle_cctp_historical import flatten_inner_logs  # noqa: E402

DEFAULT_PROVER_ROOT = LANE.parents[1] / "avm-prover"
FUNDING = 10 ** 12
RET_PREFIX = "151f7c75"
FRAMES = 3                                       # re-entry frames of the exchange
AMPLIFY = (0, 110, 160, 195, 220, 240)           # OpUp inner calls per attempt, on budget errors (+700 each)
MAX_ARG = 4096                                   # one ApplicationArgs entry
INNER = re.compile(r"too many inner transactions")
HELPER_APP = 8001
HELPER_TEAL = "#pragma version 13\nint 1\n"
DEPLOYER = hashlib.sha256(b"pmexch-deployer").hexdigest()
BUDGET = re.compile(r"dynamic cost budget exceeded|cost budget", re.I)


def outer_program(app_id: int, args: list[str], amplify: int) -> str:
    opup = ""
    if amplify:
        opup = f"""int {amplify}
store 0
opup:
load 0
bz opup_done
itxn_begin
int appl
itxn_field TypeEnum
int {HELPER_APP}
itxn_field ApplicationID
int 0
itxn_field Fee
itxn_submit
load 0
int 1
-
store 0
b opup
opup_done:
"""
    fields = "".join(f"byte 0x{arg}\nitxn_field ApplicationArgs\n" for arg in args)
    return f"""#pragma version 13
{opup}itxn_begin
int appl
itxn_field TypeEnum
int {app_id}
itxn_field ApplicationID
txn Sender
itxn_field Sender
{fields}int 0
itxn_field Fee
itxn_submit
int 1
return
"""


class Leg:
    def __init__(self, api, oracle_binary: pathlib.Path):
        self.api = api
        self.client = api.OracleClient(oracle_binary)
        self.world = api.OracleState()
        self.ident = C.Identity()
        self.apps = sorted(C.APPS.values())
        self.world.register_application({"app": HELPER_APP, "creator": api.CONTROLLER, "approval_source": HELPER_TEAL,
                                         "clear_state_source": HELPER_TEAL})
        self.stats = {"calls": 0, "attempts": 0, "amplified": 0, "box_refs_max": 0}

    # -- deployment ---------------------------------------------------------------------------------------------
    def artifact(self, name: str) -> dict:
        d = C.OUT / "avm" / name
        manifest = json.loads((d / "artifact-manifest.json").read_text())
        lifecycle = (manifest.get("lifecycle") or {}).get(name) or {}
        return {"name": name, "source": (d / f"{name}.approval.teal").read_text(),
                "clear": (d / f"{name}.clear.teal").read_text(),
                "approval_size": (d / f"{name}.approval.bin").stat().st_size,
                "clear_size": (d / f"{name}.clear.bin").stat().st_size, "lifecycle": lifecycle, "dir": d}

    def app_spec(self, app_id: int, art: dict, creator: str, *, current=False) -> dict:
        return {"app": self.api.ORACLE_APP_ID if current else app_id, "creator": creator,
                "approval_source": art["source"], "clear_state_source": art["clear"],
                "global_num_uint": 32, "global_num_byteslice": 32, "extra_program_pages": 7}

    def run(self, state, name, source, **fields):
        fields["version"] = 13
        response, record = self.api.run_with_resources(self.client, state, name, source, **fields)
        m = re.search(r"(?:read|write) budget exceeded \((\d+) > (\d+)\)", str(response.get("error") or ""))
        if response.get("result") == "PANIC" and m:
            for k in range((int(m.group(1)) + 2047) // 2048 + 1):
                key = ("ff" * 7) + f"{k:02x}"
                if key not in state.box_refs:
                    state.box_refs.append(key)
            response, record = self.api.run_with_resources(self.client, state, name, source, **fields)
        return response, record

    def scratch(self):
        """a ledger holding the deployed apps (their programs and state), for the next app's initialization"""
        s = self.api.OracleState()
        w = self.world
        for app, spec in w.app_params.items():
            s.register_application(copy.deepcopy(spec))
        s.foreign_globals = copy.deepcopy(w.foreign_globals)
        s.foreign_boxes = copy.deepcopy(w.foreign_boxes)
        s.balances = copy.deepcopy(w.balances)
        s.auth = copy.deepcopy(w.auth)
        return s

    def initialize(self, app_id: int, art: dict, ctor_args: bytes | None, *, delegate_program: bytes = b""):
        creator = hashlib.sha256(b"pmexch-creator:" + app_id.to_bytes(8, "big")).hexdigest() \
            if delegate_program else self.api.CONTROLLER
        state = self.scratch()
        state.register_application(self.app_spec(app_id, art, creator, current=True))
        state.balances[(self.api.CONTROLLER,)] = {"account": "app", "amount": FUNDING}
        state.balances[(creator,)] = {"account": creator, "amount": FUNDING}
        quota = (max(0, art["approval_size"] + art["clear_size"] - 4 * 2048) + 2047) // 2048
        extra = {"accounts": [self.api.CONTROLLER]} if delegate_program else {}
        created, rec = self.run(state, f"create {art['name']}", art["source"], creating=True,
                                sender=creator, fee=8_000, box_refs=[""] * quota, **extra)
        if not state.carry(created):
            raise RuntimeError(f"{art['name']} creation failed: {rec}")
        final = created
        provision = art["lifecycle"].get("__provisionChildProg")
        # the program box's whole size counts against the group's box I/O budget (1 KiB per reference): empty
        # references on the budget siblings
        quota_group = self.api.budget_group()
        for k, sibling in enumerate(quota_group):
            sibling["box_refs"] = [("ee" * 7) + f"{8 * k + j:02x}" for j in range(8)]
        for off in range(0, len(delegate_program), 1900):
            body = abi_encode(["bytes", "uint64", "uint64", "bytes"],
                              [b"__cp_$delegate", len(delegate_program), off, delegate_program[off:off + 1900]])
            final, rec = self.run(state, f"provision {art['name']}", art["source"], sender=creator, fee=16_000,
                                  app_args=[provision["selector"][2:], body.hex()],
                                  group=copy.deepcopy(quota_group), group_index=0)
            if not state.carry(final):
                raise RuntimeError(f"{art['name']} provisioning failed: {rec}")
        route = art["lifecycle"].get("__postInit")
        if route is not None:
            args = [route["selector"][2:]] + ([ctor_args.hex()] if ctor_args else [])
            final, rec = self.run(state, f"initialize {art['name']}", art["source"], sender=self.api.CONTROLLER,
                                  fee=64_000, app_args=args, group=self.api.budget_group(), group_index=0)
            if not state.carry(final):
                raise RuntimeError(f"{art['name']} initialization failed: {rec}")
        w = self.world
        # what the initialization did to the apps already deployed (the exchange's approve on the stand-in)
        for key, box in state.foreign_boxes.items():
            w.foreign_boxes[key] = box
        for app, globs in state.foreign_globals.items():
            w.foreign_globals[app] = globs
        w.register_application({**self.app_spec(app_id, art, creator), **L.creation_box_flags(art)})
        w.absorb_current_as(final, app_id)
        self.fund(self.api.app_address(app_id))
        if delegate_program:
            self.fund(creator)
            w.auth[(creator,)] = {"account": creator, "auth": self.api.app_address(app_id)}

    def fund(self, account: str):
        self.world.balances[(account,)] = {"account": account, "amount": FUNDING}

    def deploy(self, consts: dict):
        self.initialize(C.USDC_APP, self.artifact("USDCStandIn"), None)
        self.initialize(C.CTF_APP, self.artifact("ConditionalTokens"), None)
        ex = self.artifact("CTFExchange")
        runtime = (ex["dir"] / "CTFExchange__runtime.approval.bin").read_bytes()
        ctor = abi_encode(["address"] * 4, ["0x" + C.app_identity(C.USDC_APP).hex(), "0x" + C.app_identity(C.CTF_APP).hex(),
                                             "0x" + consts["proxy_factory"][-40:], "0x" + consts["safe_factory"][-40:]])
        self.initialize(C.EXCHANGE_APP, ex, ctor, delegate_program=runtime)
        for k in range(FRAMES):
            ok, response = self.call(DEPLOYER, C.EXCHANGE_APP, bytes.fromhex("fffffffe"), commit=True)
            if not ok:
                raise RuntimeError(f"re-entry frame {k + 1}: {response.get('error')}")

    # -- storage ------------------------------------------------------------------------------------------------
    def write(self, items) -> None:
        """the fixture's words into the boxes holding them, stored as the programs store them (docs/storage-format.md):
        a declared page (slot below 2 ** 16) from word 0 up to its highest word, a hashed page its stored range only,
        behind a 1-byte start when the range does not begin at word 0, and no box at all when every word is zero"""
        w = self.world
        for acc, _slot, box, off, value in items:
            app = C.APPS[acc]
            key = box.hex()
            entry = w.foreign_boxes.get((app, key))
            if entry is None and not any(value):
                continue                            # absent storage reads as zero
            raw = bytearray(bytes.fromhex(entry["bytes"])) if entry else bytearray()
            if len(raw) % 32 == 1:
                # A hashed page's stored range: back to the words from word 0 (a start index 0 needs no byte).
                raw = bytearray(bytes(32 * raw[0])) + raw[1:]
            if len(raw) < 32 * (off + 1):
                raw.extend(bytes(32 * (off + 1) - len(raw)))
            raw[32 * off:32 * (off + 1)] = value
            if int.from_bytes(box, "big") >= 2 ** 16:
                words = [bytes(raw[k:k + 32]) for k in range(0, len(raw), 32)]
                stored = [k for k, word in enumerate(words) if any(word)]
                if not stored:
                    w.foreign_boxes.pop((app, key), None)
                    continue
                start = stored[0]
                raw = bytearray((bytes([start]) if start else b"") + b"".join(words[start:stored[-1] + 1]))
            w.foreign_boxes[(app, key)] = {"app": app, "key": key, "bytes": bytes(raw).hex()}

    def resync(self, state: dict, t: int, wrong: set) -> None:
        items = [x for x in C.post_writes(state, t, self.ident) if (x[0], x[1]) in wrong]
        self.write(items)
        self.stats["resynced_txns"] = self.stats.get("resynced_txns", 0) + 1

    def slot_maps(self) -> dict[str, dict[int, bytes]]:
        entries = list(self.world.foreign_boxes.values())
        return {acc: slot_map_from_boxes(OracleBoxSource(entries, app=app)) for acc, app in C.APPS.items()}

    def read(self, items) -> list:
        maps = self.slot_maps()
        return [[acc, C.slot_hex(slot), maps[acc].get(slot, bytes(32)).hex()] for acc, slot in items]

    # -- calls --------------------------------------------------------------------------------------------------
    def call(self, sender: str, app_id: int, data: bytes, *, commit: bool):
        w = self.world
        self.fund(sender)
        w.auth[(sender,)] = {"account": sender, "auth": "app"}
        args = [data[:4].hex(), data[4:].hex()]
        self.stats["calls"] += 1
        response = None
        budget_error = None
        for amplify in AMPLIFY:
            fields = dict(sender=sender, fee=1_000 * (32 + amplify + 64), group=self.api.budget_group(15), group_index=0)
            response = self.with_resources(outer_program(app_id, args, amplify), [*self.apps, HELPER_APP], fields)
            err = str(response.get("error") or "")
            if budget_error is not None and INNER.search(err):
                # the OpUp calls took the inner transactions the frame needs: the budget is the binding limit
                response = budget_error
                break
            if response.get("result") == "ACCEPT" or not BUDGET.search(err):
                break
            budget_error = response
            self.stats["amplified"] += 1
        response["amplify"] = amplify
        ok = response.get("result") == "ACCEPT"
        if ok and commit:
            before = set(w.app_params)
            w.carry(response)
            for app in set(w.app_params) - before:      # re-entry frames: environmental funding
                self.fund(self.api.app_address(app))
        return ok, response

    def with_resources(self, source: str, apps: list[int], fields: dict) -> dict:
        """univ2's: the boxes, apps and accounts the oracle's panics ask for, and empty references for I/O budget,
        packed over the group's 16 transactions; every failed attempt is rolled back by the oracle"""
        apps, boxes, accounts, spare = list(apps), [], [], 0
        response = {}
        for _ in range(120):
            request = self.packed(source, apps, boxes, accounts, spare, fields)
            if request is None:
                return {"result": "PANIC", "error": "replay: the group cannot hold every resource reference"}
            self.stats["attempts"] += 1
            response = self.client.run(request)
            err = str(response.get("error") or "")
            if response.get("result") != "PANIC":
                break
            m = self.api.INVALID_BOX.search(err)
            if m and (int(m.group(2)), m.group(1).lower()) not in boxes:
                app = int(m.group(2))
                boxes.append((app, m.group(1).lower()))
                if app not in apps:
                    apps.append(app)
                continue
            if m:
                owners = [a for a in apps if (a, m.group(1).lower()) not in boxes and a != HELPER_APP]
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
            break
        self.stats["box_refs_max"] = max(self.stats["box_refs_max"], len(boxes))
        response["replay_resources"] = {"boxes": len(boxes), "apps": len(apps), "accounts": len(accounts),
                                        "spare": spare}
        return response

    def packed(self, source, apps, boxes, accounts, spare, fields):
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

    def frame(self, fr) -> dict:
        self.world.latest_timestamp = int(fr["ts"])
        self.world.round = int(fr["block"])
        data = bytes.fromhex(fr["input"][2:])
        if len(data) - 4 > MAX_ARG:
            return {"ok": False, "error": f"ApplicationArgs[1] length is too long. {len(data) - 4} > {MAX_ARG}"}
        try:
            ok, response = self.call(C.sender_account(fr["from"]), C.EXCHANGE_APP, data, commit=C.committed(fr))
        except Exception as exc:                        # a harness fault is never a contract revert
            return {"ok": False, "harness_error": str(exc)[:400]}
        res = {"resources": response.get("replay_resources"), "amplify": response.get("amplify"),
               "budget": response.get("budget_consumed")}
        if not ok:
            return {"ok": False, "error": str(response.get("error") or response.get("result"))[:400], **res}
        inner = response.get("inners_after") or []
        main = next((x for x in inner if int((x.get("u64") or {}).get("ApplicationID", 0)) == C.EXCHANGE_APP), {})
        top = main.get("logs") or []
        ret = top[-1][8:] if top and top[-1].startswith(RET_PREFIX) else ""
        logs = [[e["app"], log] for e in flatten_inner_logs(inner) for log in e["logs"]
                if not log.startswith(RET_PREFIX) and e["app"] != HELPER_APP]
        return {"ok": True, "ret": ret, "logs": logs, **res}


def main() -> int:
    ap = argparse.ArgumentParser()
    ap.add_argument("--limit", type=int)
    ap.add_argument("--prover-root", type=pathlib.Path,
                    default=pathlib.Path(os.environ.get("AVM_PROVER_ROOT") or DEFAULT_PROVER_ROOT))
    ap.add_argument("--oracle", type=pathlib.Path, default=os.environ.get("AVM_ORACLE_BIN"))
    a = ap.parse_args()
    api = L.prover_module(a.prover_root, "cctp_replay")
    leg = Leg(api, a.oracle or a.prover_root / "oracle" / "avmoracle")
    frames = C.load_frames(a.limit)
    state = C.load_state()
    leg.world.latest_timestamp = frames[0]["ts"] - 3600
    leg.world.round = frames[0]["block"] - 1
    leg.deploy(state["consts"])
    print(f"avm leg: deployed (apps {C.APPS})", flush=True)
    C.OUT.mkdir(parents=True, exist_ok=True)
    first, cur, n = frames[0]["t"], None, 0
    with (C.OUT / "avm.jsonl").open("w") as f:
        def finish(t):
            slots = leg.read(C.post_slots(state, t, leg.ident))
            # re-sync: a word this transaction left unlike mainnet (a platform-limited or diverging frame) is set to
            # mainnet's before the next transaction, so one divergence is counted once, not in every later frame
            want = C.post_values(state, t, leg.ident)
            wrong = [(acc, slot) for acc, slot_hex, word in slots
                     for slot in [int(slot_hex, 16)] if want.get((acc, slot)) != int(word, 16)]
            if wrong:
                leg.resync(state, t, set(wrong))
            f.write(json.dumps({"storage": t, "slots": slots, "resynced": len(wrong)}) + "\n")
        for fr in frames:
            if fr["t"] != cur:
                if cur is not None:
                    finish(cur)
                cur = fr["t"]
                leg.write(C.writes_before(state, cur, leg.ident, cur == first))
            res = leg.frame(fr)
            f.write(json.dumps({"i": fr["i"], "tx": fr["tx"], "kind": C.kind(fr), "committed": C.committed(fr),
                                **res}) + "\n")
            f.flush()
            n += 1
            if n % 25 == 0:
                print(f"avm leg: {n}/{len(frames)} frames ({leg.stats})", flush=True)
        finish(cur)
        f.write(json.dumps({"final": leg.read(C.window_slots(state, leg.ident, cur))}) + "\n")
        maps = leg.slot_maps()
        f.write(json.dumps({"avm_slots": {acc: [[C.slot_hex(s), v.hex()] for s, v in sorted(m.items())]
                                          for acc, m in maps.items()}}) + "\n")
    L.dump_boxes(leg.world, C.OUT / "boxes_final.json")
    print(f"avm leg: {n} frames; {leg.stats}", flush=True)
    return 0


if __name__ == "__main__":
    raise SystemExit(main())
