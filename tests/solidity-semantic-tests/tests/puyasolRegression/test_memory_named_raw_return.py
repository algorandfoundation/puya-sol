"""A raw return changes the return protocol, not named locals' memory identity."""
import pytest

from framework.dual import invoke


@pytest.mark.parametrize("via_ir", [False, True], ids=["legacy", "via-ir"])
@pytest.mark.parametrize("profile", ["arc4", "evm"])
def test_named_memory_returns_with_raw_exit(harness, via_ir, profile):
    app = harness.compile_and_deploy(
        "puyasolRegression/contracts/memory_named_raw_return.sol", "MemoryNamedRawReturn",
        via_yul_behavior=via_ir, extra_args=["--contract-abi", profile])
    for raw in (False, True):
        for method in ("bytesResult", "selfCall"):
            assert invoke(harness, app, profile, method + "(bool)", [raw], ["bytes"]) == (bytes.fromhex("992233"),)
        assert invoke(harness, app, profile, "tupleResult(bool)", [raw], ["bytes", "uint256"]) == (
            bytes.fromhex("118833"), 7)
