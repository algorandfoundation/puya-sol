#!/usr/bin/env python3
"""oracle_leg.py : the AVM leg of the ConditionalTokens replay on avm-prover's oracle (go-algorand's evaluator over
an in-memory ledger, no LocalNet), the AVM counterpart of evm_leg.py.

  oracle_leg.py [--limit N] [--prover-root PATH] [--oracle PATH]     -> OUT/avm.jsonl

The per-contract oracle lane's machinery (oracle_case.OracleLane: the CTF is app 9001, every call a 16-transaction
group with LocalNet's OpUp helper twins, plain first and amplified on a budget error, box / account references
discovered from the oracle's own panics). Each collateral stand-in is created in a scratch ledger and imported as
app 9002+ (oracle_case.DepApp), so the CTF's collateral transfers are real inner application calls. A frame runs
from its msg.sender's account (common.sender_account), committed when mainnet kept it, evaluated otherwise.
"""
from __future__ import annotations

import argparse
import json
import os
import pathlib
import sys

HERE = pathlib.Path(__file__).resolve().parent
LANE = HERE.parent
sys.path.insert(0, str(LANE))
import oracle_case as O  # noqa: E402
from oracle_cctp_historical import flatten_inner_logs  # noqa: E402
sys.path.insert(0, str(HERE))
import common as C  # noqa: E402
import lanes as L  # noqa: E402

RET_PREFIX = "151f7c75"
CREATOR = "00" * 12 + "4df6f457ae69c9310fa34c4b64f15582ea6e1fc8"     # the CTF's mainnet creator


def artifact(name: str) -> dict:
    d = C.OUT / "avm" / name
    return {"arc56": d / f"{name}.arc56.json", "approval_teal": d / f"{name}.approval.teal",
            "clear_teal": d / f"{name}.clear.teal", "approval_bin": d / f"{name}.approval.bin",
            "clear_bin": d / f"{name}.clear.bin"}


def make_lane(oracle, adapter, name: str, ts: int):
    """create (+ __postInit) one compiled contract as app 9001 of a fresh ledger"""
    art = artifact(name)
    spec = O._load_arc56(art["arc56"])
    lane = O.OracleLane(oracle, adapter, art["approval_teal"].read_text(), art["clear_teal"].read_text(),
                        art["approval_bin"].read_bytes(), art["clear_bin"].read_bytes(), CREATOR,
                        schema=O.global_schema_for(spec, name))
    abi = json.loads((C.OUT / "evm" / f"{name}.json").read_text())["abi"]
    return lane, spec, art, abi


def initialize(lane, spec, art, abi, ts: int, before_create=None):
    lifecycle = O.artifact_lifecycle(spec, art)
    create_args = O.creation_app_args(spec, art, [], evm_abi=abi, lifecycle=lifecycle)
    deferred = any(m.name == "__postInit" for m in spec.methods) or "__postInit" in lifecycle
    if before_create:
        before_create()
    lane.create(create_args, ts=ts, deferred_constructor=deferred)
    post = O.postinit_app_args(spec, [], lifecycle=lifecycle, evm_abi=abi)
    if post is not None:
        ok, resp, _ = lane.call(CREATOR, post, ts=ts)
        if not ok:
            raise RuntimeError(f"__postInit failed: {str(resp.get('error'))[:300]}")
        lane.round += 1


def record(ok: bool, resp: dict) -> dict:
    if not ok:
        return {"ok": False, "error": str(resp.get("error") or resp.get("result"))[:400],
                "resources": resp.get("replay_resources"), "budget": resp.get("budget_consumed")}
    top = list(resp.get("logs") or [])
    ret = top[-1][8:] if top and top[-1].startswith(RET_PREFIX) else ""
    logs = [[C.CTF_APP, x] for x in top if not x.startswith(RET_PREFIX)]
    logs += [[e["app"], x] for e in flatten_inner_logs(resp.get("inners_after") or []) for x in e["logs"]
             if not x.startswith(RET_PREFIX)]
    return {"ok": True, "ret": ret, "logs": logs, "resources": resp.get("replay_resources"),
            "budget": resp.get("budget_consumed")}


def main() -> int:
    ap = argparse.ArgumentParser()
    ap.add_argument("--limit", type=int)
    ap.add_argument("--prover-root", type=pathlib.Path,
                    default=pathlib.Path(os.environ.get("AVM_PROVER_ROOT") or O.DEFAULT_PROVER_ROOT))
    ap.add_argument("--oracle", type=pathlib.Path, default=os.environ.get("AVM_ORACLE_BIN"))
    a = ap.parse_args()
    adapter = O.load_state_adapter(a.prover_root)
    oracle = O.Oracle((a.oracle or a.prover_root / "oracle" / "avmoracle").resolve())
    frames = C.load_frames(a.limit)
    amap = C.AddressMap(frames)
    t0 = frames[0]["ts"] - 3600

    deps = []
    for coll, app in amap.collaterals.items():
        lane, spec, art, abi = make_lane(oracle, adapter, "CollateralStandIn", t0)
        initialize(lane, spec, art, abi, t0)
        deps.append(O.DepApp(coll, "CollateralStandIn", app, lane, spec))
    main_lane, spec, art, abi = make_lane(oracle, adapter, "ConditionalTokens", t0)

    def export():
        for dep in deps:
            dep.export(main_lane.state)
            main_lane.dep_apps.append(dep.app_id)
            for key in dep.box_keys():
                main_lane.box_owner[key] = dep.app_id
    initialize(main_lane, spec, art, abi, t0, before_create=export)
    print(f"avm leg: ConditionalTokens app {C.CTF_APP}, stand-ins {sorted(amap.collaterals.values())}", flush=True)

    C.OUT.mkdir(parents=True, exist_ok=True)
    n = 0
    with (C.OUT / "avm.jsonl").open("w") as f:
        block = None
        for fr in frames:
            if fr["block"] != block:
                main_lane.round += 2
                block = fr["block"]
            data = C.replay_input(fr, amap)
            commit = C.committed(fr)
            try:
                ok, resp, _info = main_lane.call(C.sender_account(fr["from"]), [data[:4].hex(), data[4:].hex()],
                                                 ts=fr["ts"], commit=commit)
                res = record(ok, resp)
            except Exception as exc:   # a harness fault is never a contract revert
                res = {"ok": False, "harness_error": str(exc)[:400]}
            f.write(json.dumps({"i": fr["i"], "tx": fr["tx"], "kind": C.kind(fr), "committed": commit, **res}) + "\n")
            f.flush()
            n += 1
            if n % 100 == 0:
                print(f"avm leg: {n}/{len(frames)} frames ({main_lane.stats})", flush=True)
        main_lane.round += 1
        ts = frames[-1]["ts"]
        items = [(label, data) for label, to, data in C.probes(frames, amap) if to == C.app_identity(C.CTF_APP)]
        reads = main_lane.read_many([(CREATOR, [d[:4].hex(), d[4:].hex()]) for _, d in items], ts=ts)
        for (label, _), resp in zip(items, reads):
            f.write(json.dumps({"probe": label, **record(resp.get("result") == "ACCEPT", resp)}) + "\n")
    L.dump_boxes(main_lane.state, C.OUT / "boxes_final.json")
    print(f"avm leg: {n} frames; {main_lane.stats}; oracle {oracle.processes} processes, "
          f"{oracle.seconds:.0f} s", flush=True)
    return 0


if __name__ == "__main__":
    raise SystemExit(main())
