"""Checked signed `+`, `-` and `*` with a compile-time constant on one side.

With one operand a constant, the values of the other that do not overflow are one interval of the type's range.
Where that is the whole range (`x + 0`, `x * 1`) there is no check, and where it leaves out one value (a 1 or
a -1 on either side, `0 - x`) the check is one comparison; any other constant takes the general check. The forms:
a literal on either side, a negative literal, zero, the type's own ends, a `constant` variable, an expression
over one, and the compound assignments, at 256 and 128 bits, and `*` at 64 bits. Every function is called at
both ends of its interval, the values next to them, and the type's ends.
Results are solc 0.8.38's on py-evm, the same on both pipelines and at every width once written from the type's
ends: 1,288 calls.
"""
import pytest

from framework.dual import compile_app, dual_call
from framework.revert import Panic

OVERFLOW = "Panic(0x11)"


def results(lo, hi):
    """Each function's (x, result) for the type whose range is lo..hi."""
    return {
        "addOne": [(lo, lo + 1), (lo + 1, lo + 2), (-6, -5), (-5, -4), (-4, -3), (-1, 0), (0, 1), (1, 2), (4, 5),
            (5, 6), (6, 7), (hi - 2, hi - 1), (hi - 1, hi), (hi, OVERFLOW)],
        "oneAdd": [(lo, lo + 1), (lo + 1, lo + 2), (-6, -5), (-5, -4), (-4, -3), (-1, 0), (0, 1), (1, 2), (4, 5),
            (5, 6), (6, 7), (hi - 2, hi - 1), (hi - 1, hi), (hi, OVERFLOW)],
        "addFive": [(lo, lo + 5), (lo + 1, lo + 6), (-6, -1), (-5, 0), (-4, 1), (-1, 4), (0, 5), (1, 6), (4, 9),
            (5, 10), (6, 11), (hi - 6, hi - 1), (hi - 5, hi), (hi - 4, OVERFLOW), (hi - 1, OVERFLOW), (hi, OVERFLOW)],
        "fiveAdd": [(lo, lo + 5), (lo + 1, lo + 6), (-6, -1), (-5, 0), (-4, 1), (-1, 4), (0, 5), (1, 6), (4, 9),
            (5, 10), (6, 11), (hi - 6, hi - 1), (hi - 5, hi), (hi - 4, OVERFLOW), (hi - 1, OVERFLOW), (hi, OVERFLOW)],
        "addMinusFive": [(lo, OVERFLOW), (lo + 1, OVERFLOW), (lo + 4, OVERFLOW), (lo + 5, lo), (lo + 6, lo + 1),
            (-6, -11), (-5, -10), (-4, -9), (-1, -6), (0, -5), (1, -4), (4, -1), (5, 0), (6, 1), (hi - 1, hi - 6),
            (hi, hi - 5)],
        "minusFiveAdd": [(lo, OVERFLOW), (lo + 1, OVERFLOW), (lo + 4, OVERFLOW), (lo + 5, lo), (lo + 6, lo + 1),
            (-6, -11), (-5, -10), (-4, -9), (-1, -6), (0, -5), (1, -4), (4, -1), (5, 0), (6, 1), (hi - 1, hi - 6),
            (hi, hi - 5)],
        "addZero": [(lo, lo), (lo + 1, lo + 1), (-6, -6), (-5, -5), (-4, -4), (-1, -1), (0, 0), (1, 1), (4, 4), (5, 5),
            (6, 6), (hi - 1, hi - 1), (hi, hi)],
        "addMax": [(lo, -1), (lo + 1, 0), (-6, hi - 6), (-5, hi - 5), (-4, hi - 4), (-1, hi - 1), (0, hi),
            (1, OVERFLOW), (4, OVERFLOW), (5, OVERFLOW), (6, OVERFLOW), (hi - 1, OVERFLOW), (hi, OVERFLOW)],
        "addMin": [(lo, OVERFLOW), (lo + 1, OVERFLOW), (-6, OVERFLOW), (-5, OVERFLOW), (-4, OVERFLOW), (-1, OVERFLOW),
            (0, lo), (1, lo + 1), (4, lo + 4), (5, lo + 5), (6, lo + 6), (hi - 1, -2), (hi, -1)],
        "addNamed": [(lo, lo + 5), (lo + 1, lo + 6), (-6, -1), (-5, 0), (-4, 1), (-1, 4), (0, 5), (1, 6), (4, 9),
            (5, 10), (6, 11), (hi - 6, hi - 1), (hi - 5, hi), (hi - 4, OVERFLOW), (hi - 1, OVERFLOW), (hi, OVERFLOW)],
        "addFolded": [(lo, lo + 7), (lo + 1, lo + 8), (-6, 1), (-5, 2), (-4, 3), (-1, 6), (0, 7), (1, 8), (4, 11),
            (5, 12), (6, 13), (hi - 8, hi - 1), (hi - 7, hi), (hi - 6, OVERFLOW), (hi - 1, OVERFLOW), (hi, OVERFLOW)],
        "subOne": [(lo, OVERFLOW), (lo + 1, lo), (lo + 2, lo + 1), (-6, -7), (-5, -6), (-4, -5), (-1, -2), (0, -1),
            (1, 0), (4, 3), (5, 4), (6, 5), (hi - 1, hi - 2), (hi, hi - 1)],
        "subFive": [(lo, OVERFLOW), (lo + 1, OVERFLOW), (lo + 4, OVERFLOW), (lo + 5, lo), (lo + 6, lo + 1), (-6, -11),
            (-5, -10), (-4, -9), (-1, -6), (0, -5), (1, -4), (4, -1), (5, 0), (6, 1), (hi - 1, hi - 6), (hi, hi - 5)],
        "fiveSub": [(lo, OVERFLOW), (lo + 1, OVERFLOW), (lo + 5, OVERFLOW), (lo + 6, hi), (lo + 7, hi - 1), (-6, 11),
            (-5, 10), (-4, 9), (-1, 6), (0, 5), (1, 4), (4, 1), (5, 0), (6, -1), (hi - 1, lo + 7), (hi, lo + 6)],
        "subMinusFive": [(lo, lo + 5), (lo + 1, lo + 6), (-6, -1), (-5, 0), (-4, 1), (-1, 4), (0, 5), (1, 6), (4, 9),
            (5, 10), (6, 11), (hi - 6, hi - 1), (hi - 5, hi), (hi - 4, OVERFLOW), (hi - 1, OVERFLOW), (hi, OVERFLOW)],
        "minusFiveSub": [(lo, hi - 4), (lo + 1, hi - 5), (-6, 1), (-5, 0), (-4, -1), (-1, -4), (0, -5), (1, -6),
            (4, -9), (5, -10), (6, -11), (hi - 5, lo + 1), (hi - 4, lo), (hi - 3, OVERFLOW), (hi - 1, OVERFLOW),
            (hi, OVERFLOW)],
        "zeroSub": [(lo, OVERFLOW), (lo + 1, hi), (lo + 2, hi - 1), (-6, 6), (-5, 5), (-4, 4), (-1, 1), (0, 0), (1, -1),
            (4, -4), (5, -5), (6, -6), (hi - 1, lo + 2), (hi, lo + 1)],
        "subMax": [(lo, OVERFLOW), (lo + 1, OVERFLOW), (-6, OVERFLOW), (-5, OVERFLOW), (-4, OVERFLOW), (-2, OVERFLOW),
            (-1, lo), (0, lo + 1), (1, lo + 2), (4, lo + 5), (5, lo + 6), (6, lo + 7), (hi - 1, -1), (hi, 0)],
        "subMin": [(lo, 0), (lo + 1, 1), (-6, hi - 5), (-5, hi - 4), (-4, hi - 3), (-2, hi - 1), (-1, hi),
            (0, OVERFLOW), (1, OVERFLOW), (4, OVERFLOW), (5, OVERFLOW), (6, OVERFLOW), (hi - 1, OVERFLOW),
            (hi, OVERFLOW)],
        "maxSub": [(lo, OVERFLOW), (lo + 1, OVERFLOW), (-6, OVERFLOW), (-5, OVERFLOW), (-4, OVERFLOW), (-1, OVERFLOW),
            (0, hi), (1, hi - 1), (4, hi - 4), (5, hi - 5), (6, hi - 6), (hi - 1, 1), (hi, 0)],
        "minSub": [(lo, 0), (lo + 1, -1), (-6, lo + 6), (-5, lo + 5), (-4, lo + 4), (-1, lo + 1), (0, lo),
            (1, OVERFLOW), (4, OVERFLOW), (5, OVERFLOW), (6, OVERFLOW), (hi - 1, OVERFLOW), (hi, OVERFLOW)],
        "mulZero": [(lo, 0), (lo + 1, 0), (-6, 0), (-5, 0), (-4, 0), (-1, 0), (0, 0), (1, 0), (4, 0), (5, 0), (6, 0),
            (hi - 1, 0), (hi, 0)],
        "mulOne": [(lo, lo), (lo + 1, lo + 1), (-6, -6), (-5, -5), (-4, -4), (-1, -1), (0, 0), (1, 1), (4, 4), (5, 5),
            (6, 6), (hi - 1, hi - 1), (hi, hi)],
        "mulMinusOne": [(lo, OVERFLOW), (lo + 1, hi), (lo + 2, hi - 1), (-6, 6), (-5, 5), (-4, 4), (-1, 1), (0, 0),
            (1, -1), (4, -4), (5, -5), (6, -6), (hi - 1, lo + 2), (hi, lo + 1)],
        "mulTwo": [(lo, OVERFLOW), (lo + 1, OVERFLOW), (-(hi // 2) - 2, OVERFLOW), (-(hi // 2) - 1, lo),
            (-(hi // 2), lo + 2), (-6, -12), (-5, -10), (-4, -8), (-1, -2), (0, 0), (1, 2), (4, 8), (5, 10), (6, 12),
            (-(lo // 2) - 2, hi - 3), (-(lo // 2) - 1, hi - 1), (-(lo // 2), OVERFLOW), (hi - 1, OVERFLOW),
            (hi, OVERFLOW)],
        "mulThree": [(lo, OVERFLOW), (lo + 1, OVERFLOW), (-(hi // 3) - 1, OVERFLOW), (-(hi // 3), lo + 2),
            (-(hi // 3) + 1, lo + 5), (-6, -18), (-5, -15), (-4, -12), (-1, -3), (0, 0), (1, 3), (4, 12), (5, 15),
            (6, 18), (-(lo // 3) - 2, hi - 4), (-(lo // 3) - 1, hi - 1), (-(lo // 3), OVERFLOW), (hi - 1, OVERFLOW),
            (hi, OVERFLOW)],
        "threeMul": [(lo, OVERFLOW), (lo + 1, OVERFLOW), (-(hi // 3) - 1, OVERFLOW), (-(hi // 3), lo + 2),
            (-(hi // 3) + 1, lo + 5), (-6, -18), (-5, -15), (-4, -12), (-1, -3), (0, 0), (1, 3), (4, 12), (5, 15),
            (6, 18), (-(lo // 3) - 2, hi - 4), (-(lo // 3) - 1, hi - 1), (-(lo // 3), OVERFLOW), (hi - 1, OVERFLOW),
            (hi, OVERFLOW)],
        "mulMinusThree": [(lo, OVERFLOW), (lo + 1, OVERFLOW), (-(hi // 3) - 1, OVERFLOW), (-(hi // 3), hi - 1),
            (-(hi // 3) + 1, hi - 4), (-6, 18), (-5, 15), (-4, 12), (-1, 3), (0, 0), (1, -3), (4, -12), (5, -15),
            (6, -18), (-(lo // 3) - 2, lo + 5), (-(lo // 3) - 1, lo + 2), (-(lo // 3), OVERFLOW), (hi - 1, OVERFLOW),
            (hi, OVERFLOW)],
        "minusThreeMul": [(lo, OVERFLOW), (lo + 1, OVERFLOW), (-(hi // 3) - 1, OVERFLOW), (-(hi // 3), hi - 1),
            (-(hi // 3) + 1, hi - 4), (-6, 18), (-5, 15), (-4, 12), (-1, 3), (0, 0), (1, -3), (4, -12), (5, -15),
            (6, -18), (-(lo // 3) - 2, lo + 5), (-(lo // 3) - 1, lo + 2), (-(lo // 3), OVERFLOW), (hi - 1, OVERFLOW),
            (hi, OVERFLOW)],
        "mulMax": [(lo, OVERFLOW), (lo + 1, OVERFLOW), (-6, OVERFLOW), (-5, OVERFLOW), (-4, OVERFLOW), (-2, OVERFLOW),
            (-1, lo + 1), (0, 0), (1, hi), (2, OVERFLOW), (4, OVERFLOW), (5, OVERFLOW), (6, OVERFLOW),
            (hi - 1, OVERFLOW), (hi, OVERFLOW)],
        "mulMin": [(lo, OVERFLOW), (lo + 1, OVERFLOW), (-6, OVERFLOW), (-5, OVERFLOW), (-4, OVERFLOW), (-1, OVERFLOW),
            (0, 0), (1, lo), (2, OVERFLOW), (4, OVERFLOW), (5, OVERFLOW), (6, OVERFLOW), (hi - 1, OVERFLOW),
            (hi, OVERFLOW)],
        "mulNamed": [(lo, OVERFLOW), (lo + 1, OVERFLOW), (-(hi // 5) - 1, OVERFLOW), (-(hi // 5), lo + 3),
            (-(hi // 5) + 1, lo + 8), (-6, -30), (-5, -25), (-4, -20), (-1, -5), (0, 0), (1, 5), (4, 20), (5, 25),
            (6, 30), (-(lo // 5) - 2, hi - 7), (-(lo // 5) - 1, hi - 2), (-(lo // 5), OVERFLOW), (hi - 1, OVERFLOW),
            (hi, OVERFLOW)],
        "addAssign": [(lo, lo + 5), (lo + 1, lo + 6), (-6, -1), (-5, 0), (-4, 1), (-1, 4), (0, 5), (1, 6), (4, 9),
            (5, 10), (6, 11), (hi - 6, hi - 1), (hi - 5, hi), (hi - 4, OVERFLOW), (hi - 1, OVERFLOW), (hi, OVERFLOW)],
        "subAssign": [(lo, OVERFLOW), (lo + 1, OVERFLOW), (lo + 4, OVERFLOW), (lo + 5, lo), (lo + 6, lo + 1), (-6, -11),
            (-5, -10), (-4, -9), (-1, -6), (0, -5), (1, -4), (4, -1), (5, 0), (6, 1), (hi - 1, hi - 6), (hi, hi - 5)],
        "mulAssign": [(lo, OVERFLOW), (lo + 1, OVERFLOW), (-(hi // 3) - 1, OVERFLOW), (-(hi // 3), lo + 2),
            (-(hi // 3) + 1, lo + 5), (-6, -18), (-5, -15), (-4, -12), (-1, -3), (0, 0), (1, 3), (4, 12), (5, 15),
            (6, 18), (-(lo // 3) - 2, hi - 4), (-(lo // 3) - 1, hi - 1), (-(lo // 3), OVERFLOW), (hi - 1, OVERFLOW),
            (hi, OVERFLOW)],
    }


AT_64_BITS = ("mulZero", "mulOne", "mulMinusOne", "mulTwo", "mulThree", "threeMul", "mulMinusThree", "minusThreeMul",
    "mulMax", "mulMin", "mulNamed", "mulAssign")  # at 64 bits only `*` takes this form


@pytest.mark.parametrize("profile", ["arc4", "evm"])
def test_signed_arithmetic_with_a_constant(harness, via_ir, profile):
    app = harness.deploy(compile_app(harness, "signed_arithmetic_with_constants", via_ir, profile),
                         "SignedArithmeticWithConstants")
    wrong = []
    for bits in (256, 128, 64):
        kind = f"int{bits}"
        for name, cases in results(-(1 << (bits - 1)), (1 << (bits - 1)) - 1).items():
            if bits == 64 and name not in AT_64_BITS:
                continue
            for value, expected in cases:
                signature = f"{name}{bits}({kind})"
                if expected == OVERFLOW:
                    dual_call(harness, app, profile, signature, (value,), (kind,), reverts=Panic(0x11), signed=True)
                else:
                    got = dual_call(harness, app, profile, signature, (value,), (kind,), signed=True)
                    if got != (expected,):
                        wrong.append((signature, value, got, expected))
    assert not wrong, (len(wrong), wrong[:20])
