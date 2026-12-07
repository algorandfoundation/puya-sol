"""Paying this contract, and contracts with nothing to call.

Expectations are legacy and via-IR solc 0.8.34 on py-evm (they agree):
SelfPay: transfer(balance) ok (hits 10), transfer(balance + 1) reverts, send(balance) true,
send(balance + 1) false; SelfPayFallback: transfer ok; SelfPayReverting: transfer reverts;
SelfPayInit: hits 1. CtorOnly/NoCode: transfer (0 or 5) reverts, send/call/call(data) false.
"""
from functools import partial

import pytest
from framework.dual import compile_app, dual_call, invoke
from framework.revert import Check, ErrorString, RawRevert, Trap

SOURCE = "self_payment"  # puyasolRegression/contracts/<SOURCE>.sol
PROFILES = pytest.mark.parametrize("profile", ["arc4", "evm"])


run = partial(dual_call, returns=())  # a call returning nothing


@PROFILES
def test_self_transfer_and_send_run_receive(harness, profile):
    """A bare self-call with empty data; a value above the balance fails the CALL."""
    arts = compile_app(harness, SOURCE, None, profile)
    app = harness.deploy(arts, "SelfPay", fund_wei=1_000_000, postinit_inner_txns=8)
    hits = lambda: invoke(harness, app, profile, "hits()")
    run(harness, app, profile, "viaTransfer(uint256)", [0])
    assert hits() == (10,)
    run(harness, app, profile, "viaTransfer(uint256)", [1], reverts=Check('transfer failed'))
    assert invoke(harness, app, profile, "viaSend(uint256)", [0], ["bool"]) == (1,)
    assert hits() == (110,)
    assert invoke(harness, app, profile, "viaSend(uint256)", [1], ["bool"]) == (0,)
    assert hits() == (210,)


@PROFILES
def test_self_transfer_fallback_revert_and_construction(harness, profile):
    """fallback() when there is no receive(); a reverting receiver reverts transfer;
    during construction this contract has no code and the payment just succeeds."""
    arts = compile_app(harness, SOURCE, None, profile)
    fallback = harness.deploy(arts, "SelfPayFallback", postinit_inner_txns=8)
    run(harness, fallback, profile, "viaTransfer()")
    assert invoke(harness, fallback, profile, "hits()") == (10,)
    reverting = harness.deploy(arts, "SelfPayReverting", postinit_inner_txns=8)
    run(harness, reverting, profile, "viaTransfer()", reverts=ErrorString('no'))
    init = harness.deploy(arts, "SelfPayInit", postinit_inner_txns=8)
    assert invoke(harness, init, profile, "hits()") == (1,)


@PROFILES
@pytest.mark.parametrize("target", ["CtorOnly", "NoCode"])
def test_contract_without_entry_points_rejects_payments(harness, profile, target):
    """No public function, receive or fallback: every call reverts. EVM's send and
    low-level calls return false; on AVM they abort (low-level-call-outcome)."""
    arts = compile_app(harness, SOURCE, None, profile)
    payee = harness.deploy(arts, target)
    payer = harness.deploy(arts, "Payer", fund_wei=1_000_000)
    word = payee.app_id.to_bytes(32, "big")
    # A program with no route reads the selector that a bare call does not carry; one with no code rejects.
    reason = Trap("invalid applicationargs index 0") if target == "CtorOnly" else RawRevert(b"")
    assert harness.call_bare(payee, expect_revert=reason).reverted
    for amount in (0, 5):
        invoke(harness, payer, profile, "viaTransfer(address,uint256)", [word, amount], reverts=reason)
        invoke(harness, payer, profile, "viaSend(address,uint256)", [word, amount], reverts=reason)
        invoke(harness, payer, profile, "viaCall(address,uint256)", [word, amount], reverts=reason)
    invoke(harness, payer, profile, "viaCallData(address)", [word], reverts=RawRevert(b""))
