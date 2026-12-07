"""Opaque low-level self-calls in the ARC4 profile (runtime-built EVM calldata)."""

from framework import as_int


def test_opaque_self_calls_route_through_the_copy(harness):
    app = harness.compile_and_deploy("puyasolRegression/contracts/self_call_opaque_arc4.sol", "SelfCallOpaque")
    assert as_int(harness.call(app, "batch(uint256[])", [2, 3]).abi_return) == 5
    assert as_int(harness.call(app, "total()").abi_return) == 5
    assert harness.call(app, "senderIsSelf()").abi_return is True
