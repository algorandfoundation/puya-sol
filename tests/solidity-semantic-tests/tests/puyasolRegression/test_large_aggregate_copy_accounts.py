"""The streamed storage copies (test_large_aggregate_copy) keep each address's whole 32-byte account in the ARC4
profile, where an address is an Algorand account rather than 160 bits."""
import pytest
from algosdk import encoding


@pytest.mark.parametrize("via_ir", [False, True], ids=["legacy", "via-ir"])
def test_large_aggregate_copy_accounts(harness, via_ir):
    artifacts = harness.compile("puyasolRegression/contracts/large_aggregate_copy_accounts.sol",
                                via_yul_behavior=via_ir)
    app = harness.deploy(artifacts, "AccountCopy", extra_funding_microalgos=5_000_000)
    account = bytes(range(1, 33))
    result = harness.call(app, "copy(address,uint256)", account, 3, extra_fee=1_000_000)
    assert result.abi_return == [encoding.encode_address(account)] * 3
