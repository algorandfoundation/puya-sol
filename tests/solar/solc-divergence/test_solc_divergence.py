"""Solar's catalogue of solc behaviours (docs/SOLC_DIVERGENCE.md) as probes: puya-sol must give, call for call,
the return or revert data solc gives on py-evm (expected.json, from evm_oracle.py), in the pipeline it compiles
for. Under the EVM ABI profile, so calldata and results are the same bytes on both machines.
"""
from __future__ import annotations

import json
import sys
from pathlib import Path

import pytest
from eth_abi import encode

from framework.evm import RETURN_PREFIX
from framework.revert import Panic, failed_on
from framework.values import evm_selector

HERE = Path(__file__).resolve().parent
sys.path.insert(0, str(HERE))
from cases import DOCUMENTED, PROBES, Raw  # noqa: E402

# Panic codes puya-sol logs; every other compiler check fails with no payload where solc panics
# (docs/src/content/docs/evm/wire-conventions.md, "Panic codes").
PANIC = "4e487b71"
LOGGED_PANICS = {0x01, 0x51}
EXPECTED = json.loads((HERE / "expected.json").read_text())["probes"]
FLAGS = ["--contract-abi", "evm"]


def body(signature: str, args) -> bytes:
    if isinstance(args, Raw):
        return bytes.fromhex(args.body)
    types = signature[signature.index("(") + 1:-1]
    return encode([t for t in types.split(",") if t], list(args))


def outcome(result) -> str:
    if result.reverted:
        return "revert:" + (result.revert_data or b"").hex()
    returns = [log for log in result.logs if log[:4] == RETURN_PREFIX]
    return returns[-1][4:].hex() if returns else ""


def on_avm(expected: str) -> str:
    """solc's result as puya-sol reports it."""
    if expected.startswith("revert:" + PANIC) and int(expected[len("revert:") + 8:], 16) not in LOGGED_PANICS:
        return "revert:"
    return expected


def failed_as_solc(result, expected: str) -> bool:
    """Where solc panics and puya-sol logs no data, puya-sol stops at a check of that panic (where solc reverts with
    no data, puya-sol's own checks name the reason; the data is compared above)."""
    if expected.startswith("revert:" + PANIC):
        return Panic(int(expected[len("revert:") + 8:], 16)).accepts(result)
    return True


@pytest.mark.parametrize("pipeline", ["legacy", "via-ir"])
@pytest.mark.parametrize("probe", list(PROBES))
def test_probe(harness, probe, pipeline):
    contract, calls = PROBES[probe]
    app = harness.compile_and_deploy(HERE / "contracts" / f"{probe}.sol", contract,
                                     via_yul_behavior=pipeline == "via-ir", extra_args=FLAGS)
    mismatches = []
    for i, ((signature, args), expected) in enumerate(zip(calls, EXPECTED[probe]["calls"], strict=True)):
        result = harness.call_raw(app, evm_selector(signature), extra_args=(body(signature, args),),
                                  extra_fee=200_000, budget_pool=8, allow_revert=True)
        got, want = outcome(result), on_avm(expected[pipeline])
        if (probe, pipeline, i) in DOCUMENTED:
            want = DOCUMENTED[(probe, pipeline, i)][0]
        if got != want:
            mismatches.append(f"call {i} {signature}: AVM {got or '(empty)'}, solc {want or '(empty)'}")
        elif (probe, pipeline, i) not in DOCUMENTED and result.reverted and not failed_as_solc(result, expected[pipeline]):
            mismatches.append(f"call {i} {signature}: AVM fails on {failed_on(result)}, solc {expected[pipeline]}")
    assert not mismatches, "\n".join(mismatches)
