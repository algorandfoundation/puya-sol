"""A public getter used as an external function value calls the getter.

`function() external view returns (uint256) g = this.x; g()` reads the getter on the EVM. The member
was lowered as the state variable, and the pointer built from its bytes named an application that
does not exist. A getter pointer now has the function-pointer layout: a pointer to this contract
dispatches to the getter method, a pointer to another contract calls it. Expectations: legacy and
via-IR solc 0.8.34.
"""
import algosdk
import pytest

from framework import as_int, as_signed_int

SOURCE = "puyasolRegression/contracts/getter_function_value.sol"
MODES = [
    pytest.param({"via_yul_behavior": True}, id="via-ir"),
]


@pytest.mark.parametrize("mode", MODES)
def test_getter_function_values(harness, mode):
    artifacts = harness.compile(SOURCE, **mode)
    store = harness.deploy(artifacts, "Store")
    app = harness.deploy(artifacts, "GetterValue")
    assert as_int(harness.call(app, "viaThis()").abi_return) == 5
    assert [as_int(harness.call(app, "viaMapping(uint256)", key).abi_return) for key in (3, 4)] == [33, 0]
    assert as_signed_int(harness.call(app, "viaSigned(uint256)", 0).abi_return) == -4
    assert as_int(harness.call(app, "storeThenCall(uint256)", 3).abi_return) == 33
    assert harness.call(app, "pointerAddress()").abi_return is True
    store_address = algosdk.encoding.encode_address(bytes(24) + store.app_id.to_bytes(8, "big"))
    assert as_int(harness.call(app, "viaOther(address)", store_address,
                               extra_fee=10_000, extra_apps=[store.app_id]).abi_return) == 7
