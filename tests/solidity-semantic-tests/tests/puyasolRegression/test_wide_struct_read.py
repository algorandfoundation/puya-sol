"""A storage struct of more than 8 words reads back whole: the words at byte offsets 256 and up are
extracted with stack operands, since `extract`'s immediates stop at 255."""
import pytest
from framework.dual import invoke


@pytest.mark.parametrize("via_ir", [False, True], ids=["legacy", "via-ir"])
@pytest.mark.parametrize("profile", ["arc4", "evm"])
def test_wide_struct_read(harness, via_ir, profile):
    app = harness.compile_and_deploy("puyasolRegression/contracts/wide_struct_read.sol", "WideStructRead",
                                     via_yul_behavior=via_ir, extra_args=["--contract-abi", profile])
    check = lambda sig, args=(), returns=("uint256",): invoke(harness, app, profile, sig, list(args), returns)
    assert check("set(uint256)", [100]) == (100,)
    assert check("tail()", returns=("uint256", "uint256")) == (108, 109)
    if profile == "evm":                     # the whole struct, as the EVM ABI tuple
        assert check("get()", returns=("(" + ",".join(["uint256"] * 10) + ")",)) == (tuple(range(100, 110)),)
