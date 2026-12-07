"""A `new`-created child that itself uses `new` deploys its child's real
program, at any depth. Expected values are solc 0.8.34 (legacy and via-IR
agree) on py-evm: s1 true, s2 42, s3 true; Chain.run() 1117
(after step1 and step2).
"""
from functools import partial

import pytest
from algosdk import logic, transaction
from framework.dual import dual_call, invoke

SOURCE = "puyasolRegression/contracts/nested_new.sol"


def fund(harness, app_id: int, amount: int = 10_000_000):
    """`new` funds each child with a flat 4 ALGO from its creator."""
    algod, account = harness.localnet.algod, harness.localnet.account
    pay = transaction.PaymentTxn(account.address, algod.suggested_params(),
                                 logic.get_application_address(app_id), amount)
    transaction.wait_for_confirmation(algod, algod.send_transaction(pay.sign(account.private_key)), 4)


step = partial(dual_call, args=(), returns=())


@pytest.mark.parametrize("profile", ["arc4", "evm"])
def test_nested_new(harness, profile):
    artifacts = harness.compile(SOURCE, extra_args=["--contract-abi", profile])
    parent = harness.deploy(artifacts, "NestedParent", fund_wei=30_000_000, postinit_inner_txns=8)
    fund(harness, invoke(harness, parent, profile, "dId()")[0] % (1 << 64))
    assert invoke(harness, parent, profile, "s1()", (), ("bool",))[0] == 1
    assert invoke(harness, parent, profile, "s2()")[0] == 42
    assert invoke(harness, parent, profile, "s3()", (), ("bool",))[0] == 1
    chain = harness.deploy(artifacts, "Chain", fund_wei=30_000_000, postinit_inner_txns=8)
    fund(harness, invoke(harness, chain, profile, "aId()")[0] % (1 << 64))
    step(harness, chain, profile, "step1()")
    fund(harness, invoke(harness, chain, profile, "bId()")[0] % (1 << 64))
    step(harness, chain, profile, "step2()")
    assert invoke(harness, chain, profile, "run()")[0] == 1117
