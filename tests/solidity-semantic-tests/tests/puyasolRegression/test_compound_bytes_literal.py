"""Compound bitwise assignment to bytesN with a string or hex literal operand.

`b op= "ab"` is `b = b op bytesN("ab")`: the literal converts (right-padded) before the operation.
It used to reach the retired generic binary-operator fallback, an internal compile error.
Expectations: legacy and via-IR solc 0.8.34 agree.
"""
import pytest

SOURCE = "puyasolRegression/contracts/compound_bytes_literal.sol"
EXPECTED = {
    "andLiteral()": bytes.fromhex("61620000"),
    "orLiteral()": bytes.fromhex("5f0f"),
    "xorHex()": bytes.fromhex("ed34"),
    "xorState()": bytes.fromhex("73345678"),
    "andMapping()": bytes.fromhex("60600000"),
    "xorWide()": b"puya" + bytes(27) + b"\x01",
}
MODES = [
    pytest.param({"via_yul_behavior": True}, id="via-ir"),
]


@pytest.mark.parametrize("mode", MODES)
def test_compound_bitwise_with_literal(harness, mode):
    app = harness.deploy(harness.compile(SOURCE, **mode), "CompoundBytesLiteral")
    assert {sig: bytes(harness.call(app, sig).abi_return) for sig in EXPECTED} == EXPECTED
