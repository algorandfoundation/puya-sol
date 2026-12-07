"""Storage repros; expected values are legacy solc on py-evm.

Loop hoists must keep literal mapping keys apart (`1` vs `1 ether`, "a]['b").
A sequencing temp must not be re-read after its index was reassigned.
Constant slots inside dynamic data nested in structs/fixed arrays.
"""

import pytest

from framework import as_int

SOURCE = "puyasolRegression/contracts/storage_keys_and_rebinds.sol"


def ints(harness, app, sig, *args):
    value = harness.call(app, sig, *args).abi_return
    return tuple(map(as_int, value)) if isinstance(value, (list, tuple)) else as_int(value)


@pytest.mark.parametrize("via_ir", [False, True])
def test_loop_literal_keys(harness, via_ir):
    app = harness.compile_and_deploy(SOURCE, contract_name="LoopLiteralKeys", via_yul_behavior=via_ir)
    harness.call(app, "fill()")
    assert ints(harness, app, "sumView()") == 3300
    assert ints(harness, app, "sumMut()") == 3300
    assert ints(harness, app, "lenView()") == 603
    app = harness.compile_and_deploy(SOURCE, contract_name="LoopStringKeys", via_yul_behavior=via_ir)
    harness.call(app, "fill()")
    assert ints(harness, app, "sum()") == 330
    app = harness.compile_and_deploy(SOURCE, contract_name="LoopModifier", via_yul_behavior=via_ir)
    harness.call(app, "fill()")
    harness.call(app, "run()")
    assert ints(harness, app, "total()") == 4063


@pytest.mark.parametrize("via_ir", [False, True])
def test_tuple_index_rebind(harness, via_ir):
    app = harness.compile_and_deploy(SOURCE, contract_name="TupleIndexRebind", via_yul_behavior=via_ir)
    assert ints(harness, app, "t1(uint256)", 2) == (5, 0)
    assert ints(harness, app, "t2(uint256)", 3) == (9, 0)
    assert ints(harness, app, "t3(uint256)", 1) == (4, 0)
    assert ints(harness, app, "t4(uint256)", 1) == (0, 4)
    assert ints(harness, app, "t5(uint256)", 1) == (10, 5)


@pytest.mark.parametrize("via_ir", [False, True])
def test_constant_slots_in_nested_data(harness, via_ir):
    app = harness.compile_and_deploy(SOURCE, contract_name="StructArrayData", via_yul_behavior=via_ir)
    harness.call(app, "fill()")
    assert ints(harness, app, "asmRead()") == 11
    harness.call(app, "asmWrite(uint256)", 99)
    assert ints(harness, app, "typed(uint256)", 2) == 99
    assert ints(harness, app, "typed(uint256)", 1) == 11
    app = harness.compile_and_deploy(SOURCE, contract_name="RepointIntoData", via_yul_behavior=via_ir)
    harness.call(app, "fill()")
    assert ints(harness, app, "viaPtr()") == 11
    harness.call(app, "writePtr(uint256)", 77)
    assert ints(harness, app, "typed(uint256)", 1) == 77
    app = harness.compile_and_deploy(SOURCE, contract_name="FixedOfDynamic", via_yul_behavior=via_ir)
    harness.call(app, "fill()")
    assert ints(harness, app, "asmRead()") == 21
    assert ints(harness, app, "typed(uint256)", 1) == 21


@pytest.mark.parametrize("via_ir", [False, True])
def test_repoint_wraps_past_2_256(harness, via_ir):
    app = harness.compile_and_deploy(SOURCE, contract_name="WrapRepoint", via_yul_behavior=via_ir)
    assert ints(harness, app, "get()") == (42, 42)
    harness.call(app, "set()")  # element 6 wraps to slot 1; element 5 is y's slot 0
    assert ints(harness, app, "get()") == (42, 42)


@pytest.mark.parametrize("via_ir", [False, True])
def test_folded_bitwise_slots(harness, via_ir):
    app = harness.compile_and_deploy(SOURCE, contract_name="WrapRepointNot", via_yul_behavior=via_ir)
    assert ints(harness, app, "get()") == (42, 42)
    harness.call(app, "set()")
    assert ints(harness, app, "get()") == (42, 42)
    app = harness.compile_and_deploy(SOURCE, contract_name="Erc7201", via_yul_behavior=via_ir)
    harness.call(app, "put(uint256)", 3)
    harness.call(app, "put(uint256)", 4)
    assert ints(harness, app, "get()") == (7, 2, 42)
