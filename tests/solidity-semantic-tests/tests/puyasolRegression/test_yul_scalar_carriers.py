"""Yul conditions and byte() over values carried as an address/contract or a bool.

`if a {}` / `for {} a {}` on an address or contract value handed puya a non-bool condition, and
`byte(i, lt(a, b))` cast a bool to bytes: both crashed the compile. Expectations: legacy and via-IR
solc 0.8.34.
"""
import algosdk
import pytest

from framework import as_int

SOURCE = "puyasolRegression/contracts/yul_scalar_carriers.sol"
MODES = [pytest.param({}, id="via-ir"), pytest.param({"via_yul_behavior": False}, id="legacy")]


def address(low: int) -> str:
    return algosdk.encoding.encode_address(low.to_bytes(32, "big"))


@pytest.mark.parametrize("mode", MODES)
def test_yul_scalar_carriers(harness, mode):
    app = harness.deploy(harness.compile(SOURCE, **mode), "YulScalarCarriers")
    call = lambda sig, *args: harness.call(app, sig, *args).abi_return
    assert as_int(call("ifAddress(address)", address(0))) == 0
    assert as_int(call("ifAddress(address)", address(1))) == 1
    assert as_int(call("ifContract()")) == 2
    assert as_int(call("loopWhileAddress(address)", address(0))) == 0
    assert as_int(call("loopWhileAddress(address)", address(0xf1))) == 1
    assert [as_int(v) for v in call("byteOfComparison(uint256,uint256)", 1, 2)] == [0, 1]
    assert [as_int(v) for v in call("byteOfComparison(uint256,uint256)", 2, 1)] == [0, 0]
