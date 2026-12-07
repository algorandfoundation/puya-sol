"""A state-variable initializer that calls a public function is an internal call of it: under the ARC-4 profile the
function's non-payable check belongs to its ABI entry, so the constructor call succeeds in a group that also pays
the application. Expectations: solc 0.8.38 (1835d247) on py-evm, legacy and via-IR (x = 42, y = 84)."""

import pytest
from algosdk import abi, logic, transaction

from framework import as_int


@pytest.mark.parametrize("via_ir", [False, True], ids=["legacy", "via-ir"])
@pytest.mark.parametrize("funded_in_group", [False, True], ids=["alone", "after-a-payment"])
def test_constructor_call_with_an_initializer_that_calls_a_public_function(harness, via_ir, funded_in_group):
    artifacts = harness.compile("puyasolRegression/contracts/initializer_calls_public.sol", via_yul_behavior=via_ir)
    app = harness.deploy(artifacts, "InitializerCallsPublic", defer_postinit=True, fund_wei=2_000_000)
    algod, account = harness.localnet.algod, harness.localnet.account
    params = algod.suggested_params()
    group = [transaction.ApplicationNoOpTxn(
        account.address, params, app.app_id,
        app_args=[abi.Method.from_signature("__postInit()void").get_selector()], boxes=[(0, bytes(32))] * 2)]
    if funded_in_group:
        group.insert(0, transaction.PaymentTxn(account.address, params,
                                               logic.get_application_address(app.app_id), 100_000))
        transaction.assign_group_id(group)
    algod.send_transactions([txn.sign(account.private_key) for txn in group])
    transaction.wait_for_confirmation(algod, group[-1].get_txid(), 4)
    assert as_int(harness.call(app, "x()").abi_return) == 42
    assert as_int(harness.call(app, "y()").abi_return) == 84
