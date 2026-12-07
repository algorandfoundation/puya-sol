"""`int8 x; x += -3;`: a compound assignment whose right side is a negative literal, on signed integers of 64 bits
or less (the literal reached the uint64 arithmetic as a 256-bit constant and the backend rejected the program).
Expectations: Solidity's checked signed arithmetic, measured on solc 0.8.38."""

import pytest

from framework.evm import evm_call
from framework.revert import Panic

FIXTURE = "puyasolRegression/contracts/compound_negative_literal.sol"


def wrap(value, bits):
    value %= 1 << bits
    return value - (1 << bits) if value >= 1 << (bits - 1) else value


def tdiv(a, b):  # Solidity's signed division truncates toward zero
    q = abs(a) // abs(b)
    return -q if (a < 0) != (b < 0) else q


OPS = {
    "add": lambda x, k: x + k,
    "sub": lambda x, k: x - k,
    "mul": lambda x, k: x * k,
    "div": tdiv,
    "mod": lambda x, k: x - k * tdiv(x, k),
    "and": lambda x, k: x & k,
    "or": lambda x, k: x | k,
    "xor": lambda x, k: x ^ k,
}


def run(harness, app, signature, x, bits, expected):
    """`expected` None: the call reverts (Panic 0x11)."""
    if expected is None or not -(1 << (bits - 1)) <= expected < 1 << (bits - 1):
        evm_call(harness, app, signature, (x,), reverts=Panic(0x11))
    else:
        assert evm_call(harness, app, signature, (x,), returns=(f"int{bits}",))[0] == expected, (signature, x)


@pytest.mark.parametrize("via_ir", [True, False], ids=["via-ir", "legacy"])
def test_compound_negative_literal(harness, via_ir):
    app = harness.compile_and_deploy(FIXTURE, contract_name="CompoundNegativeLiteral", via_yul_behavior=via_ir,
                                     extra_args=["--contract-abi", "evm"])
    for bits in (8, 16, 32, 64):
        low, high = -(1 << (bits - 1)), (1 << (bits - 1)) - 1
        for name, op in OPS.items():
            for x in (0, 1, 5, high, high - 2, -1, -4, low, low + 2):
                run(harness, app, f"{name}{bits}(int{bits})", x, bits, op(x, -3))
    for x in (-128, -127, 5):  # MIN / -1 overflows
        run(harness, app, "divMinusOne8(int8)", x, 8, tdiv(x, -1))
    for x in (-(1 << 63), 7):
        run(harness, app, "mulMinusOne64(int64)", x, 64, -x)
    for x in (-128, -126, 5):
        run(harness, app, "addUnchecked8(int8)", x, 8, wrap(x - 3, 8))
    for x in ((1 << 31) - 1, -(1 << 31), 5):
        run(harness, app, "mulUnchecked32(int32)", x, 32, wrap(x * -3, 32))
    for expected in (97, 94, 91):
        assert evm_call(harness, app, "addStored()", returns=("int8",))[0] == expected


def test_compound_negative_literal_arc4(harness):
    """The ARC-4 profile carries a signed value as its two's complement; it takes no negative argument."""
    app = harness.compile_and_deploy(FIXTURE, contract_name="CompoundNegativeLiteral")
    for bits in (8, 64):
        for name in ("add", "mul", "div", "xor"):
            result = harness.call(app, f"{name}{bits}(int{bits})", 5).abi_return
            assert wrap(int(result), bits) == OPS[name](5, -3), (name, bits)
