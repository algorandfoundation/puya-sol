"""Tests for the accessor category."""

from framework import as_int


def test_accessor_for_const_state_variable(harness):
    app = harness.compile_and_deploy("accessor/contracts/accessor_for_const_state_variable.sol")
    # ticketPrice() -> 555
    assert as_int(harness.call(app, "ticketPrice()").abi_return) == 555

def test_accessor_for_state_variable(harness):
    app = harness.compile_and_deploy("accessor/contracts/accessor_for_state_variable.sol")
    # ticketPrice() -> 500
    assert as_int(harness.call(app, "ticketPrice()").abi_return) == 500
