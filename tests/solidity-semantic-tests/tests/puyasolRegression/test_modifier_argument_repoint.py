"""A modifier argument that reads a parameter the function body re-points.

`function f(uint256[] calldata p) external needs(p.length) { p = p[1:]; ... }`: the body works on a local of its
own for `p`, and the modifier's argument was lowered through that local before anything had assigned it, so every
call failed ("extract_uint16 arg 0 wanted []byte but got uint64"). The argument reads the parameter itself; under
the legacy pipeline a second run of the body (`_; _;`) evaluates it on what the first run left. Expected values
are solc 0.8.38's on py-evm.
"""
from framework.dual import compile_app, dual_call
from framework.revert import ErrorString

CASES = (  # signature, arguments, legacy value, via-IR value (None: reverts)
    ("cdGuard(uint256[])", ([1, 2, 3],), 2, 2),
    ("cdGuard2(uint256[])", ([1, 2, 3],), 102, 102),
    ("cdGuard(uint256[])", ([],), None, None),
    ("cdLink(uint256[])", ([1, 2, 3],), 2, 2),
    ("trace()", (), 3, 3),
    ("memGuard(uint256[])", ([1, 2, 3],), 7, 7),
    ("memLink(uint256[])", ([1, 2, 3],), 7, 7),
    ("trace()", (), 33, 33),
    ("structLink((uint256,uint256))", ((5, 6),), 40, 40),
    ("trace()", (), 335, 335),
    ("twiceLink(uint256[])", ([1, 2, 3],), 7, 5),
    ("trace()", (), 33535, 33533),
)


def test_modifier_argument_reads_the_parameter_as_passed(harness, via_ir, profile):
    app = harness.deploy(compile_app(harness, "modifier_argument_repoint", via_ir, profile),
                         "ModifierArgumentRepoint", extra_funding_microalgos=2_000_000)
    for sig, args, legacy, ir in CASES:
        expected = ir if via_ir else legacy
        types = ["(uint256,uint256)"] if sig.startswith("structLink") else None  # the EVM helper parses flat types
        if expected is None:
            dual_call(harness, app, profile, sig, args, reverts=ErrorString('empty'), types=types)
        else:
            assert dual_call(harness, app, profile, sig, args, types=types) == (expected,), sig
