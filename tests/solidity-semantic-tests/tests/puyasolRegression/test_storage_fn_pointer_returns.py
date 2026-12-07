"""storage-returning internal function pointers with mixed candidates.

Expected values are legacy solc on py-evm (0 of 11 calls differ)."""

import pytest

from framework import as_int
from framework.revert import Panic


@pytest.mark.parametrize("via_ir", [False, True])
def test_mixed_storage_return_candidates(harness, via_ir):
    app = harness.compile_and_deploy(
        "puyasolRegression/contracts/storage_fn_pointer_returns.sol",
        contract_name="StorageFnPointerReturns", via_yul_behavior=via_ir)

    def call(sig, *args):
        return tuple(map(as_int, harness.call(app, sig, *args).abi_return))

    harness.call(app, "setup()")
    assert call("pick(uint256,uint256,uint128)", 0, 1, 5) == (5, 0, 0, 1)
    assert call("pick(uint256,uint256,uint128)", 1, 0, 3) == (0, 3, 0, 1)
    harness.call(app, "pick(uint256,uint256,uint128)", 2, 7, 4, expect_revert=Panic(0x32))
    assert call("pick(uint256,uint256,uint128)", 0, 1, 2) == (7, 3, 0, 2)
    assert call("pickArray(uint256,uint256,uint256)", 0, 1, 9) == (1, 0, 2)
    assert call("pickArray(uint256,uint256,uint256)", 1, 0, 8) == (0, 1, 0)
    assert call("pickArray(uint256,uint256,uint256)", 2, 1, 7) == (1, 1, 3)
    assert as_int(harness.call(app, "storedPick(uint256,uint256)", 0, 0).abi_return) == 7
    assert as_int(harness.call(app, "storedPick(uint256,uint256)", 1, 0).abi_return) == 10
    harness.call(app, "pick(uint256,uint256,uint128)", 0, 5, 1, expect_revert=Panic(0x32))
