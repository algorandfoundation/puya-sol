"""Signed `/`, `%` and `>>` of at most 64 bits whose right operand is a constant.

The builders of these three decided "shared helper or inline body" in the argument list that also moved the
operand away (`f(!isConstant(*right), {std::move(left), std::move(right)})`). The order of a call's arguments is
unspecified: g++ built the operand list first, the test read an emptied pointer, and every operand took the
shared helper; another host compiler would have emitted other programs. The inline body, measured, made programs
larger (Puya already inlines a single use and folds the constant there), so the rule is now the one g++ happened
to produce: one shared body, for a constant operand too.

Expected values are solc 0.8.38's on py-evm, the same on both pipelines; the full grid has 584 + 62 calls.
"""
import pytest

from framework.dual import awst_nodes, compile_app, compile_source, dual_call
from framework.revert import Panic

MIN, MAX = -2**63, 2**63 - 1
OVERFLOW, ZERO = "Panic(0x11)", "Panic(0x12)"

CASES = {
    "div3(int64)": [(MIN, -3074457345618258602), (-7, -2), (7, 2), (MAX, 3074457345618258602)],
    "divNeg3(int64)": [(MIN, 3074457345618258602), (-7, 2), (7, -2), (MAX, -3074457345618258602)],
    "div1(int64)": [(MIN, MIN), (-7, -7), (7, 7), (MAX, MAX)],
    "divNeg1(int64)": [(MIN, OVERFLOW), (-7, 7), (7, -7), (MAX, -9223372036854775807)],
    "divK(int64)": [(MIN, 1317624576693539401), (-7, 1), (7, -1), (MAX, -1317624576693539401)],
    "divSum(int64)": [(MIN, -3074457345618258602), (-7, -2), (7, 2), (MAX, 3074457345618258602)],
    "mod3(int64)": [(MIN, -2), (-7, -1), (7, 1), (MAX, 1)],
    "modNeg3(int64)": [(MIN, -2), (-7, -1), (7, 1), (MAX, 1)],
    "modNeg1(int64)": [(MIN, 0), (-7, 0), (7, 0), (MAX, 0)],
    "modK(int64)": [(MIN, -1), (-7, 0), (7, 0), (MAX, 0)],
    "sar0(int64)": [(MIN, MIN), (-7, -7), (7, 7), (MAX, MAX)],
    "sar3(int64)": [(MIN, -1152921504606846976), (-7, -1), (7, 0), (MAX, 1152921504606846975)],
    "sar63(int64)": [(MIN, -1), (-7, -1), (7, 0), (MAX, 0)],
    "sar64(int64)": [(MIN, -1), (-7, -1), (7, 0), (MAX, 0)],
    "sar200(int64)": [(MIN, -1), (-7, -1), (7, 0), (MAX, 0)],
    "sar300(int64)": [(MIN, -1), (-7, -1), (7, 0), (MAX, 0)],
    "uncheckedDivNeg1(int64)": [(MIN, MIN), (-7, 7), (7, -7), (MAX, -9223372036854775807)],
    "uncheckedDiv3(int64)": [(MIN, -3074457345618258602), (-7, -2), (7, 2), (MAX, 3074457345618258602)],
    "uncheckedModNeg3(int64)": [(MIN, -2), (-7, -1), (7, 1), (MAX, 1)],
    "divAssign(int64)": [(MIN, -3074457345618258602), (-7, -2), (7, 2), (MAX, 3074457345618258602)],
    "modAssign(int64)": [(MIN, -2), (-7, -1), (7, 1), (MAX, 1)],
    "sarAssign(int64)": [(MIN, -2305843009213693952), (-7, -2), (7, 1), (MAX, 2305843009213693951)],
    "constLeft(int64)": [(MIN, 0), (-7, -14), (-1, -100), (0, ZERO), (7, 14), (MAX, 0)],
    "div8(int8)": [(-128, -42), (-7, -2), (127, 42)],
    "div8Neg1(int8)": [(-128, OVERFLOW), (-7, 7), (127, -127)],
    "unchecked8Neg1(int8)": [(-128, -128), (-7, 7), (127, -127)],
    "mod16(int16)": [(-32768, -3), (-7, -2), (32767, 2)],
    "sar32(int32)": [(-2147483648, -67108864), (-7, -1), (2147483647, 67108863)],
    "div40(int40)": [(-549755813888, -549755813), (-7, 0), (549755813887, 549755813)],
    "div56Neg1(int56)": [(-36028797018963968, OVERFLOW), (-7, 7), (36028797018963967, -36028797018963967)],
    "divVar(int64,int64)": [
         ((MIN, -1), OVERFLOW), ((MIN, 1), MIN), ((MIN, MIN), 1), ((MAX, -1), -9223372036854775807), ((7, 3), 2),
        ((-7, 3), -2), ((7, -3), -2), ((-7, -3), 2), ((0, 5), 0), ((5, 0), ZERO), ((-5, 0), ZERO), ((1, MAX), 0),
        ((MIN, 2), -4611686018427387904)],
    "modVar(int64,int64)": [
         ((MIN, -1), 0), ((MIN, 1), 0), ((MIN, MIN), 0), ((MAX, -1), 0), ((7, 3), 1), ((-7, 3), -1), ((7, -3), 1),
        ((-7, -3), -1), ((0, 5), 0), ((5, 0), ZERO), ((-5, 0), ZERO), ((1, MAX), 1), ((MIN, 2), 0)],
    "sarVar(int64,uint8)": [
         ((MIN, 0), MIN), ((MIN, 63), -1), ((MIN, 64), -1), ((-8, 3), -1), ((8, 3), 1), ((MAX, 255), 0)],
}


def test_signed_operations_by_a_constant(harness, via_ir, profile):
    app = harness.deploy(compile_app(harness, "signed_constant_operands", via_ir, profile), "SignedConstantOperands")
    for sig, cases in CASES.items():
        kind = sig[sig.index("(") + 1:sig.index(")")].split(",")[0]
        for args, expected in cases:
            args = args if isinstance(args, tuple) else (args,)
            if expected in (OVERFLOW, ZERO):
                dual_call(harness, app, profile, sig, args, (kind,), reverts=Panic(0x11 if expected == OVERFLOW else 0x12))
            else:
                assert dual_call(harness, app, profile, sig, args, (kind,), signed=True) == (expected,), (sig, args)


# In call order: the three `call*` functions add 10 to `counter` once per call.
EFFECTS = (
    ("callDiv()", (), (3, 10)),
    ("callMod()", (), (-6, 20)),
    ("callSar()", (), (-8, 30)),
    ("callDiv()", (), (13, 40)),
    ("callMod()", (), (-1, 50)),
    ("callSar()", (), (-15, 60)),
    ("incDiv(int64)", (MIN,), (-3074457345618258602, -9223372036854775807)),
    ("preIncMod(int64)", (MIN,), OVERFLOW),
    ("chained(int64)", (MIN,), (0,)),
    ("selected(int64,bool)", (MIN, False), (-3074457345618258602,)),
    ("selected(int64,bool)", (MIN, True), OVERFLOW),
    ("narrowed(int64)", (MIN,), (0,)),
    ("uncheckedChain(int64)", (MIN,), (-2,)),
    ("incDiv(int64)", (-7,), (-2, -6)),
    ("preIncMod(int64)", (-7,), (-2, -8)),
    ("chained(int64)", (-7,), (0,)),
    ("selected(int64,bool)", (-7, False), (-2,)),
    ("selected(int64,bool)", (-7, True), (2,)),
    ("narrowed(int64)", (-7,), (0,)),
    ("uncheckedChain(int64)", (-7,), (2,)),
    ("incDiv(int64)", (7,), (2, 8)),
    ("preIncMod(int64)", (7,), (0, 6)),
    ("chained(int64)", (7,), (-1,)),
    ("selected(int64,bool)", (7, False), (2,)),
    ("selected(int64,bool)", (7, True), (-2,)),
    ("narrowed(int64)", (7,), (0,)),
    ("uncheckedChain(int64)", (7,), (-2,)),
    ("incDiv(int64)", (MAX,), OVERFLOW),
    ("preIncMod(int64)", (MAX,), (0, 9223372036854775806)),
    ("chained(int64)", (MAX,), (-1,)),
    ("selected(int64,bool)", (MAX, False), (3074457345618258602,)),
    ("selected(int64,bool)", (MAX, True), (-3074457345618258602,)),
    ("narrowed(int64)", (MAX,), (-1,)),
    ("uncheckedChain(int64)", (MAX,), (-2,)),
    ("widened(int8)", (-128,), (-106,)),
    ("widened(int8)", (-7,), (-6,)),
    ("widened(int8)", (7,), (5,)),
    ("widened(int8)", (127,), (105,)),
    ("looped(int64)", (1,), (-1,)),
    ("looped(int64)", (9,), (-5,)),
    ("stored(int64)", (MIN,), (-3,)),
    ("stored(int64)", (-7,), (-1537228672809129303,)),
    ("stored(int64)", (7,), (-1537228672809129305,)),
    ("stored(int64)", (MAX,), (-3074457345618258605,)),
)
RETURNS = {"callDiv()": 2, "callMod()": 2, "callSar()": 2, "incDiv(int64)": 2, "preIncMod(int64)": 2}


def test_the_left_operand_is_evaluated_once(harness, via_ir, profile):
    app = harness.deploy(compile_app(harness, "signed_constant_operands", via_ir, profile), "SignedConstantOperands")
    for sig, args, expected in EFFECTS:
        kinds = ("int16",) if sig.startswith("narrowed") else ("int64",) * RETURNS.get(sig, 1)
        if expected == OVERFLOW:
            dual_call(harness, app, profile, sig, args, kinds, reverts=Panic(0x11))
        else:
            assert dual_call(harness, app, profile, sig, args, kinds, signed=True) == expected, (sig, args)


@pytest.mark.parametrize("body, helper", [
    ("return a / 3;", "__puyasol_math_sdiv64_checked"), ("return a / b;", "__puyasol_math_sdiv64_checked"),
    ("return a % -3;", "__puyasol_math_smod64"), ("return a % b;", "__puyasol_math_smod64"),
    ("return a >> 3;", "__puyasol_math_sar64"), ("return a >> uint8(uint64(b));", "__puyasol_math_sar64"),
])
def test_a_constant_right_operand_uses_the_shared_body(tmp_path, body, helper):
    source = "contract C { function f(int64 a, int64 b) external pure returns (int64) { b; " + body + " } }"
    result, roots, _ = compile_source(tmp_path, source)
    assert result.returncode == 0, result.stderr[-2000:]
    helpers = {node.get("id") for node in awst_nodes(roots) if node.get("_type") == "Subroutine"
               and str(node.get("id", "")).startswith("__puyasol_math_")}
    assert helpers == {helper}
