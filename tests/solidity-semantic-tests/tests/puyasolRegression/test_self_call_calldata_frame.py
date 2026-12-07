"""A self-call into a calldata-reading body sees its own arguments."""
import hashlib
import pytest

from framework.dual import invoke

SOURCE = "puyasolRegression/contracts/self_call_calldata_frame.sol"
K = bytes.fromhex("002c10fb355fe689756abf0e417546cf7232bec459b27012bcbd5d2284671d2a")
PV = bytes(range(1, 137))
PB = bytes.fromhex("4388a21c") + bytes(i % 251 for i in range(11 * 32))


@pytest.mark.parametrize("profile", ["arc4", "evm"])
def test_self_call_calldata_frame(harness, profile):
    artifacts = harness.compile(SOURCE, extra_args=["--contract-abi", profile])
    verifier = harness.deploy(artifacts, "VerifierShape", fund_wei=20_000_000)
    forwarder = harness.deploy(artifacts, "Forwarder", fund_wei=20_000_000)
    digest = int.from_bytes(hashlib.sha256(PV).digest(), "big") & ((1 << 253) - 1)
    expected = (int.from_bytes(K, "big"), digest, int.from_bytes(PB[4:36], "big"))
    returns = ("uint256", "uint256", "uint256")
    assert tuple(invoke(harness, verifier, profile, "verifyProof(bytes32,bytes,bytes)", [K, PV, PB], returns=returns)) == expected
    target = verifier.app_id.to_bytes(32, "big")
    assert tuple(invoke(harness, forwarder, profile, "forward(address,bytes32,bytes,bytes)", [target, K, PV, PB], returns=returns)) == expected
