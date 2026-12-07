"""`transfer`, `send` and `selfdestruct` to an address without code move the value and succeed,
as on solc. Measured on solc 0.8.35 + py-evm, legacy and via-IR, value 0 and > 0:

| target                     | transfer          | send              | selfdestruct      |
|----------------------------|-------------------|-------------------|-------------------|
| no code / EOA              | ok, value moves   | true, value moves | ok, balance moves |
| contract with receive()    | ok, value moves   | true, value moves | ok, balance moves |
| reverting / no receive()   | revert            | false, no value   | ok, balance moves |

Here an application ID with no application is paid at its derived account
sha512_256("appID" ++ id), where the AVM keeps that application's funds. (A rejecting
receiver aborts the group for `send` too: documented in docs/src/content/docs/evm/.) In the EVM profile an
ordinary 160-bit address E is paid at its xchain account A(E)."""

import os

import pytest
from algosdk import encoding, logic

from framework.xchain import xchain_address
from test_native_payments import AMOUNT, _call, _deploy, _target, _uint_return


def _missing_app() -> int:
    return (1 << 48) + int.from_bytes(os.urandom(4), "big")


@pytest.mark.parametrize("profile", ["arc4", "evm"])
def test_transfer_and_send_to_addresses_without_code(harness, profile):
    _, sender, receiver = _deploy(harness, profile)
    algod = harness.localnet.algod
    eoa = os.urandom(32) if profile == "arc4" else bytes(12) + os.urandom(20)
    missing = _missing_app()
    targets = {
        "missing app": (_target(missing, profile), logic.get_application_address(missing)),
        "eoa": (encoding.encode_address(eoa) if profile == "arc4" else "0x" + eoa[12:].hex(),
                encoding.encode_address(eoa) if profile == "arc4" else xchain_address(eoa[12:])),
        "receiver app": (_target(receiver.app_id, profile), receiver.app_addr),
    }
    for name, (argument, account) in targets.items():
        for method in ("transferTo", "sendTo"):
            for amount in (0, AMOUNT):
                before = algod.account_info(account)["amount"]
                result = _call(harness, sender, profile, f"{method}(address,uint256)", argument, amount)
                assert not result.reverted, (name, method, amount, result.fail_message)
                if method == "sendTo":
                    assert _uint_return(result, profile) == 1, (name, amount)
                assert algod.account_info(account)["amount"] - before == amount, (name, method, amount)
                if name == "receiver app":
                    assert _uint_return(_call(harness, receiver, profile, "received()"), profile) == amount


@pytest.mark.parametrize("profile", ["arc4", "evm"])
def test_selfdestruct_pays_a_missing_application_account(harness, profile):
    artifacts, _, _ = _deploy(harness, profile)
    closing = harness.deploy(artifacts, "NativePaymentClose", extra_funding_microalgos=AMOUNT)
    algod = harness.localnet.algod
    missing = _missing_app()
    account = logic.get_application_address(missing)
    balance = algod.account_info(closing.app_addr)["amount"]
    result = _call(harness, closing, profile, "close(address)", _target(missing, profile))
    assert not result.reverted, result.fail_message
    assert algod.account_info(account)["amount"] == balance
    assert algod.account_info(closing.app_addr)["amount"] == 0
