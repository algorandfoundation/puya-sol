"""A compound assignment with a negative number literal on the right (`int32 r; r *= -1`): the literal stayed in its
256-bit two's complement form, so the narrow signed compute received a uint64 and a biguint (puya: "incompatible
argument types on Intrinsic(mulw)"; Witnet's WitnetRequestBoard in the full-compilation bench). Expectations:
Solidity's semantics, checked operations reverting where solc 0.8 panics, unchecked ones wrapping."""

import pytest

from framework import as_int
from framework.dual import compile_app
from framework.evm import evm_call
from framework.revert import Panic


def wrap(value, bits):
    value %= 1 << bits
    return value - (1 << bits) if value >= 1 << (bits - 1) else value


def call(harness, app, profile, name, bits, arg, reverts=False):
    signature = f"{name}(int{bits})"
    if profile == "arc4":  # ARC-4 carries a signed value as its two's complement
        result = harness.call(app, signature, arg % (1 << bits), extra_fee=40_000, expect_revert=reverts)
        return None if reverts else wrap(as_int(result.abi_return), bits)
    out = evm_call(harness, app, signature, (arg,), returns=(f"int{bits}",), reverts=reverts)
    return None if reverts else out[0]


# (function, width, argument, expected result; None: reverts)
CASES = [
    *[("mul32", 32, r, -r) for r in (0, 5, -7, 2**31 - 1)],
    ("mul32", 32, -2**31, None),  # -(int32.min) overflows: solc panics
    ("mul32Unchecked", 32, -2**31, -2**31),  # wraps
    ("mul32Unchecked", 32, 123, -123),
    ("add16", 16, 100, -200),
    ("add16", 16, -32500, None),
    ("sub8", 8, 120, 125),
    ("sub8", 8, 123, None),
    *[(f, 32, r, v) for r, q, m in ((7, -3, 1), (-7, 3, -1), (6, -3, 0)) for f, v in (("div32", q), ("mod32", m))],
    ("mul64", 64, -9, 9),
    ("mul64", 64, -2**63, None),
    ("mul128", 128, 10, -30),
    ("mul128", 128, -(2**100), 3 * 2**100),
]


@pytest.mark.parametrize("via_ir", [False, True], ids=["legacy", "via-ir"])
@pytest.mark.parametrize("profile", ["arc4", "evm"])
def test_compound_negative_literals(harness, via_ir, profile):
    app = harness.deploy(compile_app(harness, "compound_negative_literals", via_ir, profile), "CompoundNegativeLiterals")
    for name, bits, arg, expected in CASES:
        # ARC-4 validates a narrow signed argument against its range as unsigned: non-negative arguments only there
        if profile == "arc4" and arg < 0:
            continue
        if expected is None:
            call(harness, app, profile, name, bits, arg, reverts=Panic(0x11))
        else:
            assert call(harness, app, profile, name, bits, arg) == expected, (name, arg)
