"""Tests for the constantEvaluator category."""

from framework import as_int


def test_negative_fractional_mod(harness):
    app = harness.compile_and_deploy("constantEvaluator/contracts/negative_fractional_mod.sol")
    # f() -> 11, 10
    r = harness.call(app, "f()")
    assert tuple(as_int(x) for x in r.abi_return) == (11, 10)

def test_rounding(harness):
    app = harness.compile_and_deploy("constantEvaluator/contracts/rounding.sol")
    # f() -> 2, 2, 2, 2
    r = harness.call(app, "f()")
    assert tuple(as_int(x) for x in r.abi_return) == (2, 2, 2, 2)
