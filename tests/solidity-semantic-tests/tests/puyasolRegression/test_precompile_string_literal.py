"""A string literal as the data of a low-level call to a precompile: `address(1).staticcall("")`.

The literal reaches the precompile typed as a string, and the precompiles that read their input through a helper
(ecrecover, ripemd160, modexp, bn254 add and mul) stopped the build with an internal compiler error ("argument 'bytes'
is string, the callee declares bytes"). Expectations: solc 0.8.33 on the EVM (anvil).
"""
from framework.dual import compile_app, dual_call

RIPEMD160_ABC = bytes(12) + bytes.fromhex("8eb208f7e05d987a9b044a8e98c6b087f15a0bfc")
CASES = (
    ("ecrecoverEmpty()", b""),
    ("ecrecoverViaCall()", b""),
    ("ripemd160Literal()", RIPEMD160_ABC),
    ("bn254AddEmpty()", bytes(64)),
    ("bn254MulEmpty()", bytes(64)),
)


def test_string_literal_reaches_the_precompile_as_bytes(harness, via_ir, profile):
    app = harness.deploy(compile_app(harness, "precompile_string_literal", via_ir, profile),
                         "PrecompileStringLiteral")
    for sig, expected in CASES:
        assert dual_call(harness, app, profile, sig, returns=("bool", "bytes")) == (True, expected), sig
