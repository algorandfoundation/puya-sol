"""Parameters of an inlined Yul function (one that ends the call with `return`) are 256-bit words.

The inliner typed each parameter by its argument's carrier: a `lt(a, b)` argument made `x` a bool,
so `x := add(x, 1)` stored back 1 instead of 2, and a `returndatasize()` argument kept `not(x)` at
64 bits (2^64 - 1). Solidity variables already arrive as words (guards). Expectations: legacy and
via-IR solc 0.8.34.
"""
import pytest

from framework import as_int

SOURCE = "puyasolRegression/contracts/yul_inline_param_word.sol"
MODES = [
    pytest.param({}, id="via-ir"),
    pytest.param({"via_yul_behavior": False}, id="legacy"),
]
CASES = [
    pytest.param("boolArgument(uint256,uint256)", (1, 2), 2, id="bool-true"),
    pytest.param("boolArgument(uint256,uint256)", (2, 1), 1, id="bool-false"),
    pytest.param("builtinArgument()", (), 2**256 - 1, id="uint64-builtin"),
    pytest.param("narrowArgument(uint64)", (5,), 2**256 - 6, id="uint64-variable"),
    pytest.param("shiftedArgument(uint64)", (3,), 3 << 128, id="uint64-variable-shift"),
    pytest.param("memoryArgument(uint256)", (41,), 42, id="memory-pointer"),
]


@pytest.mark.parametrize("mode", MODES)
@pytest.mark.parametrize("sig,args,expected", CASES)
def test_inlined_yul_parameter_is_a_word(harness, mode, sig, args, expected):
    app = harness.deploy(harness.compile(SOURCE, **mode), "YulInlineParamWord")
    assert as_int(harness.call(app, sig, *args).abi_return) == expected
