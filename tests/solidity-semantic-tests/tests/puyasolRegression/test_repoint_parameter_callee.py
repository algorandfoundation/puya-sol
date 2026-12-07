"""A free or internal library function that re-points a reference parameter leaves its caller's variable alone.

The callee's parameter is a mutable value Puya hands back to the caller on return, so `a = new uint256[](7)` in
`freeMem(a)` changed `a` in the caller too (71 on the EVM, 77 here): the shadow local that contract functions
give such a parameter was missing for free and library functions. Expected values are solc 0.8.38's on py-evm,
the same on both pipelines.
"""
from framework.dual import compile_app, dual_call

CASES = (  # signature, arguments, value
    ("viaFreeMem(uint256[])", ([5],), 71),
    ("viaFreeStruct((uint256))", ((9,),), 4009),
    ("viaFreeCd(uint256[],uint256[])", ([5], [1, 2, 3]), 31),
    ("viaFreeTwice(uint256[])", ([5],), 41),
    ("viaLibCd(uint256[],uint256[])", ([5], [1, 2, 3]), 31),
    ("viaLibMem(uint256[])", ([5],), 71),
    ("viaLibNoReturn(uint256[])", ([5],), 1),
    ("viaLibWrite(uint256[])", ([5],), 2211),
    ("viaInMem(uint256[])", ([5],), 71),
)


def test_a_callee_repointing_its_parameter_keeps_the_callers_reference(harness, via_ir, profile):
    app = harness.deploy(compile_app(harness, "repoint_parameter_callee", via_ir, profile), "RepointParameterCallee")
    for sig, args, expected in CASES:
        assert dual_call(harness, app, profile, sig, args) == (expected,), sig
