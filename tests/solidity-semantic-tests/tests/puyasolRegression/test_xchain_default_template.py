"""The EVM profile's default account template is xchain-accounts' AlgoXEvmLsig: an Ethereum key E controls the
LogicSig account A(E) = sha512_256("Program" || template with E at the owner placeholder) by signing the EIP-712
digest of each transaction ID (the group ID in a group). Compiled with no template option, a contract adopts a
verified owner claim from A(E) (a note that starts with "xchain:b" and E) as msg.sender, pays E at A(E), and refuses
to read msg.sender for an Algorand account, which has no 160-bit identity. A bare call, which has no arguments,
carries the claim too."""
import base64

import pytest
from algosdk import transaction
from algosdk.atomic_transaction_composer import AtomicTransactionComposer, TransactionWithSigner
from eth_abi import encode as evm_abi_encode

from framework.call import _populate_group_resources_progressively, call_raw
from framework.values import evm_selector as sel
from framework.xchain import CLAIM_PREFIX, EthereumKeySigner, EthereumUser

RETURN = bytes.fromhex("151f7c75")


def returned(client, result):
    logs = [base64.b64decode(log) for log in client.pending_transaction_info(result.tx_ids[0]).get("logs", [])]
    return next(log[4:] for log in reversed(logs) if log.startswith(RETURN))


def call_as(harness, app, user, selector, body=b"", claim=None, signer=None):
    client = harness.localnet.algod
    params = client.suggested_params()
    params.flat_fee, params.fee = True, 3000
    claim = user.identity if claim is None else claim
    txn = transaction.ApplicationNoOpTxn(user.address, params, app.app_id, app_args=[selector, body],
                                         note=CLAIM_PREFIX + claim)
    atc = AtomicTransactionComposer()
    atc.add_transaction(TransactionWithSigner(txn, signer or EthereumKeySigner(user.key, user.program)))
    atc = _populate_group_resources_progressively(atc, client, "xchain")
    return atc.execute(client, 4)


@pytest.fixture
def setup(harness):
    arts = harness.compile("puyasolRegression/contracts/xchain_default_account.sol", extra_args=["--contract-abi", "evm"])
    app = harness.deploy(arts, extra_funding_microalgos=2_000_000)
    user = EthereumUser()
    client = harness.localnet.algod
    fund = transaction.PaymentTxn(harness.localnet.account.address, client.suggested_params(), user.address, 1_000_000)
    transaction.wait_for_confirmation(client, client.send_transaction(fund.sign(harness.localnet.account.private_key)), 4)
    return app, user


def test_an_ethereum_key_is_the_caller_through_the_default_template(harness, setup):
    app, user = setup
    client = harness.localnet.algod
    assert returned(client, call_as(harness, app, user, sel("whoami()")))[-20:] == user.identity
    assert returned(client, call_as(harness, app, user, sel("avmSender()")))[-20:] == user.identity
    call_as(harness, app, user, sel("credit(uint256)"), evm_abi_encode(["uint256"], [500_000]))
    credits = harness.call_raw(app, sel("credits(address)"),
                               extra_args=(evm_abi_encode(["address"], ["0x" + user.identity.hex()]),))
    assert any(int.from_bytes(bytes(log)[4:], "big") == 500_000 for log in credits.logs if bytes(log).startswith(RETURN))


def test_a_payment_to_the_caller_reaches_its_xchain_account(harness, setup):
    app, user = setup
    client = harness.localnet.algod
    call_as(harness, app, user, sel("credit(uint256)"), evm_abi_encode(["uint256"], [200_000]))
    before = client.account_info(user.address)["amount"]
    call_as(harness, app, user, sel("withdraw(uint256)"), evm_abi_encode(["uint256"], [200_000]))
    assert client.account_info(user.address)["amount"] == before + 200_000 - 3000


def test_an_algorand_account_has_no_msg_sender(harness, setup):
    app, _ = setup
    # From the LocalNet's Algorand account, not the harness's Ethereum caller: the read asserts that the caller's
    # high 12 bytes are zero (bzero 12; ==; assert).
    with pytest.raises(Exception, match="assert failed.*bzero; ==; assert"):
        call_raw(harness.localnet, app, sel("whoami()"), extra_args=(b"",))


def test_a_claim_or_signature_of_another_key_is_refused(harness, setup):
    app, user = setup
    with pytest.raises(Exception, match="logic eval error: assert failed"):
        call_as(harness, app, user, sel("whoami()"), claim=EthereumUser().identity)
    stranger = EthereumUser()
    with pytest.raises(Exception, match="rejected by logic"):
        call_as(harness, app, user, sel("whoami()"), signer=EthereumKeySigner(stranger.key, user.program))


def test_a_bare_call_carries_the_claim(harness, setup):
    """receive() runs on a call without arguments; its msg.sender is E because the claim is in the note."""
    app, user = setup
    client = harness.localnet.algod
    params = client.suggested_params()
    params.flat_fee, params.fee = True, 3000
    pay = transaction.PaymentTxn(user.address, client.suggested_params(), app.app_addr, 150_000)
    bare = transaction.ApplicationNoOpTxn(user.address, params, app.app_id, note=CLAIM_PREFIX + user.identity)
    signer = EthereumKeySigner(user.key, user.program)
    atc = AtomicTransactionComposer()
    atc.add_transaction(TransactionWithSigner(pay, signer))
    atc.add_transaction(TransactionWithSigner(bare, signer))
    _populate_group_resources_progressively(atc, client, "xchain").execute(client, 4)
    credits = harness.call_raw(app, sel("credits(address)"),
                               extra_args=(evm_abi_encode(["address"], ["0x" + user.identity.hex()]),))
    assert any(int.from_bytes(bytes(log)[4:], "big") == 150_000 for log in credits.logs if bytes(log).startswith(RETURN))
