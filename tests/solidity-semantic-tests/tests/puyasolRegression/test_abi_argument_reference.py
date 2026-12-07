"""An ABI-encoded call reads its memory arguments after every argument has run.

`d.h(idArr(a), mut(a))`: solc evaluates `idArr(a)` to a memory pointer, runs `mut(a)` (which writes `a[0] = 7`),
then encodes from memory: 705. A memory argument that is not a variable (a call's result, a conditional, an
assignment) was copied when evaluated: 105, and events and custom errors carried the old element. Expected values
are solc 0.8.38's on py-evm, the same on both pipelines; a custom error's body is ARC-4 encoded here (a documented
difference, wire-conventions.md), so the test spells that layout with solc's element.
"""
from Crypto.Hash import keccak
from eth_abi import encode

from framework.dual import dual_call
from framework.evm import evm_call_result
from framework.values import evm_selector
from framework.revert import Check

SOURCE = "puyasolRegression/contracts/abi_argument_reference.sol"

CALLS = (  # signature, arguments, value
    ("direct()", (), 705),
    ("viaCall()", (), 705),
    ("viaCond(bool)", (True,), 705),
    ("viaCond(bool)", (False,), 205),
    ("viaAssign()", (), 705),
    ("viaStruct()", (), 705),
    ("directStruct()", (), 705),
    ("viaFixed()", (), 705),
    ("viaFresh()", (), 305),
    ("internalCtl()", (), 705),
)


def deploy(harness, via_ir, profile, extra=()):
    artifacts = harness.compile(SOURCE, via_yul_behavior=via_ir, extra_args=["--contract-abi", profile, *extra])
    app = harness.deploy(artifacts, "AbiArgumentReference", extra_funding_microalgos=20_000_000)
    dual_call(harness, app, profile, "mk()", (), (), extra_fee=120_000, budget_pool=12)
    return app


def test_external_call_arguments_are_read_after_all_ran(harness, via_ir, profile):
    app = deploy(harness, via_ir, profile)
    for sig, args, expected in CALLS:
        assert dual_call(harness, app, profile, sig, args, extra_fee=120_000, budget_pool=12) == (expected,), sig


def test_event_and_error_payloads_are_read_after_all_ran(harness, via_ir):
    app = deploy(harness, via_ir, "evm", ["--events", "evm"])
    topic = keccak.new(digest_bits=256, data=b"Ev(uint256[],uint256)").digest()
    for sig, args, element in (("evDirect()", (), 7), ("evCall()", (), 7), ("evCond(bool)", (True,), 7),
                               ("evCond(bool)", (False,), 1)):
        result = evm_call_result(harness, app, sig, args)
        assert topic + encode(["uint256[]", "uint256"], [[element], 5]) in result.logs, sig
    word = lambda value: value.to_bytes(32, "big")
    # (uint256[], uint256) in ARC-4: the array's offset (2 + 32), b, then the array's length and its element.
    error = evm_selector("Er(uint256[],uint256)") + (34).to_bytes(2, "big") + word(5) + (1).to_bytes(2, "big") + word(7)
    for sig in ("erCall()", "erDirect()"):
        result = evm_call_result(harness, app, sig, (), reverts=Check('Er'))
        assert result.reverted and result.revert_data == error, (sig, result.revert_data.hex())
