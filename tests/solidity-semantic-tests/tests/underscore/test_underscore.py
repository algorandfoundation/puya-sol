"""Tests for the underscore category."""

from framework import as_int


def test_as_function(harness):
    app = harness.compile_and_deploy("underscore/contracts/as_function.sol")
    # _() -> 88
    assert as_int(harness.call(app, "_()").abi_return) == 88
    # g() -> 88
    assert as_int(harness.call(app, "g()").abi_return) == 88
    # h() -> 33
    assert as_int(harness.call(app, "h()").abi_return) == 33
