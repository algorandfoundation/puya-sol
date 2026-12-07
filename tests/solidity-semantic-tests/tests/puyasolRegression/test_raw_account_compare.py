"""`Txn.sender()` and `Global.currentApplicationAddress()` (libs/AVM.sol) are raw AVM accounts, so an application
appears there as its escrow. `==` and `!=` compare the bytes, the same way whether the read is written in the
comparison or held in a local; the Solidity address of an application is what `msg.sender` and `address(this)` give."""
import pytest
from algosdk.encoding import decode_address
from algosdk.logic import get_application_address

from framework import as_int


def app_word(app):
    return bytes(24) + app.app_id.to_bytes(8, "big")


def escrow(app):
    return decode_address(get_application_address(app.app_id))


@pytest.fixture(params=[False, True], ids=["legacy", "via-ir"])
def apps(harness, request):
    artifacts = harness.compile("puyasolRegression/contracts/raw_account_compare.sol", via_yul_behavior=request.param)
    return (harness.deploy(artifacts, "RawAccountTarget", fund_wei=1_000_000),
            harness.deploy(artifacts, "RawAccountRelay", fund_wei=1_000_000))


def ask(harness, app, signature, *arguments):
    return bool(as_int(harness.call(app, signature, *arguments, extra_fee=20_000).abi_return))


def test_raw_sender_of_an_account_compares_as_its_bytes(harness, apps):
    target, _ = apps
    user = decode_address(harness.localnet.account.address)
    for signature in ("direct(address)", "swapped(address)", "throughLocal(address)", "caller(address)"):
        assert ask(harness, target, signature, user), signature
        assert not ask(harness, target, signature, app_word(target)), signature
    assert not ask(harness, target, "unequal(address)", user)
    assert ask(harness, target, "unequal(address)", app_word(target))


def test_raw_sender_of_an_application_is_its_escrow_in_every_spelling(harness, apps):
    target, relay = apps
    word = app_word(target)
    for signature in ("direct(address,address)", "swapped(address,address)", "throughLocal(address,address)"):
        assert ask(harness, relay, signature, word, escrow(relay)), signature
        assert not ask(harness, relay, signature, word, app_word(relay)), signature
    assert not ask(harness, relay, "unequal(address,address)", word, escrow(relay))
    assert ask(harness, relay, "unequal(address,address)", word, app_word(relay))
    # msg.sender is the Solidity view of the same caller.
    assert ask(harness, relay, "caller(address,address)", word, app_word(relay))
    assert not ask(harness, relay, "caller(address,address)", word, escrow(relay))


def test_raw_application_address_is_the_escrow_in_every_spelling(harness, apps):
    target, _ = apps
    for signature in ("self(address)", "selfThroughLocal(address)"):
        assert ask(harness, target, signature, escrow(target)), signature
        assert not ask(harness, target, signature, app_word(target)), signature
    assert ask(harness, target, "own(address)", app_word(target))
    assert not ask(harness, target, "own(address)", escrow(target))
