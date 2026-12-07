"""An EVM-profile program checks the owner claim in the note ("xchain:b" and E) before anything else runs: a call from
A(E) that claims another identity fails, on creation, on a call without arguments and on every function call, whether
or not the code reads msg.sender. Reads of msg.sender then take E from the note."""
import pytest
from algosdk import transaction
from algosdk.atomic_transaction_composer import AtomicTransactionComposer, TransactionWithSigner
from eth_abi import encode as evm_abi_encode

from framework.call import _populate_group_resources_progressively
from framework.deploy import compile_programs
from framework.values import evm_selector as sel
from framework.xchain import CLAIM_PREFIX, EthereumUser, evm_caller, funded_user

RETURN = bytes.fromhex("151f7c75")
# The node names the last opcodes before the failed assert; msg.sender's own refusal ends in bzero; ==; assert.
CLAIM_CHECK = "assert failed.*opcodes=txn Sender; ==; assert"
FIXTURE = "puyasolRegression/contracts/xchain_claim_check.sol"


def returned(harness, app, selector):
    result = harness.call_raw(app, sel(selector))
    return next(bytes(log)[4:] for log in reversed(result.logs) if bytes(log).startswith(RETURN))


def create(harness, artifacts, user, claim):
    client = harness.localnet.algod
    approval, clear = compile_programs(harness.localnet, artifacts)
    txn = transaction.ApplicationCreateTxn(
        user.address, client.suggested_params(), transaction.OnComplete.NoOpOC, approval, clear,
        transaction.StateSchema(4, 4), transaction.StateSchema(0, 0), note=CLAIM_PREFIX + claim)
    pending = transaction.wait_for_confirmation(
        client, client.send_transaction(user.signer.sign_transactions([txn], [0])[0]), 4)
    return pending["application-index"]


def bare_call(harness, app, user, claim):
    client = harness.localnet.algod
    params = client.suggested_params()
    params.flat_fee, params.fee = True, 3000
    txn = transaction.ApplicationNoOpTxn(user.address, params, app.app_id, note=CLAIM_PREFIX + claim)
    atc = AtomicTransactionComposer()
    atc.add_transaction(TransactionWithSigner(txn, user.signer))
    return _populate_group_resources_progressively(atc, client, "xchain").execute(client, 4)


def test_an_initializer_reads_the_claimed_deployer(harness):
    app = harness.compile_and_deploy(FIXTURE, "XchainDeployer", extra_args=["--contract-abi", "evm"])
    assert returned(harness, app, "deployer()")[-20:] == evm_caller(harness.localnet).account.identity


def test_a_false_claim_fails_the_create_call(harness):
    artifacts = harness.compile(FIXTURE, extra_args=["--contract-abi", "evm"]).by_contract["XchainDeployer"]
    user = funded_user(harness.localnet, 2_000_000)
    with pytest.raises(Exception, match=CLAIM_CHECK):
        create(harness, artifacts, user, EthereumUser().identity)
    assert create(harness, artifacts, user, user.identity) > 0


def test_a_false_claim_fails_a_bare_call_that_never_reads_msg_sender(harness):
    app = harness.compile_and_deploy(FIXTURE, "XchainBareCall", extra_args=["--contract-abi", "evm"])
    user = funded_user(harness.localnet, 2_000_000)
    with pytest.raises(Exception, match=CLAIM_CHECK):
        bare_call(harness, app, user, EthereumUser().identity)
    bare_call(harness, app, user, user.identity)
    assert int.from_bytes(returned(harness, app, "calls()"), "big") == 1


def test_a_false_claim_on_a_bare_call_is_not_the_caller(harness):
    """receive() credits msg.sender: a claim of another identity must neither credit it nor the sender."""
    artifacts = harness.compile("puyasolRegression/contracts/xchain_default_account.sol",
                                extra_args=["--contract-abi", "evm"])
    app = harness.deploy(artifacts, extra_funding_microalgos=1_000_000)
    user, other = funded_user(harness.localnet, 2_000_000), EthereumUser()
    with pytest.raises(Exception, match=CLAIM_CHECK):
        bare_call(harness, app, user, other.identity)
    result = harness.call_raw(app, sel("credits(address)"),
                              extra_args=(evm_abi_encode(["address"], ["0x" + other.identity.hex()]),))
    assert [int.from_bytes(bytes(log)[4:], "big") for log in result.logs if bytes(log).startswith(RETURN)] == [0]
