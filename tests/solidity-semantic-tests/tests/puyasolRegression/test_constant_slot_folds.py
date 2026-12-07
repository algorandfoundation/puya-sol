"""Constant slot folding; expected values are legacy solc on py-evm (0 of 11 differ).

ConstantSlotFolds reads word 1 of a re-pointed struct through `add(BASEN, 1)`,
so it must fall back to word boxes; ConstantSlotAnchored keeps anchor boxes.."""

import pytest

from framework import as_int


@pytest.mark.parametrize("via_ir", [False, True])
def test_constant_slot_folds(harness, via_ir):
    app = harness.compile_and_deploy(
        "puyasolRegression/contracts/constant_slot_folds.sol",
        contract_name="ConstantSlotFolds", via_yul_behavior=via_ir)

    def value(sig, *args):
        return as_int(harness.call(app, sig, *args).abi_return)

    harness.call(app, "setImpl(uint256)", 11)
    assert value("getImpl()") == 11
    harness.call(app, "setPair(uint256,uint256)", 3, 4)
    assert value("readB()") == 4
    assert value("typedB()") == 4
    harness.call(app, "writeB(uint256)", 9)
    assert value("typedB()") == 9
    assert value("readB()") == 9
    assert value("named(uint256)", 5) == 5
    assert value("named(uint256)", 2) == 7
    assert value("hexNamed(uint256)", 8) == 8


@pytest.mark.parametrize("via_ir", [False, True])
def test_constant_slot_outside_objects_keeps_anchors(harness, via_ir):
    app = harness.compile_and_deploy(
        "puyasolRegression/contracts/constant_slot_folds.sol",
        contract_name="ConstantSlotAnchored", via_yul_behavior=via_ir)
    harness.call(app, "put(uint256,uint256)", 1, 5)
    harness.call(app, "put(uint256,uint256)", 2, 7)
    harness.call(app, "put(uint256,uint256)", 1, 1)
    assert as_int(harness.call(app, "total()").abi_return) == 13
    assert tuple(map(as_int, harness.call(app, "item(uint256,uint256)", 1, 0).abi_return)) == (6, 5)
    assert tuple(map(as_int, harness.call(app, "item(uint256,uint256)", 2, 2).abi_return)) == (7, 1)
