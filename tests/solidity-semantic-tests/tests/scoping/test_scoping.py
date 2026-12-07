"""Tests for the scoping category."""

from framework import as_int


def test_c99_scoping_activation(harness):
    app = harness.compile_and_deploy("scoping/contracts/c99_scoping_activation.sol")
    # f() -> 3
    assert as_int(harness.call(app, "f()").abi_return) == 3
    # g() -> 0
    assert as_int(harness.call(app, "g()").abi_return) == 0
    # h() -> 3, 3, 4
    r = harness.call(app, "h()")
    assert tuple(as_int(x) for x in r.abi_return) == (3, 3, 4)
    # i() -> 3, 3
    r = harness.call(app, "i()")
    assert tuple(as_int(x) for x in r.abi_return) == (3, 3)
