"""Tests for the receive category."""

from framework import as_int
from framework.revert import Check, RawRevert


def test_empty_calldata_calls_receive(harness):
    app = harness.compile_and_deploy("receive/contracts/empty_calldata_calls_receive.sol")
    # x() -> 0
    assert as_int(harness.call(app, "x()").abi_return) == 0
    # bare call (no calldata) → receive() ++x → x = 1
    harness.call_bare(app)
    assert as_int(harness.call(app, "x()").abi_return) == 1
    # bare call with 1 wei → receive() ++x → x = 2
    harness.call_bare(app, payment_wei=1)
    assert as_int(harness.call(app, "x()").abi_return) == 2
    # x() with payment_wei=1 — there's no receive() match because args are non-empty;
    # contract has no fallback, so this reverts.
    harness.call(app, "x()", payment_wei=1, expect_revert=Check('not payable'))
    # bare call with garbage payload — no fallback defined; should revert.
    harness.call_raw(app, selector=None, extra_args=(bytes.fromhex("00"),), expect_revert=RawRevert(b""))
    # same with a payment — reverts (no fallback). 1 ether as 10^18 microAlgos is more than the sender
    # holds, and the call would fail on that instead.
    harness.call_raw(
        app, selector=None, extra_args=(bytes.fromhex("00"),),
        payment_wei=1_000_000, expect_revert=RawRevert(b""),
    )

def test_ether_and_data(harness):
    app = harness.compile_and_deploy("receive/contracts/ether_and_data.sol")
    # bare call with 1 ether → receive() succeeds (payable, no body).
    # Note: 1 ether = 1e18 microalgos is more than the test account holds; use small amount.
    harness.call_bare(app, payment_wei=1)
    # bare call with payload but no receive() match for non-empty calldata → revert
    harness.call_raw(
        app, selector=None, extra_args=((1).to_bytes(32, "big"),),
        payment_wei=1, expect_revert=RawRevert(b""),
    )

def test_inherited(harness):
    app = harness.compile_and_deploy("receive/contracts/inherited.sol")
    # getData() -> 0
    assert as_int(harness.call(app, "getData()").abi_return) == 0
    # bare call → receive() ++data → data = 1
    harness.call_bare(app)
    assert as_int(harness.call(app, "getData()").abi_return) == 1
    # bare call with 1 wei → receive() ++data → data = 2 (1 ether overflows; use 1 wei)
    harness.call_bare(app, payment_wei=1)
    assert as_int(harness.call(app, "getData()").abi_return) == 2
