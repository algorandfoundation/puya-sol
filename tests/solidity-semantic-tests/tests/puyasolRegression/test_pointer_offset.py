"""`add(p, k)` memory offsets: the narrow-pointer fast path and the exact wrapping path agree with EVM."""
import pytest
from framework.dual import invoke
from framework.revert import Check, Panic

P = 0x1000        # a pointer inside the modelled memory


@pytest.mark.parametrize("via_ir", [False, True], ids=["legacy", "via-ir"])
@pytest.mark.parametrize("profile", ["arc4", "evm"])
def test_pointer_offset(harness, via_ir, profile):
    app = harness.compile_and_deploy("puyasolRegression/contracts/pointer_offset.sol", "PointerOffset",
                                     via_yul_behavior=via_ir, extra_args=["--contract-abi", profile])
    check = lambda sig, args: invoke(harness, app, profile, sig, args)
    value = 0xC0FFEE << 200 | 0x1234
    assert check("narrow(uint256,uint256)", [P, value]) == (value,)
    assert check("narrow(uint256,uint256)", [0, value]) == (value,)
    assert check("commuted(uint256,uint256)", [P, value]) == (value,)
    assert check("wraps(uint256)", [value]) == (value,)
    for p, reason in ((2 ** 64 - 0x10, Panic(0x11)), (2 ** 64 - 1, Panic(0x11)),
                      (2 ** 255, Check("EVM offset exceeds AVM uint64 range"))):
        invoke(harness, app, profile, "overflows(uint256)", [p], reverts=reason)
