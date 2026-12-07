"""An inlined external library call whose storage-reference parameter precedes calldata arrays (Folks
RewardLogic.updateLoanPoolsRewardIndexes): the rebuilt calldata gives the reference one word, its EVM slot, so the
arrays after it keep their offsets. Expectations: solc 0.8.34 on the EVM (the library's msg.data[4:36] is the
mapping's slot, 2)."""
import pytest
from framework.dual import invoke
from framework.values import keccak256

FIXTURE = "puyasolRegression/contracts/library_storage_ref_calldata.sol"


@pytest.mark.parametrize("via_ir", [False, True], ids=["legacy", "via-ir"])
@pytest.mark.parametrize("profile", ["arc4", "evm"])
def test_library_storage_ref_calldata(harness, via_ir, profile):
    app = harness.compile_and_deploy(FIXTURE, "LibraryStorageRefCalldata", via_yul_behavior=via_ir,
                                     extra_args=["--contract-abi", profile])
    invoke(harness, app, profile, "setWeight(uint16,uint256)", [3, 10], returns=())
    invoke(harness, app, profile, "setWeight(uint16,uint256)", [7, 100], returns=())
    assert invoke(harness, app, profile, "total(uint16[],uint8[][])", [[3, 7], [[1, 2], [5]]]) == (10 * 3 + 100 * 5,)
    if profile == "evm":                     # under arc4, msg.data is the ARC-4 transaction, not EVM calldata
        assert invoke(harness, app, profile, "refWord(uint16[])", [[3, 7, 9]], returns=("uint256", "uint256")) == (2, 3)
        # outers[5].inner: keccak(5 . 3) + 1, an offset added to a hashed base at runtime.
        slot = int.from_bytes(keccak256((5).to_bytes(32, "big") + (3).to_bytes(32, "big")), "big") + 1
        assert invoke(harness, app, profile, "innerWord(uint16,uint256,uint16[])", [5, 44, [1, 2]],
                      returns=("uint256", "uint256", "uint256")) == (slot, 2, 44)
