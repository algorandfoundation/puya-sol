"""Halts end the whole call, not just the frame.

Yul return() in a public function reached by an internal call ends the transaction with those
bytes as the EXECUTING method's return data; the caller's later code, modifier epilogues and
writes never run. selfdestruct halts like stop(). Expectations: legacy and via-IR solc 0.8.34.
"""
import pytest

from framework import as_int

SOURCE = "puyasolRegression/contracts/halt_internal.sol"
MODES = [
    pytest.param({}, id="via-ir"),
    pytest.param({"via_yul_behavior": False}, id="legacy"),
]


def _fund(harness, app, amount):
    from algosdk.transaction import PaymentTxn, wait_for_confirmation
    algod, acct = harness.localnet.algod, harness.localnet.account
    txn = PaymentTxn(acct.address, algod.suggested_params(), app.app_addr, amount)
    wait_for_confirmation(algod, algod.send_transaction(txn.sign(acct.private_key)), 10)


def ints(result):
    value = result.abi_return
    return tuple(as_int(v) for v in value) if isinstance(value, (list, tuple)) else as_int(value)


@pytest.mark.parametrize("mode", MODES)
def test_yul_return_in_public_function_ends_the_call(harness, mode):
    app = harness.deploy(harness.compile(SOURCE, **mode), "PublicHalt", extra_funding_microalgos=1_000_000)
    assert ints(harness.call(app, "pub(uint256)", 5)) == 35
    assert ints(harness.call(app, "ext(uint256)", 5)) == 35
    assert ints(harness.call(app, "later()")) == 0
    assert ints(harness.call(app, "viaModifier(uint256)", 5)) == 35
    assert ints(harness.call(app, "marker()")) == 1
    assert ints(harness.call(app, "extPair()")) == (1, 2)
    assert ints(harness.call(app, "narrow()")) == 35


@pytest.mark.parametrize("mode", MODES)
def test_selfdestruct_in_internal_function_halts(harness, mode):
    from framework.values import arc4_selector

    app = harness.deploy(harness.compile(SOURCE, **mode), "InternalKill", extra_funding_microalgos=1_000_000)
    harness.call(app, "run()", extra_fee=2_000)
    assert ints(harness.call(app, "counter()")) == 0
    # selfdestruct paid the account out; unlike EVM storage, the next call's new
    # box needs minimum balance again, so refund the app first.
    _fund(harness, app, 1_000_000)
    # Like stop(): no return data (EVM returns empty); the write before the call commits.
    result = harness.call_raw(app, arc4_selector("runValue()uint256"), extra_fee=2_000)
    assert result.logs[-1] == bytes.fromhex("151f7c75")
    assert ints(harness.call(app, "counter()")) == 1
