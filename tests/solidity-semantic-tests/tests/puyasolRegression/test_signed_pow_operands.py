"""A signed `**` whose operands are evaluated once (an unchecked narrow exponent such as `18 - d`): the sign logic
reads base and exponent in short-circuit and conditional branches, which left the exponent undefined on the path
that skipped them ("used but never defined", PiMarketplace's getPrice). Expectations: Solidity's semantics, the
unchecked results wrapped modulo 2**bits, checked ones reverting where solc 0.8 panics."""

import pytest

from framework import as_int
from framework.evm import evm_call
from framework.revert import Panic

FIXTURE = "puyasolRegression/contracts/signed_pow_operands.sol"


def wrap(value, bits):
    value %= 1 << bits
    return value - (1 << bits) if value >= 1 << (bits - 1) else value


def tdiv(a, b):  # Solidity's signed division truncates toward zero; the unchecked minimum / -1 wraps
    q = abs(a) // abs(b)
    return wrap(-q if (a < 0) != (b < 0) else q, 256)


def scale(p, d):
    if d < 18:
        return wrap(p * wrap(pow(10, 18 - d, 1 << 256), 256), 256)
    return tdiv(p, wrap(pow(10, (d - 18) % 256, 1 << 256), 256))


def signed(v, bits):
    return wrap(as_int(v), bits)


def call(harness, app, profile, signature, args, returns, bits):
    if profile == "arc4":  # ARC-4 carries a signed value as its two's complement
        widths = [int(t.lstrip("uint") or 256) for t in signature[signature.index("(") + 1:-1].split(",")]
        args = tuple(a % (1 << w) for a, w in zip(args, widths, strict=True))
        return signed(harness.call(app, signature, *args).abi_return, bits)
    return signed(evm_call(harness, app, signature, args, returns=(returns,))[0], bits)


BASES = (0, 1, -1, 2, -2, 3, -3, 10, -10, 7, -7, (1 << 255) - 1, -(1 << 255))
EXPONENT_D = (0, 1, 5, 17, 18, 19, 20, 200, 255)


@pytest.mark.parametrize("profile", ["arc4", "evm"])
def test_signed_pow_operands(harness, profile):
    app = harness.compile_and_deploy(FIXTURE, contract_name="SignedPowOperands", extra_args=["--contract-abi", profile])
    for p in (0, 1, -1, 12345678, -12345678, 3 * 10**20, -(3 * 10**20)):
        for d in (0, 6, 8, 17, 18, 19, 24, 36, 255):
            assert call(harness, app, profile, "scale(int256,uint8)", (p, d), "int256", 256) == scale(p, d), (p, d)
    for b in BASES:
        for d in EXPONENT_D:
            expected = wrap(pow(b, (18 - d) % 256, 1 << 256), 256)
            assert call(harness, app, profile, "powWrapped(int256,uint8)", (b, d), "int256", 256) == expected, (b, d)
    # A uint64-carried base. ARC-4 takes no negative int8 argument (its validation), so the EVM profile only.
    for b in ((0, 1, -1, 2, -2, 3, -3, 127, -128, -7) if profile == "evm" else (0, 1, 2, 3, 127)):
        for e in (0, 1, 2, 3, 6, 7, 254, 255):
            expected = wrap(pow(b, (e + 1) % 256, 1 << 8), 8)
            assert call(harness, app, profile, "powNarrow(int8,uint8)", (b, e), "int8", 8) == expected, (b, e)


def test_signed_pow_operands_checked(harness):
    app = harness.compile_and_deploy(FIXTURE, contract_name="SignedPowOperands", extra_args=["--contract-abi", "evm"])
    for b, d in ((-7, 0), (-2, 1), (-2, 18), (3, 2), (-3, 3), (10, 0), (0, 18), (0, 17)):
        assert signed(evm_call(harness, app, "powChecked(int256,uint8)", (b, d), returns=("int256",))[0], 256) == b ** (18 - d)
    # The exponent underflows (d > 18), or the power leaves int256: solc panics.
    for b, d in ((2, 19), (-2, 255), (1 << 20, 0), (-(1 << 20), 1), (-(1 << 255), 16)):
        evm_call(harness, app, "powChecked(int256,uint8)", (b, d), returns=("int256",), reverts=Panic(0x11))
