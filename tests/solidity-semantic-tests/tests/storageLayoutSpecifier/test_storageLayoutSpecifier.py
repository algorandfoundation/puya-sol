"""Tests for the storageLayoutSpecifier category."""
import pytest

from framework import rpad, as_int, as_bytes
from framework.call import UnexpectedRevert


def test_base_slot_max_value(harness):
    app = harness.compile_and_deploy("storageLayoutSpecifier/contracts/base_slot_max_value.sol")
    # f(uint256): 4 -> 8
    assert as_int(harness.call(app, "f(uint256)", 4).abi_return) == 8

def test_constructor(harness):
    app = harness.compile_and_deploy("storageLayoutSpecifier/contracts/constructor.sol", ctor_args=[1, 2, 3])
    # x() -> 2
    assert as_int(harness.call(app, "x()").abi_return) == 2
    # y() -> 4
    assert as_int(harness.call(app, "y()").abi_return) == 4
    # z() -> 6
    assert as_int(harness.call(app, "z()").abi_return) == 6

def test_delete(harness):
    app = harness.compile_and_deploy("storageLayoutSpecifier/contracts/delete.sol")
    # fillArray() -> 3
    assert as_int(harness.call(app, "fillArray()").abi_return) == 3
    # arrayLength() -> 3
    assert as_int(harness.call(app, "arrayLength()").abi_return) == 3
    # array(uint256): 2 -> 3
    assert as_int(harness.call(app, "array(uint256)", 2).abi_return) == 3
    # deleteLast() ->
    r = harness.call(app, "deleteLast()")
    # (void return — call succeeding is the assertion)
    # array(uint256): 2 -> 0
    assert as_int(harness.call(app, "array(uint256)", 2).abi_return) == 0
    # deleteArray() ->
    harness.call(app, "deleteArray()")
    # (void return — call succeeding is the assertion)
    # arrayLength() -> 0
    assert as_int(harness.call(app, "arrayLength()").abi_return) == 0

def test_delete_transient_storage(harness):
    app = harness.compile_and_deploy("storageLayoutSpecifier/contracts/delete_transient_storage.sol")
    # f() ->
    harness.call(app, "f()")
    # (void return — call succeeding is the assertion)

def test_dynamic_array_storage_end(harness):
    # Each call walks 600 elements (19.2 KB of array data): init() measures
    # 143,791 opcodes, validate() 77,482 and clear() 143,928, inside the
    # harness's ~170k amplified pool (the AVM group ceiling is ~190k). The
    # data's 10 page boxes plus the length's need ~9.2 ALGO of min balance.
    app = harness.compile_and_deploy(
        "storageLayoutSpecifier/contracts/dynamic_array_storage_end.sol",
        ensure_budget={"init": 100_000, "validate": 100_000, "clear": 100_000},
        fund_wei=3_200_000)
    # init() ->
    r = harness.call(app, "init()", extra_fee=150_000)
    # (void return — call succeeding is the assertion)
    # validate() ->
    r = harness.call(app, "validate()", extra_fee=150_000)
    # (void return — call succeeding is the assertion)
    # clear() ->
    harness.call(app, "clear()", extra_fee=150_000)
    # (void return — call succeeding is the assertion)

def test_function_from_base_contract(harness):
    app = harness.compile_and_deploy("storageLayoutSpecifier/contracts/function_from_base_contract.sol")
    # f() -> 1
    assert as_int(harness.call(app, "f()").abi_return) == 1
    # g() -> 2
    assert as_int(harness.call(app, "g()").abi_return) == 2
    # test() -> 6
    assert as_int(harness.call(app, "test()").abi_return) == 6
    # x() -> 2
    assert as_int(harness.call(app, "x()").abi_return) == 2
    # y() -> 4
    assert as_int(harness.call(app, "y()").abi_return) == 4
    # z() -> 6
    assert as_int(harness.call(app, "z()").abi_return) == 6

def test_getters(harness):
    app = harness.compile_and_deploy("storageLayoutSpecifier/contracts/getters.sol")
    # x() -> 1
    assert as_int(harness.call(app, "x()").abi_return) == 1
    # y() -> 2
    assert as_int(harness.call(app, "y()").abi_return) == 2
    # z() -> 3
    assert as_int(harness.call(app, "z()").abi_return) == 3

def test_inheritance_from_abstract_contract(harness):
    app = harness.compile_and_deploy("storageLayoutSpecifier/contracts/inheritance_from_abstract_contract.sol")
    # f() -> 10
    assert as_int(harness.call(app, "f()").abi_return) == 10
    # x() -> 8
    assert as_int(harness.call(app, "x()").abi_return) == 8
    # y() -> 10
    assert as_int(harness.call(app, "y()").abi_return) == 10

def test_inheritance_from_interface(harness):
    app = harness.compile_and_deploy("storageLayoutSpecifier/contracts/inheritance_from_interface.sol")
    # f(uint256): 8 -> 6
    assert as_int(harness.call(app, "f(uint256)", 8).abi_return) == 6
    # y() -> 6
    assert as_int(harness.call(app, "y()").abi_return) == 6

def test_inheritance_from_same_base_state_var_slots(harness):
    # Test's ctor spawns 3 child apps (new A/B/C), each an inner app-create +
    # fund payment — postinit_inner_txns covers their fees in the outer group.
    app = harness.compile_and_deploy('storageLayoutSpecifier/contracts/inheritance_from_same_base_state_var_slots.sol', postinit_inner_txns=6)
    assert as_int(harness.call(app, 'contractASlots()').abi_return) == 0
    r = harness.call(app, 'contractBSlots()')
    assert tuple(as_int(x) for x in r.abi_return) == (5, 6,)
    r = harness.call(app, 'contractCSlots()')
    assert tuple(as_int(x) for x in r.abi_return) == (9, 10,)

def test_inheritance_simple(harness):
    app = harness.compile_and_deploy("storageLayoutSpecifier/contracts/inheritance_simple.sol")
    # f() -> 8
    assert as_int(harness.call(app, "f()").abi_return) == 8
    # x() -> 6
    assert as_int(harness.call(app, "x()").abi_return) == 6
    # y() -> 8
    assert as_int(harness.call(app, "y()").abi_return) == 8

def test_inheritance_state_variable_slot_offset(harness):
    app = harness.compile_and_deploy("storageLayoutSpecifier/contracts/inheritance_state_variable_slot_offset.sol")
    # xSlotOffset() -> 7, 0
    r = harness.call(app, "xSlotOffset()")
    assert tuple(as_int(x) for x in r.abi_return) == (7, 0)
    # ySlotOffset() -> 8, 0
    r = harness.call(app, "ySlotOffset()")
    assert tuple(as_int(x) for x in r.abi_return) == (8, 0)
    # wSlotOffset() -> 8, 16
    r = harness.call(app, "wSlotOffset()")
    assert tuple(as_int(x) for x in r.abi_return) == (8, 16)
    # zSlotOffset() -> 9, 0
    r = harness.call(app, "zSlotOffset()")
    assert tuple(as_int(x) for x in r.abi_return) == (9, 0)

def test_inline_assembly_direct_load(harness):
    app = harness.compile_and_deploy("storageLayoutSpecifier/contracts/inline_assembly_direct_load.sol")
    # f() -> 16
    assert as_int(harness.call(app, "f()").abi_return) == 16
    # x() -> 16
    assert as_int(harness.call(app, "x()").abi_return) == 16

def test_inline_assembly_direct_store(harness):
    app = harness.compile_and_deploy("storageLayoutSpecifier/contracts/inline_assembly_direct_store.sol")
    # f() -> 16
    assert as_int(harness.call(app, "f()").abi_return) == 16
    # x() -> 16
    assert as_int(harness.call(app, "x()").abi_return) == 16

def test_last_allowed_storage_slot(harness):
    app = harness.compile_and_deploy("storageLayoutSpecifier/contracts/last_allowed_storage_slot.sol")
    # f(uint256): 4 -> 8
    assert as_int(harness.call(app, "f(uint256)", 4).abi_return) == 8
    # x() -> 8
    assert as_int(harness.call(app, "x()").abi_return) == 8

@pytest.mark.xfail(reason="ACCEPTED LIMIT (box references per group): init() writes 1000 mapping "
    "entries in one call, one box each, and an AVM group can reference at most 256 boxes "
    "(16 transactions x 16 access-list entries; 128 with reference arrays).", strict=True, raises=UnexpectedRevert)
def test_mapping_storage_end(harness):
    app = harness.compile_and_deploy("storageLayoutSpecifier/contracts/mapping_storage_end.sol")
    # init() ->
    r = harness.call(app, "init()")
    # (void return — call succeeding is the assertion)
    # validate() ->
    harness.call(app, "validate()")
    # (void return — call succeeding is the assertion)

def test_multiple_inheritance(harness):
    app = harness.compile_and_deploy("storageLayoutSpecifier/contracts/multiple_inheritance.sol")
    # test() -> 1, 2, 3, 5
    r = harness.call(app, "test()")
    assert tuple(as_int(x) for x in r.abi_return) == (1, 2, 3, 5)
    # x() -> 1
    assert as_int(harness.call(app, "x()").abi_return) == 1
    # y() -> 2
    assert as_int(harness.call(app, "y()").abi_return) == 2
    # w() -> 3
    assert as_int(harness.call(app, "w()").abi_return) == 3
    # z() -> 5
    assert as_int(harness.call(app, "z()").abi_return) == 5

def test_multiple_inheritance_state_var_slots(harness):
    app = harness.compile_and_deploy("storageLayoutSpecifier/contracts/multiple_inheritance_state_var_slots.sol")
    # xSlotOffset() -> 2, 0
    r = harness.call(app, "xSlotOffset()")
    assert tuple(as_int(x) for x in r.abi_return) == (2, 0)
    # ySlotOffset() -> 3, 0
    r = harness.call(app, "ySlotOffset()")
    assert tuple(as_int(x) for x in r.abi_return) == (3, 0)
    # wSlotOffset() -> 3, 4
    r = harness.call(app, "wSlotOffset()")
    assert tuple(as_int(x) for x in r.abi_return) == (3, 4)
    # zSlotOffset() -> 4, 0
    r = harness.call(app, "zSlotOffset()")
    assert tuple(as_int(x) for x in r.abi_return) == (4, 0)

def test_state_variable_arithmetic_expression(harness):
    app = harness.compile_and_deploy("storageLayoutSpecifier/contracts/state_variable_arithmetic_expression.sol")
    # f(uint256): 2 -> 0
    assert as_int(harness.call(app, "f(uint256)", 2).abi_return) == 0
    # f(uint256): 3 -> 5
    assert as_int(harness.call(app, "f(uint256)", 3).abi_return) == 5
    # f(uint256): 5 -> 15
    assert as_int(harness.call(app, "f(uint256)", 5).abi_return) == 15
    # x() -> 10
    assert as_int(harness.call(app, "x()").abi_return) == 10
    # y() -> 17
    assert as_int(harness.call(app, "y()").abi_return) == 17
    # z() -> 15
    assert as_int(harness.call(app, "z()").abi_return) == 15

def test_state_variable_constant_and_immutable(harness):
    app = harness.compile_and_deploy("storageLayoutSpecifier/contracts/state_variable_constant_and_immutable.sol")
    # f() -> 11
    assert as_int(harness.call(app, "f()").abi_return) == 11
    # g() -> 200
    assert as_int(harness.call(app, "g()").abi_return) == 200

def test_state_variable_dynamic_array(harness):
    app = harness.compile_and_deploy("storageLayoutSpecifier/contracts/state_variable_dynamic_array.sol")
    # initA() -> 1, 2, 3
    r = harness.call(app, "initA()")
    assert tuple(as_int(x) for x in r.abi_return) == (1, 2, 3)
    # arrayA(uint256): 0 -> 1
    assert as_int(harness.call(app, "arrayA(uint256)", 0).abi_return) == 1
    # arrayALength() -> 3
    assert as_int(harness.call(app, "arrayALength()").abi_return) == 3
    # arrayCLength() -> 0
    assert as_int(harness.call(app, "arrayCLength()").abi_return) == 0
    # initCFromAInReverse() -> 3, 2, 1
    r = harness.call(app, "initCFromAInReverse()")
    assert tuple(as_int(x) for x in r.abi_return) == (3, 2, 1)
    # clearA() ->
    r = harness.call(app, "clearA()")
    # (void return — call succeeding is the assertion)
    # arrayC(uint256): 0 -> 3
    assert as_int(harness.call(app, "arrayC(uint256)", 0).abi_return) == 3
    # arrayALength() -> 0
    assert as_int(harness.call(app, "arrayALength()").abi_return) == 0
    # arrayCLength() -> 3
    assert as_int(harness.call(app, "arrayCLength()").abi_return) == 3

def test_state_variable_enum(harness):
    app = harness.compile_and_deploy("storageLayoutSpecifier/contracts/state_variable_enum.sol")
    # cSlotOffset() -> 42, 0
    r = harness.call(app, "cSlotOffset()")
    assert tuple(as_int(x) for x in r.abi_return) == (42, 0)
    # checkBlue() -> false
    r = harness.call(app, "checkBlue()")
    assert bool(as_int(r.abi_return)) is False
    # setBlue() ->
    r = harness.call(app, "setBlue()")
    # (void return — call succeeding is the assertion)
    # checkBlue() -> true
    r = harness.call(app, "checkBlue()")
    assert bool(as_int(r.abi_return)) is True

def test_state_variable_mapping(harness):
    app = harness.compile_and_deploy("storageLayoutSpecifier/contracts/state_variable_mapping.sol")
    # setup() ->
    r = harness.call(app, "setup()")
    # (void return — call succeeding is the assertion)
    # open(uint256): 3 -> 0x20, 5, "Empty"
    r = harness.call(app, "open(uint256)", 3)
    assert r.abi_return == 'Empty'
    # open(uint256): 2 -> 0x20, 6, "Locked"
    r = harness.call(app, "open(uint256)", 2)
    assert r.abi_return == 'Locked'
    # open(uint256): 1 -> 0x20, 7, "Monster"
    r = harness.call(app, "open(uint256)", 1)
    assert r.abi_return == 'Monster'

def test_state_variable_reference_types_slot_offset(harness):
    from framework.evm import EVM, evm_call
    # EVM profile: an address packed beside other fields has no algorand-address form.
    app = harness.compile_and_deploy("storageLayoutSpecifier/contracts/state_variable_reference_types_slot_offset.sol", extra_args=EVM)
    # s1SlotOffset() -> 42, 0
    assert evm_call(harness, app, "s1SlotOffset()", returns=["uint256"] * 2) == (42, 0)
    # dArraySlotOffset() -> 44, 0
    assert evm_call(harness, app, "dArraySlotOffset()", returns=["uint256"] * 2) == (44, 0)
    # sArraySlotOffset() -> 49, 0
    assert evm_call(harness, app, "sArraySlotOffset()", returns=["uint256"] * 2) == (49, 0)
    # bArraySlotOffset() -> 69, 0
    assert evm_call(harness, app, "bArraySlotOffset()", returns=["uint256"] * 2) == (69, 0)
    # strSlotOffset() -> 70, 0
    assert evm_call(harness, app, "strSlotOffset()", returns=["uint256"] * 2) == (70, 0)

def test_state_variable_slot_offset(harness):
    app = harness.compile_and_deploy("storageLayoutSpecifier/contracts/state_variable_slot_offset.sol")
    # xSlotOffset() -> 7, 0
    r = harness.call(app, "xSlotOffset()")
    assert tuple(as_int(x) for x in r.abi_return) == (7, 0)
    # ySlotOffset() -> 7, 1
    r = harness.call(app, "ySlotOffset()")
    assert tuple(as_int(x) for x in r.abi_return) == (7, 1)
    # zSlotOffset() -> 8, 0
    r = harness.call(app, "zSlotOffset()")
    assert tuple(as_int(x) for x in r.abi_return) == (8, 0)

def test_state_variable_struct(harness):
    from framework.evm import EVM, evm_call
    # EVM profile: an address packed beside other fields has no algorand-address form.
    app = harness.compile_and_deploy("storageLayoutSpecifier/contracts/state_variable_struct.sol", extra_args=EVM)
    # initS1() -> 7, 0x0abc, 1
    assert tuple(int(x, 16) if isinstance(x, str) else int(x) for x in evm_call(harness, app, "initS1()", returns=["uint256", "address", "bool"])) == (7, 2748, 1)
    # initS2() -> 8, 0x0def, 0
    assert tuple(int(x, 16) if isinstance(x, str) else int(x) for x in evm_call(harness, app, "initS2()", returns=["uint256", "address", "bool"])) == (8, 3567, 0)
    # s1() -> 7, 0x0abc, 1
    assert tuple(int(x, 16) if isinstance(x, str) else int(x) for x in evm_call(harness, app, "s1()", returns=["uint256", "address", "bool"])) == (7, 2748, 1)
    # s2() -> 8, 0x0def, 0
    assert tuple(int(x, 16) if isinstance(x, str) else int(x) for x in evm_call(harness, app, "s2()", returns=["uint256", "address", "bool"])) == (8, 3567, 0)

def test_state_variables_transient(harness):
    app = harness.compile_and_deploy("storageLayoutSpecifier/contracts/state_variables_transient.sol")
    # test() -> 2
    assert as_int(harness.call(app, "test()").abi_return) == 2

def test_storage_reference_array(harness):
    app = harness.compile_and_deploy("storageLayoutSpecifier/contracts/storage_reference_array.sol")
    # initUsingReference() ->
    harness.call(app, "initUsingReference()")
    # (void return — call succeeding is the assertion)
    # array(uint256): 0 -> 1
    assert as_int(harness.call(app, "array(uint256)", 0).abi_return) == 1
    # array(uint256): 9 -> 10
    assert as_int(harness.call(app, "array(uint256)", 9).abi_return) == 10

def test_storage_reference_inheritance(harness):
    app = harness.compile_and_deploy("storageLayoutSpecifier/contracts/storage_reference_inheritance.sol")
    # InitUsingReference() ->
    r = harness.call(app, "InitUsingReference()")
    # (void return — call succeeding is the assertion)
    # s() -> 2, true
    r = harness.call(app, "s()")
    assert list(r.abi_return) == [2, True]

def test_storage_reference_library_function(harness):
    app = harness.compile_and_deploy("storageLayoutSpecifier/contracts/storage_reference_library_function.sol")
    # initUsingReference() ->
    r = harness.call(app, "initUsingReference()")
    # (void return — call succeeding is the assertion)
    # s() -> 2, true
    r = harness.call(app, "s()")
    assert list(r.abi_return) == [2, True]

def test_transient_state_variable_slot_offset(harness):
    app = harness.compile_and_deploy("storageLayoutSpecifier/contracts/transient_state_variable_slot_offset.sol")
    # xSlotOffset() -> 0, 0
    r = harness.call(app, "xSlotOffset()")
    assert tuple(as_int(x) for x in r.abi_return) == (0, 0)
    # ySlotOffset() -> 7, 0
    r = harness.call(app, "ySlotOffset()")
    assert tuple(as_int(x) for x in r.abi_return) == (7, 0)
    # wSlotOffset() -> 1, 0
    r = harness.call(app, "wSlotOffset()")
    assert tuple(as_int(x) for x in r.abi_return) == (1, 0)
    # zSlotOffset() -> 8, 0
    r = harness.call(app, "zSlotOffset()")
    assert tuple(as_int(x) for x in r.abi_return) == (8, 0)

def test_variable_cleanup(harness):
    app = harness.compile_and_deploy("storageLayoutSpecifier/contracts/variable_cleanup.sol")
    # f(uint256,int256,bytes3): 0x0100, 0xffffffffffffffffffffffffffffffffffffffffffffffffffffffffffffff7f, "abc" -> 0x00, 0x7f, "ab"
    r = harness.call(app, "f(uint256,int256,bytes3)", 256, 0xffffffffffffffffffffffffffffffffffffffffffffffffffffffffffffff7f, bytes.fromhex('616263'))
    x, y, b = r.abi_return
    assert (x, y, as_bytes(b)) == (0, 0x7f, rpad(b"ab", 32))

def test_variable_cleanup_sstore(harness):
    app = harness.compile_and_deploy('storageLayoutSpecifier/contracts/variable_cleanup_sstore.sol')
    harness.call(app, 'f()')

def test_virtual_functions(harness):
    app = harness.compile_and_deploy("storageLayoutSpecifier/contracts/virtual_functions.sol")
    # f() -> 1
    assert as_int(harness.call(app, "f()").abi_return) == 1
    # g() -> 3
    assert as_int(harness.call(app, "g()").abi_return) == 3
    # h() -> 6
    assert as_int(harness.call(app, "h()").abi_return) == 6
    # x() -> 1
    assert as_int(harness.call(app, "x()").abi_return) == 1
    # y() -> 3
    assert as_int(harness.call(app, "y()").abi_return) == 3
    # z() -> 6
    assert as_int(harness.call(app, "z()").abi_return) == 6
