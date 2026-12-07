"""AVM.sol's Txn.applicationId() reads the transaction's ApplicationID field."""

import os

import pytest
from algosdk import transaction

from framework import as_int
from framework.dual import compile_source


def test_logicsig_reads_the_transaction_it_approves(harness, tmp_path):
    """A LogicSig can read the field: it approves a payment (ApplicationID 0) and refuses an application call."""
    result, _, output = compile_source(tmp_path, """
        import {LogicSig, Txn} from "libs/AVM.sol";
        contract NoApplicationCall is LogicSig {
            function approve() public view logicsig returns (bool) { return Txn.applicationId() == 0; }
        }
    """, backend=True)
    assert result.returncode == 0, result.stdout + result.stderr
    algod, funder = harness.localnet.algod, harness.localnet.account
    lsig = transaction.LogicSigAccount((output / "NoApplicationCall.bin").read_bytes())
    funding = transaction.PaymentTxn(funder.address, algod.suggested_params(), lsig.address(), 1_000_000,
                                     note=os.urandom(8))
    transaction.wait_for_confirmation(algod, algod.send_transaction(funding.sign(funder.private_key)), 4)
    payment = transaction.PaymentTxn(lsig.address(), algod.suggested_params(), funder.address, 1_000,
                                     note=os.urandom(8))
    transaction.wait_for_confirmation(
        algod, algod.send_transaction(transaction.LogicSigTransaction(payment, lsig)), 4)
    app = harness.compile_and_deploy("puyasolRegression/contracts/txn_application_id.sol", "TxnApplicationId")
    call = transaction.ApplicationNoOpTxn(lsig.address(), algod.suggested_params(), app.app_id, note=os.urandom(8))
    with pytest.raises(Exception, match="rejected by logic"):
        algod.send_transaction(transaction.LogicSigTransaction(call, lsig))


def test_contract_reads_its_application_id(harness):
    """Immutable initializers that read the transaction run in `__postInit`, after the create transaction (whose
    ApplicationID is 0): in a contract the field is always the application's id, Global.currentApplicationId()."""
    app = harness.compile_and_deploy("puyasolRegression/contracts/txn_application_id.sol", "TxnApplicationId")
    assert as_int(harness.call(app, "createdAs()").abi_return) == app.app_id
    assert as_int(harness.call(app, "createdId()").abi_return) == app.app_id
    ids = harness.call(app, "ids()").abi_return
    assert (as_int(ids[0]), as_int(ids[1])) == (app.app_id, app.app_id)
