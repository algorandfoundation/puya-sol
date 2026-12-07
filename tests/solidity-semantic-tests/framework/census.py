"""Runtime cost census plugin (opt-in): `-p framework.census` with PUYASOL_CENSUS=<dir>.

Per test it records every application the harness deployed (minimum balance, box count and
bytes, global schema) and every submitted call (group size, fees, inner transactions, box
references). One JSONL file per xdist worker.
"""
import json
import os
from pathlib import Path

import pytest

from framework import harness as harness_module

_DIR = os.environ.get("PUYASOL_CENSUS")
_current: dict | None = None


def _txn_costs(algod, txid):
    info = algod.pending_transaction_info(txid)
    txn = info.get("txn", {}).get("txn", {})
    fee, inner, boxes = txn.get("fee", 0), 0, len(txn.get("apbx", []))

    def walk(items):
        nonlocal inner
        for item in items or []:
            inner += 1
            walk(item.get("inner-txns"))
    walk(info.get("inner-txns"))
    return fee, inner, boxes


def _record_call(result, algod):
    resp = getattr(result, "raw_response", None)
    tx_ids = getattr(resp, "tx_ids", None)
    if _current is None or not tx_ids:
        return
    fees = inner = boxes = 0
    for txid in tx_ids:
        try:
            f, i, b = _txn_costs(algod, txid)
        except Exception:
            continue
        fees, inner, boxes = fees + f, inner + i, boxes + b
    _current["calls"].append({"group": len(tx_ids), "fees": fees, "inner": inner, "box_refs": boxes})


def _wrap_calls():
    for name in ("call", "call_raw", "call_bare"):
        original = getattr(harness_module.Harness, name, None)
        if original is None:
            continue

        def wrapper(self, *args, __original=original, **kwargs):
            result = __original(self, *args, **kwargs)
            try:
                _record_call(result, self.localnet.algod)
            except Exception:
                pass
            return result
        setattr(harness_module.Harness, name, wrapper)

    deploy = harness_module.Harness.deploy

    def deploy_wrapper(self, *args, **kwargs):
        app = deploy(self, *args, **kwargs)
        if _current is not None:
            _current["apps"].append({"id": app.app_id, "addr": app._deployed.app_addr, "algod": self.localnet.algod})
        return app
    harness_module.Harness.deploy = deploy_wrapper


def pytest_configure(config):
    if _DIR:
        Path(_DIR).mkdir(parents=True, exist_ok=True)
        _wrap_calls()


@pytest.hookimpl(tryfirst=True)
def pytest_runtest_setup(item):
    global _current
    if _DIR:
        _current = {"test": item.nodeid, "apps": [], "calls": []}


@pytest.hookimpl(trylast=True)
def pytest_runtest_teardown(item):
    global _current
    if not _DIR or _current is None:
        return
    apps = []
    for app in _current["apps"]:
        try:
            info = app["algod"].account_info(app["addr"])
            schema = info.get("apps-total-schema", {})
            apps.append({"id": app["id"], "min_balance": info.get("min-balance", 0),
                         "boxes": info.get("total-boxes", 0), "box_bytes": info.get("total-box-bytes", 0),
                         "globals": schema.get("num-uint", 0) + schema.get("num-byte-slice", 0)})
        except Exception:
            continue
    record = {"test": _current["test"], "apps": apps, "calls": _current["calls"]}
    worker = os.environ.get("PYTEST_XDIST_WORKER", "main")
    with open(Path(_DIR) / f"census-{worker}.jsonl", "a") as out:
        out.write(json.dumps(record) + "\n")
    _current = None
