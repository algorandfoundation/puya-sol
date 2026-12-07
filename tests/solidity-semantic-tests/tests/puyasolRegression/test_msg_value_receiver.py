"""msg.value and callvalue() count only a payment to this application.

A preceding payment to any other account (the caller itself included) is not
value sent with the call: it must not be credited, and a non-payable function
must accept it.
"""

import os

import pytest
import algokit_utils as au
from algosdk.abi import Method
from algosdk.account import generate_account
from algosdk.atomic_transaction_composer import (
    AccountTransactionSigner,
    AtomicTransactionComposer,
    TransactionWithSigner,
)
from algosdk.transaction import ApplicationCallTxn, OnComplete, PaymentTxn
from Crypto.Hash import keccak
from framework.revert import Check

SOURCE = "puyasolRegression/contracts/msg_value_receiver.sol"
AMOUNT = 250_000
PROFILES = ["arc4", "evm"]


def _deploy(harness, profile):
    artifacts = harness.compile(SOURCE, extra_args=["--contract-abi", profile])
    return harness.deploy(artifacts, "MsgValueReceiver")


def _app_args(profile, signature):
    if profile == "arc4":
        return [Method.from_signature(signature + "void").get_selector()]
    return [keccak.new(digest_bits=256, data=signature.encode()).digest()[:4], b""]


def _call(harness, app, profile, signature, **options):
    if profile == "arc4":
        return harness.call(app, signature, **options)
    selector, body = _app_args(profile, signature)
    return harness.call_raw(app, selector, extra_args=(body,), **options)


def _uint(harness, app, profile, signature):
    result = _call(harness, app, profile, signature)
    assert not result.reverted, result.fail_message
    if profile == "arc4":
        return result.abi_return
    payload = next(log[4:] for log in reversed(result.logs)
                   if log.startswith(bytes.fromhex("151f7c75")))
    return int.from_bytes(payload, "big")


def _call_after_payment(harness, app, profile, signature, receiver):
    """Submit [payment sender -> receiver, call] as one group."""
    localnet = harness.localnet
    sender = localnet.account.address
    signer = AccountTransactionSigner(localnet.account.private_key)
    params = localnet.algod.suggested_params()
    atc = AtomicTransactionComposer()
    atc.add_transaction(TransactionWithSigner(
        PaymentTxn(sender, params, receiver, AMOUNT, note=os.urandom(8)), signer))
    atc.add_transaction(TransactionWithSigner(
        ApplicationCallTxn(sender, params, app.app_id, OnComplete.NoOpOC,
                           app_args=_app_args(profile, signature), note=os.urandom(8)),
        signer))
    # slot storage lives in boxes; let simulate name them
    atc = au.populate_app_call_resources(atc, localnet.algod)
    atc.execute(localnet.algod, 4)


def _balance(harness, address):
    return harness.localnet.algod.account_info(address, exclude="all")["amount"]


@pytest.mark.parametrize("profile", PROFILES)
def test_payment_to_the_application_is_msg_value(harness, profile):
    app = _deploy(harness, profile)
    for signature in ("deposit()", "depositAssembly()"):
        result = _call(harness, app, profile, signature, payment_wei=AMOUNT)
        assert not result.reverted, result.fail_message
    assert _uint(harness, app, profile, "credited()") == 2 * AMOUNT


@pytest.mark.parametrize("profile", PROFILES)
def test_payment_to_another_account_is_not_msg_value(harness, profile):
    app = _deploy(harness, profile)
    before = _balance(harness, app.app_addr)
    _, third_party = generate_account()
    _call_after_payment(harness, app, profile, "deposit()", harness.localnet.account.address)
    _call_after_payment(harness, app, profile, "depositAssembly()", third_party)
    assert _uint(harness, app, profile, "credited()") == 0
    assert _balance(harness, app.app_addr) == before


@pytest.mark.parametrize("profile", PROFILES)
def test_non_payable_function_ignores_unrelated_payment(harness, profile):
    app = _deploy(harness, profile)
    _call_after_payment(harness, app, profile, "ping()", harness.localnet.account.address)
    assert _uint(harness, app, profile, "pings()") == 1
    result = _call(harness, app, profile, "ping()", payment_wei=AMOUNT, expect_revert=Check('not payable'))
    assert result.reverted, "a payment to the application must still reject a non-payable call"
