"""`delete` of a static value array over 128 words clears every word and nothing after it. solc 0.8.38 on py-evm, both
pipelines: 2871 after fill() (1 + 8 + ... + 197), 0 after wipe(), the next variable still 5."""
import pytest

from framework.dual import invoke


@pytest.mark.parametrize("profile", ["arc4", "evm"])
def test_large_static_delete(harness, via_ir, profile):
    app = harness.compile_and_deploy("puyasolRegression/contracts/large_static_delete.sol", "LargeStaticDelete",
                                     via_yul_behavior=via_ir, extra_args=["--contract-abi", profile],
                                     fund_wei=20_000_000)
    call = lambda sig, ret=("uint256",): invoke(harness, app, profile, sig, (), ret)
    call("fill()", ())
    assert call("sum()") == (2871,)
    call("wipe()", ())
    assert call("sum()") == (0,)
    assert call("after_()") == (5,)
