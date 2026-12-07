"""Every source form that re-points a parameter leaves the caller's variable alone.

The family of test_repoint_parameter_callee.py: `delete a`, `(a, b) = (b, a)`, `(a, n) = f()`, `(a = b).length`,
a branch, a loop, structs, nested and fixed arrays, bytes, strings, a Yul assignment, a returned alias, a calldata
slice, in free, library, bound, contract-internal and public functions, and a modifier re-pointing its own
parameter. Expected values are solc 0.8.38's on py-evm; one differs between the pipelines (a modifier that writes
its parameter, then re-points it).
"""
from framework.dual import compile_app, dual_call

CASES = (  # signature, arguments, legacy value, via-IR value
    ("vDelete()", (), 3, 3),
    ("vSwap()", (), 5335, 5335),
    ("vTupleCall()", (), 4043, 4043),
    ("vInExpr()", (), 53, 53),
    ("vCond(bool)", (True,), 63, 63),
    ("vCond(bool)", (False,), 33, 33),
    ("vLoop()", (), 53, 53),
    ("vStruct()", (), 770177, 770177),
    ("vStructMember()", (), 55, 55),
    ("vNested()", (), 32, 32),
    ("vElement()", (), 44, 44),
    ("vFixed()", (), 81, 81),
    ("vBytes()", (), 63, 63),
    ("vString()", (), 23, 23),
    ("vAsm()", (), 53, 53),
    ("vRet()", (), 335, 335),
    ("vCdSlice(uint256[])", ([1, 2, 3],), 23, 23),
    ("vWriteRepointWrite()", (), 75, 75),
    ("vDeleteStruct()", (), 4, 4),
    ("vCompound(bool)", (True,), 519, 519),
    ("vCompound(bool)", (False,), 391, 391),
    ("vLDelete()", (), 3, 3),
    ("vLSwap()", (), 5335, 5335),
    ("vLStruct()", (), 770177, 770177),
    ("vLBound()", (), 83, 83),
    ("vCDelete()", (), 3, 3),
    ("vCSwap()", (), 5335, 5335),
    ("vCTupleCall()", (), 4043, 4043),
    ("vCInExpr()", (), 53, 53),
    ("pDelete(uint256[])", ([1, 2, 3],), 0, 0),
    ("pSwap(uint256[],uint256[])", ([1, 2, 3], [4, 5]), 23, 23),
    ("mOwn()", (), 33, 33),
    ("mOwnS()", (), 94, 99),
    ("mDel()", (), 33, 33),
)


def test_every_way_to_repoint_a_parameter(harness, via_ir, profile):
    app = harness.deploy(compile_app(harness, "repoint_parameter_forms", via_ir, profile), "RepointParameterForms")
    for sig, args, legacy, ir in CASES:
        assert dual_call(harness, app, profile, sig, args) == (ir if via_ir else legacy,), sig
