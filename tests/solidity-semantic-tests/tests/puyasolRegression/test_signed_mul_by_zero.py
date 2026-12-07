"""A checked signed multiplication of two variables with a zero on either side, and at the ends of the range.

The overflow check compares the product of the absolute values with half the range; a product of 0 passes it for
either pair of signs, so a zero operand needs no test of its own. At 8, 64, 128 and 256 bits: each end of the type,
-1 and 1 times zero and zero times each, the smallest value times 1 and -1 on either side, the largest times 1, -1
and 2, and both halves of the smallest value times 2 and -2.

On solc 0.8.39 (py-evm, both code generators) every call returns the exact product where it fits the type and
panics 0x11 where it does not: 100 calls."""
import pytest

from framework.dual import compile_app, dual_call
from framework.revert import Panic


def pairs(lo, hi):
    half = -(lo // 2)
    return ([(a, 0) for a in (lo, -1, 0, 1, hi)] + [(0, b) for b in (lo, -1, 1, hi)]
            + [(lo, 1), (1, lo), (lo, -1), (-1, lo), (hi, 1), (hi, -1), (-1, hi), (hi, 2), (lo, 2), (2, lo),
               (-half, 2), (-half, -2), (half, 2), (half, -2), (3, -5), (-3, -5)])


@pytest.mark.parametrize("profile", ["arc4", "evm"])
def test_a_signed_product_with_a_zero_operand(harness, via_ir, profile):
    app = harness.deploy(compile_app(harness, "signed_mul_by_zero", via_ir, profile), "SignedMulByZero")
    wrong = []
    for bits in (8, 64, 128, 256):
        lo, hi, kind = -(1 << (bits - 1)), (1 << (bits - 1)) - 1, f"int{bits}"
        signature = f"mul{bits}({kind},{kind})"
        for a, b in pairs(lo, hi):
            if not lo <= a * b <= hi:
                dual_call(harness, app, profile, signature, (a, b), (kind,), reverts=Panic(0x11), signed=True)
            elif (got := dual_call(harness, app, profile, signature, (a, b), (kind,), signed=True)) != (a * b,):
                wrong.append((signature, a, b, got))
    assert not wrong, wrong
