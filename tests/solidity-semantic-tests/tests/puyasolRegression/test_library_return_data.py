"""An unlinked public library function runs in its caller, where solc calls it by DELEGATECALL: the caller's
assembly sees the call's return data (the ABI encoding of its results, none for a function without any), and the
library starts with none. Values from solc 0.8.38 on py-evm, the same with both generators."""
import pytest

from framework.dual import dual_call

SOURCE = "puyasolRegression/contracts/library_return_data.sol"


def word(n):
    return n.to_bytes(32, "big")


@pytest.mark.parametrize("profile", ["arc4", "evm"])
def test_library_call_return_data(harness, via_ir, profile):
    app = harness.deploy(harness.compile(SOURCE, via_yul_behavior=via_ir, extra_args=["--contract-abi", profile]),
                         "LibraryReturnData")
    assert dual_call(harness, app, profile, "afterCall(uint256)", (21,),
                     returns=("uint256", "uint256", "bytes32")) == (42, 32, word(42))
    assert dual_call(harness, app, profile, "afterPair(uint256)", (5,),
                     returns=("uint256", "bytes32", "bytes32", "bytes32")) == (128, word(5), word(0x40), word(8))
    assert dual_call(harness, app, profile, "afterNothing(uint256)", (3,)) == (0,)
    assert dual_call(harness, app, profile, "seenInside()", returns=("uint256", "uint256")) == (0, 32)
