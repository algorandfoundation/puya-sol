"""Child creation uses backend state totals, including more than 16 cells."""

import pytest

from framework.dual import invoke


@pytest.mark.parametrize("via_ir", [True], ids=["via-ir"])
@pytest.mark.parametrize("profile", ["arc4", "evm"])
def test_child_schema(harness, via_ir, profile):
    artifacts = harness.compile("puyasolRegression/contracts/child_schema.sol",
                                via_yul_behavior=via_ir, extra_args=["--contract-abi", profile])
    app = harness.deploy(artifacts, "ChildFactory", fund_wei=40_000_000, postinit_budget_pool=8)
    assert invoke(harness, app, profile, "make()", returns=["uint64"]) == (17,)
