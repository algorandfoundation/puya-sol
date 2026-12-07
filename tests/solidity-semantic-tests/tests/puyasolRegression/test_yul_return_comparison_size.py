"""A Yul `return(p, n)` whose size is a comparison (one byte or none) compiles and returns that many bytes.
Expectations: solc 0.8.38 (1835d247) on py-evm, legacy and via-IR."""

import pytest

from framework.dual import compile_app
from framework.evm import evm_call_result, return_data

CASES = [("oneByteWhenLess(uint256,uint256)", (1, 2), b"\xab"), ("oneByteWhenLess(uint256,uint256)", (2, 1), b""),
         ("oneByteWhenLess(uint256,uint256)", (2, 2), b""), ("oneByteWhenZero(uint256)", (0,), b"\xcd"),
         ("oneByteWhenZero(uint256)", (5,), b"")]


@pytest.mark.parametrize("via_ir", [False, True], ids=["legacy", "via-ir"])
@pytest.mark.parametrize("profile", ["arc4", "evm"])
def test_a_comparison_as_the_size_of_a_yul_return(harness, via_ir, profile):
    # The backend refused the program: the size was compared with a constant typed bool.
    artifacts = compile_app(harness, "yul_return_comparison_size", via_ir, profile)
    if profile == "evm":
        app = harness.deploy(artifacts, "YulReturnComparisonSize")
        for signature, arguments, returned in CASES:
            assert return_data(evm_call_result(harness, app, signature, arguments)) == returned, (signature, arguments)
