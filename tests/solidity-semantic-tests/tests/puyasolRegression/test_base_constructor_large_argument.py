"""A base constructor's memory argument too large for one AVM value (`uint256[200] memory`, 6,400 bytes) is passed by
its offset, from the derived constructor's header and from the inheritance list. Values from solc 0.8.38 on py-evm,
the same with both generators."""
import pytest

from framework.dual import dual_call

SOURCE = "puyasolRegression/contracts/base_constructor_large_argument.sol"


@pytest.mark.parametrize("profile", ["arc4", "evm"])
@pytest.mark.parametrize(("contract", "expected"), [
    ("LargeBaseArgumentByConstructor", (7, 9)),
    ("LargeBaseArgumentByList", (11, 13)),
], ids=["constructor-header", "inheritance-list"])
def test_large_base_constructor_argument(harness, via_ir, profile, contract, expected):
    artifacts = harness.compile(SOURCE, via_yul_behavior=via_ir, extra_args=["--contract-abi", profile])
    app = harness.deploy(artifacts, contract, fund_wei=2_000_000)
    assert (dual_call(harness, app, profile, "first()")[0], dual_call(harness, app, profile, "last()")[0]) == expected
