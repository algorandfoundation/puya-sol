"""A fallback that swallows a typed call, and the code length a constructor sees; measured on legacy solc 0.8.34 + py-evm (legacy and via-IR agree)."""
from framework import Harness
from framework.revert import Check


def test_fallback_swallowed_typed_call_reverts(harness: Harness):
    # EVM: the callee's fallback returns no data, so decoding foo()'s uint256
    # reverts. AVM used to decode the missing return record as 0 (-> 100).
    app = harness.compile_and_deploy("puyasolRegression/contracts/swallowed_call_and_ctor_code.sol", "SwallowedCallCaller",
                                     postinit_inner_txns=2)
    harness.call(app, "callFoo()", extra_fee=4000, expect_revert=Check('invalid number of bytes for arc4.uint256'))


def test_code_length_in_constructor_internal_call(harness: Harness):
    # EVM: true, true while constructing (internal functions included), false after.
    app = harness.compile_and_deploy("puyasolRegression/contracts/swallowed_call_and_ctor_code.sol", "CodeLengthInConstructor")
    assert harness.call(app, "sawNoCode()").abi_return is True
    assert harness.call(app, "sawNoCodeAsm()").abi_return is True
    assert harness.call(app, "nowNoCode()").abi_return is False
