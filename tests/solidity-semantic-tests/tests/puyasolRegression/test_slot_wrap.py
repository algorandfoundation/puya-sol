"""Yul `x.slot` of a struct pointer past 2^256 - 1 wraps like EVM (solc 0.8.34, legacy and via-IR: 0, true, 7)."""
import pytest
from framework.dual import invoke


@pytest.mark.parametrize("via_ir", [False, True], ids=["legacy", "via-ir"])
@pytest.mark.parametrize("profile", ["arc4", "evm"])
def test_slot_wrap(harness, via_ir, profile):
    app = harness.compile_and_deploy("puyasolRegression/contracts/slot_wrap.sol", "SlotWrap",
                                     via_yul_behavior=via_ir, extra_args=["--contract-abi", profile])
    check = lambda sig, args=(), returns=("uint256",): invoke(harness, app, profile, sig, list(args), returns)
    assert check("innerSlot()") == (0,)
    assert check("innerSlotIsZero()", returns=("bool",)) == (1,)
    assert check("writeWrapped(uint256)", [7], ("uint256", "uint256")) == (7, 7)
    assert check("zero()") == (7,)
