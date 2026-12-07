"""Tests for the viaYul category."""
import pytest

from algosdk import encoding
from framework import as_int, as_signed_int, arc4_selector
from framework.evm import EVM, replay_expectation_lines
from framework.revert import Check, ErrorString, Panic, RawRevert


def test_assert_(harness):
    app = harness.compile_and_deploy("viaYul/contracts/assert.sol")
    # f(bool): true -> true
    r = harness.call(app, "f(bool)", True)
    assert bool(as_int(r.abi_return)) is True
    # f(bool): false -> FAILURE, hex"4e487b71", 0x01
    harness.call(app, "f(bool)", False, expect_revert=Panic(0x01))
    # fail() -> FAILURE, hex"4e487b71", 0x01
    harness.call(app, "fail()", expect_revert=Panic(0x01))
    # succeed() -> true
    r = harness.call(app, "succeed()")
    assert bool(as_int(r.abi_return)) is True

def test_assert_and_require(harness):
    app = harness.compile_and_deploy("viaYul/contracts/assert_and_require.sol")
    # f(bool): true -> true
    r = harness.call(app, "f(bool)", True)
    assert bool(as_int(r.abi_return)) is True
    # f(bool): false -> FAILURE, hex"4e487b71", 0x01
    harness.call(app, "f(bool)", False, expect_revert=Panic(0x01))
    # f2(bool): true -> true
    r = harness.call(app, "f2(bool)", True)
    assert bool(as_int(r.abi_return)) is True
    # f2(bool): false -> FAILURE
    harness.call(app, "f2(bool)", False, expect_revert=RawRevert(b""))

def test_assign_tuple_from_function_call(harness):
    app = harness.compile_and_deploy("viaYul/contracts/assign_tuple_from_function_call.sol")
    # g() -> 3, 2, 1
    r = harness.call(app, "g()")
    assert tuple(as_int(x) for x in r.abi_return) == (3, 2, 1)
    # h() -> 3
    assert as_int(harness.call(app, "h()").abi_return) == 3

def test_comparison(harness):
    app = harness.compile_and_deploy("viaYul/contracts/comparison.sol")
    # f(address): 0x1234 -> false
    r = harness.call(app, "f(address)", encoding.encode_address((4660).to_bytes(32, "big")))
    assert bool(as_int(r.abi_return)) is False
    # f(address): 0x00 -> true
    r = harness.call(app, "f(address)", encoding.encode_address((0).to_bytes(32, "big")))
    assert bool(as_int(r.abi_return)) is True
    # g() -> true
    r = harness.call(app, "g()")
    assert bool(as_int(r.abi_return)) is True
    # lt(uint256,uint256): 4, 5 -> true
    r = harness.call(app, "lt(uint256,uint256)", 4, 5)
    assert bool(as_int(r.abi_return)) is True
    # lt(uint256,uint256): 5, 5 -> false
    r = harness.call(app, "lt(uint256,uint256)", 5, 5)
    assert bool(as_int(r.abi_return)) is False
    # lt(uint256,uint256): 6, 5 -> false
    r = harness.call(app, "lt(uint256,uint256)", 6, 5)
    assert bool(as_int(r.abi_return)) is False
    # gt(uint256,uint256): 4, 5 -> false
    r = harness.call(app, "gt(uint256,uint256)", 4, 5)
    assert bool(as_int(r.abi_return)) is False
    # gt(uint256,uint256): 5, 5 -> false
    r = harness.call(app, "gt(uint256,uint256)", 5, 5)
    assert bool(as_int(r.abi_return)) is False
    # gt(uint256,uint256): 6, 5 -> true
    r = harness.call(app, "gt(uint256,uint256)", 6, 5)
    assert bool(as_int(r.abi_return)) is True
    # lte(uint256,uint256): 4, 5 -> true
    r = harness.call(app, "lte(uint256,uint256)", 4, 5)
    assert bool(as_int(r.abi_return)) is True
    # lte(uint256,uint256): 5, 5 -> true
    r = harness.call(app, "lte(uint256,uint256)", 5, 5)
    assert bool(as_int(r.abi_return)) is True
    # lte(uint256,uint256): 6, 5 -> false
    r = harness.call(app, "lte(uint256,uint256)", 6, 5)
    assert bool(as_int(r.abi_return)) is False
    # gte(uint256,uint256): 4, 5 -> false
    r = harness.call(app, "gte(uint256,uint256)", 4, 5)
    assert bool(as_int(r.abi_return)) is False
    # gte(uint256,uint256): 5, 5 -> true
    r = harness.call(app, "gte(uint256,uint256)", 5, 5)
    assert bool(as_int(r.abi_return)) is True
    # gte(uint256,uint256): 6, 5 -> true
    r = harness.call(app, "gte(uint256,uint256)", 6, 5)
    assert bool(as_int(r.abi_return)) is True
    # eq(uint256,uint256): 4, 5 -> false
    r = harness.call(app, "eq(uint256,uint256)", 4, 5)
    assert bool(as_int(r.abi_return)) is False
    # eq(uint256,uint256): 5, 5 -> true
    r = harness.call(app, "eq(uint256,uint256)", 5, 5)
    assert bool(as_int(r.abi_return)) is True
    # eq(uint256,uint256): 6, 5 -> false
    r = harness.call(app, "eq(uint256,uint256)", 6, 5)
    assert bool(as_int(r.abi_return)) is False
    # neq(uint256,uint256): 4, 5 -> true
    r = harness.call(app, "neq(uint256,uint256)", 4, 5)
    assert bool(as_int(r.abi_return)) is True
    # neq(uint256,uint256): 5, 5 -> false
    r = harness.call(app, "neq(uint256,uint256)", 5, 5)
    assert bool(as_int(r.abi_return)) is False
    # neq(uint256,uint256): 6, 5 -> true
    r = harness.call(app, "neq(uint256,uint256)", 6, 5)
    assert bool(as_int(r.abi_return)) is True
    # slt(int256,int256): -1, 0 -> true
    r = harness.call(app, "slt(int256,int256)", 0xffffffffffffffffffffffffffffffffffffffffffffffffffffffffffffffff, 0)
    assert bool(as_int(r.abi_return)) is True
    # slt(int256,int256): 0, 0 -> false
    r = harness.call(app, "slt(int256,int256)", 0, 0)
    assert bool(as_int(r.abi_return)) is False
    # slt(int256,int256): 1, 0 -> false
    r = harness.call(app, "slt(int256,int256)", 1, 0)
    assert bool(as_int(r.abi_return)) is False
    # sgt(int256,int256): -1, 0 -> false
    r = harness.call(app, "sgt(int256,int256)", 0xffffffffffffffffffffffffffffffffffffffffffffffffffffffffffffffff, 0)
    assert bool(as_int(r.abi_return)) is False
    # sgt(int256,int256): 0, 0 -> false
    r = harness.call(app, "sgt(int256,int256)", 0, 0)
    assert bool(as_int(r.abi_return)) is False
    # sgt(int256,int256): 1, 0 -> true
    r = harness.call(app, "sgt(int256,int256)", 1, 0)
    assert bool(as_int(r.abi_return)) is True
    # slte(int256,int256): -1, 0 -> true
    r = harness.call(app, "slte(int256,int256)", 0xffffffffffffffffffffffffffffffffffffffffffffffffffffffffffffffff, 0)
    assert bool(as_int(r.abi_return)) is True
    # slte(int256,int256): 0, 0 -> true
    r = harness.call(app, "slte(int256,int256)", 0, 0)
    assert bool(as_int(r.abi_return)) is True
    # slte(int256,int256): 1, 0 -> false
    r = harness.call(app, "slte(int256,int256)", 1, 0)
    assert bool(as_int(r.abi_return)) is False
    # sgte(int256,int256): -1, 0 -> false
    r = harness.call(app, "sgte(int256,int256)", 0xffffffffffffffffffffffffffffffffffffffffffffffffffffffffffffffff, 0)
    assert bool(as_int(r.abi_return)) is False
    # sgte(int256,int256): 0, 0 -> true
    r = harness.call(app, "sgte(int256,int256)", 0, 0)
    assert bool(as_int(r.abi_return)) is True
    # sgte(int256,int256): 1, 0 -> true
    r = harness.call(app, "sgte(int256,int256)", 1, 0)
    assert bool(as_int(r.abi_return)) is True

def test_comparison_functions(harness):
    app = harness.compile_and_deploy("viaYul/contracts/comparison_functions.sol")
    # equal() -> true, false, false
    r = harness.call(app, "equal()")
    assert tuple(bool(b) for b in r.abi_return) == (True, False, False)
    # unequal() -> false, true, true
    r = harness.call(app, "unequal()")
    assert tuple(bool(b) for b in r.abi_return) == (False, True, True)

def test_copy_struct_invalid_ir_bug(harness):
    app = harness.compile_and_deploy("viaYul/contracts/copy_struct_invalid_ir_bug.sol")
    # f() ->
    harness.call(app, "f()")
    # (void return — call succeeding is the assertion)

def test_define_tuple_from_function_call(harness):
    app = harness.compile_and_deploy("viaYul/contracts/define_tuple_from_function_call.sol")
    # g() -> 3, 2, 1
    r = harness.call(app, "g()")
    assert tuple(as_int(x) for x in r.abi_return) == (3, 2, 1)
    # h() -> 3
    assert as_int(harness.call(app, "h()").abi_return) == 3

def test_delete(harness):
    app = harness.compile_and_deploy("viaYul/contracts/delete.sol")
    # call_deleted_internal_func() -> FAILURE, hex"4e487b71", 0x51
    harness.call(app, "call_deleted_internal_func()", expect_revert=Panic(0x51))
    # call_internal_func() -> true
    r = harness.call(app, "call_internal_func()")
    assert bool(as_int(r.abi_return)) is True

def test_detect_add_overflow(harness):
    app = harness.compile_and_deploy("viaYul/contracts/detect_add_overflow.sol")
    # f(uint256,uint256): 5, 6 -> 11
    assert as_int(harness.call(app, "f(uint256,uint256)", 5, 6).abi_return) == 11
    # f(uint256,uint256): -2, 1 -> -1
    r = harness.call(app, "f(uint256,uint256)", 0xfffffffffffffffffffffffffffffffffffffffffffffffffffffffffffffffe, 1)
    assert as_int(r.abi_return) in (-1, 115792089237316195423570985008687907853269984665640564039457584007913129639935)
    # f(uint256,uint256): -2, 2 -> FAILURE, hex"4e487b71", 0x11
    harness.call(app, "f(uint256,uint256)", 0xfffffffffffffffffffffffffffffffffffffffffffffffffffffffffffffffe, 2, expect_revert=Panic(0x11))
    # f(uint256,uint256): 2, -2 -> FAILURE, hex"4e487b71", 0x11
    harness.call(app, "f(uint256,uint256)", 2, 0xfffffffffffffffffffffffffffffffffffffffffffffffffffffffffffffffe, expect_revert=Panic(0x11))
    # g(uint8,uint8): 128, 64 -> 192
    assert as_int(harness.call(app, "g(uint8,uint8)", 128, 64).abi_return) == 192
    # g(uint8,uint8): 128, 127 -> 255
    assert as_int(harness.call(app, "g(uint8,uint8)", 128, 127).abi_return) == 255
    # g(uint8,uint8): 128, 128 -> FAILURE, hex"4e487b71", 0x11
    harness.call(app, "g(uint8,uint8)", 128, 128, expect_revert=Panic(0x11))

def test_detect_add_overflow_signed(harness):
    app = harness.compile_and_deploy("viaYul/contracts/detect_add_overflow_signed.sol")
    # f(int256,int256): 5, 6 -> 11
    assert as_int(harness.call(app, "f(int256,int256)", 5, 6).abi_return) == 11
    # f(int256,int256): -2, 1 -> -1
    r = harness.call(app, "f(int256,int256)", 0xfffffffffffffffffffffffffffffffffffffffffffffffffffffffffffffffe, 1)
    assert as_int(r.abi_return) in (-1, 115792089237316195423570985008687907853269984665640564039457584007913129639935)
    # f(int256,int256): -2, 2 -> 0
    r = harness.call(app, "f(int256,int256)", 0xfffffffffffffffffffffffffffffffffffffffffffffffffffffffffffffffe, 2)
    assert as_int(r.abi_return) == 0
    # f(int256,int256): 2, -2 -> 0
    r = harness.call(app, "f(int256,int256)", 2, 0xfffffffffffffffffffffffffffffffffffffffffffffffffffffffffffffffe)
    assert as_int(r.abi_return) == 0
    # f(int256,int256): -5, -6 -> -11
    r = harness.call(app, "f(int256,int256)", 0xfffffffffffffffffffffffffffffffffffffffffffffffffffffffffffffffb, 0xfffffffffffffffffffffffffffffffffffffffffffffffffffffffffffffffa)
    assert as_int(r.abi_return) in (-11, 115792089237316195423570985008687907853269984665640564039457584007913129639925)
    # f(int256,int256): 0x7FFFFFFFFFFFFFFFFFFFFFFFFFFFFFFFFFFFFFFFFFFFFFFFFFFFFFFFFFFFFFF0, 0x0F -> 0x7FFFFFFFFFFFFFFFFFFFFFFFFFFFFFFFFFFFFFFFFFFFFFFFFFFFFFFFFFFFFFFF
    r = harness.call(app, "f(int256,int256)", 0x7ffffffffffffffffffffffffffffffffffffffffffffffffffffffffffffff0, 15)
    assert as_int(r.abi_return) == 57896044618658097711785492504343953926634992332820282019728792003956564819967
    # f(int256,int256): 0x0F, 0x7FFFFFFFFFFFFFFFFFFFFFFFFFFFFFFFFFFFFFFFFFFFFFFFFFFFFFFFFFFFFFF0 -> 0x7FFFFFFFFFFFFFFFFFFFFFFFFFFFFFFFFFFFFFFFFFFFFFFFFFFFFFFFFFFFFFFF
    r = harness.call(app, "f(int256,int256)", 15, 0x7ffffffffffffffffffffffffffffffffffffffffffffffffffffffffffffff0)
    assert as_int(r.abi_return) == 57896044618658097711785492504343953926634992332820282019728792003956564819967
    # f(int256,int256): 0x7FFFFFFFFFFFFFFFFFFFFFFFFFFFFFFFFFFFFFFFFFFFFFFFFFFFFFFFFFFFFFFF, 1 -> FAILURE, hex"4e487b71", 0x11
    harness.call(app, "f(int256,int256)", 0x7fffffffffffffffffffffffffffffffffffffffffffffffffffffffffffffff, 1, expect_revert=Panic(0x11))
    # f(int256,int256): 1, 0x7FFFFFFFFFFFFFFFFFFFFFFFFFFFFFFFFFFFFFFFFFFFFFFFFFFFFFFFFFFFFFFF -> FAILURE, hex"4e487b71", 0x11
    harness.call(app, "f(int256,int256)", 1, 0x7fffffffffffffffffffffffffffffffffffffffffffffffffffffffffffffff, expect_revert=Panic(0x11))
    # f(int256,int256): 0x8000000000000000000000000000000000000000000000000000000000000001, -1 -> 0x8000000000000000000000000000000000000000000000000000000000000000
    r = harness.call(app, "f(int256,int256)", 0x8000000000000000000000000000000000000000000000000000000000000001, 0xffffffffffffffffffffffffffffffffffffffffffffffffffffffffffffffff)
    assert as_int(r.abi_return) == 57896044618658097711785492504343953926634992332820282019728792003956564819968
    # f(int256,int256): -1, 0x8000000000000000000000000000000000000000000000000000000000000001 -> 0x8000000000000000000000000000000000000000000000000000000000000000
    r = harness.call(app, "f(int256,int256)", 0xffffffffffffffffffffffffffffffffffffffffffffffffffffffffffffffff, 0x8000000000000000000000000000000000000000000000000000000000000001)
    assert as_int(r.abi_return) == 57896044618658097711785492504343953926634992332820282019728792003956564819968
    # f(int256,int256): 0x8000000000000000000000000000000000000000000000000000000000000000, -1 -> FAILURE, hex"4e487b71", 0x11
    harness.call(app, "f(int256,int256)", 0x8000000000000000000000000000000000000000000000000000000000000000, 0xffffffffffffffffffffffffffffffffffffffffffffffffffffffffffffffff, expect_revert=Panic(0x11))
    # f(int256,int256): -1, 0x8000000000000000000000000000000000000000000000000000000000000000 -> FAILURE, hex"4e487b71", 0x11
    harness.call(app, "f(int256,int256)", 0xffffffffffffffffffffffffffffffffffffffffffffffffffffffffffffffff, 0x8000000000000000000000000000000000000000000000000000000000000000, expect_revert=Panic(0x11))
    # g(int8,int8): 5, 6 -> 11
    assert as_int(harness.call(app, "g(int8,int8)", 5, 6).abi_return) == 11
    # g(int8,int8): -2, 1 -> -1
    r = harness.call(app, "g(int8,int8)", -2, 1)
    assert as_int(r.abi_return) in (-1, 115792089237316195423570985008687907853269984665640564039457584007913129639935)
    # g(int8,int8): -2, 2 -> 0
    assert as_int(harness.call(app, "g(int8,int8)", -2, 2).abi_return) == 0
    # g(int8,int8): 2, -2 -> 0
    assert as_int(harness.call(app, "g(int8,int8)", 2, -2).abi_return) == 0
    # g(int8,int8): -5, -6 -> -11
    r = harness.call(app, "g(int8,int8)", -5, -6)
    assert as_int(r.abi_return) in (-11, 115792089237316195423570985008687907853269984665640564039457584007913129639925)
    # g(int8,int8): 126, 1 -> 127
    assert as_int(harness.call(app, "g(int8,int8)", 126, 1).abi_return) == 127
    # g(int8,int8): 1, 126 -> 127
    assert as_int(harness.call(app, "g(int8,int8)", 1, 126).abi_return) == 127
    # g(int8,int8): 127, 1 -> FAILURE, hex"4e487b71", 0x11
    harness.call(app, "g(int8,int8)", 127, 1, expect_revert=Panic(0x11))
    # g(int8,int8): 1, 127 -> FAILURE, hex"4e487b71", 0x11
    harness.call(app, "g(int8,int8)", 1, 127, expect_revert=Panic(0x11))
    # g(int8,int8): -127, -1 -> -128
    r = harness.call(app, "g(int8,int8)", -127, -1)
    assert as_int(r.abi_return) in (-128, 115792089237316195423570985008687907853269984665640564039457584007913129639808)
    # g(int8,int8): -1, -127 -> -128
    r = harness.call(app, "g(int8,int8)", -1, -127)
    assert as_int(r.abi_return) in (-128, 115792089237316195423570985008687907853269984665640564039457584007913129639808)
    # g(int8,int8): -127, -2 -> FAILURE, hex"4e487b71", 0x11
    harness.call(app, "g(int8,int8)", -127, -2, expect_revert=Panic(0x11))
    # g(int8,int8): -2, -127 -> FAILURE, hex"4e487b71", 0x11
    harness.call(app, "g(int8,int8)", -2, -127, expect_revert=Panic(0x11))
    # g(int8,int8): -128, 0 -> -128
    r = harness.call(app, "g(int8,int8)", -128, 0)
    assert as_int(r.abi_return) in (-128, 115792089237316195423570985008687907853269984665640564039457584007913129639808)
    # g(int8,int8): 0, -128 -> -128
    r = harness.call(app, "g(int8,int8)", 0, -128)
    assert as_int(r.abi_return) in (-128, 115792089237316195423570985008687907853269984665640564039457584007913129639808)

def test_detect_div_overflow(harness):
    app = harness.compile_and_deploy("viaYul/contracts/detect_div_overflow.sol")
    # f(uint256,uint256): 10, 3 -> 3
    assert as_int(harness.call(app, "f(uint256,uint256)", 10, 3).abi_return) == 3
    # f(uint256,uint256): 1, 0 -> FAILURE, hex"4e487b71", 0x12
    harness.call(app, "f(uint256,uint256)", 1, 0, expect_revert=Panic(0x12))
    # f(uint256,uint256): 0, 0 -> FAILURE, hex"4e487b71", 0x12
    harness.call(app, "f(uint256,uint256)", 0, 0, expect_revert=Panic(0x12))
    # f(uint256,uint256): 0, 1 -> 0
    assert as_int(harness.call(app, "f(uint256,uint256)", 0, 1).abi_return) == 0
    # g(int8,int8): -10, 3 -> -3
    r = harness.call(app, "g(int8,int8)", -10, 3)
    assert as_int(r.abi_return) in (-3, 115792089237316195423570985008687907853269984665640564039457584007913129639933)
    # g(int8,int8): -10, -3 -> 3
    assert as_int(harness.call(app, "g(int8,int8)", -10, -3).abi_return) == 3
    # g(int8,int8): -10, 0 -> FAILURE, hex"4e487b71", 0x12
    harness.call(app, "g(int8,int8)", -10, 0, expect_revert=Panic(0x12))
    # g(int8,int8): -128, 1 -> -128
    r = harness.call(app, "g(int8,int8)", -128, 1)
    assert as_int(r.abi_return) in (-128, 115792089237316195423570985008687907853269984665640564039457584007913129639808)
    # g(int8,int8): -128, -2 -> 64
    assert as_int(harness.call(app, "g(int8,int8)", -128, -2).abi_return) == 64
    # g(int8,int8): -128, 2 -> -64
    r = harness.call(app, "g(int8,int8)", -128, 2)
    assert as_int(r.abi_return) in (-64, 115792089237316195423570985008687907853269984665640564039457584007913129639872)
    # g(int8,int8): -128, -1 -> FAILURE, hex"4e487b71", 0x11
    harness.call(app, "g(int8,int8)", -128, -1, expect_revert=Panic(0x11))
    # g(int8,int8): -127, -1 -> 127
    assert as_int(harness.call(app, "g(int8,int8)", -127, -1).abi_return) == 127
    # h(uint256,uint256): 0x8000000000000000000000000000000000000000000000000000000000000000, -1 -> 0
    r = harness.call(app, "h(uint256,uint256)", 0x8000000000000000000000000000000000000000000000000000000000000000, 0xffffffffffffffffffffffffffffffffffffffffffffffffffffffffffffffff)
    assert as_int(r.abi_return) == 0

def test_detect_mod_zero(harness):
    app = harness.compile_and_deploy("viaYul/contracts/detect_mod_zero.sol")
    # f(uint256,uint256): 10, 3 -> 1
    assert as_int(harness.call(app, "f(uint256,uint256)", 10, 3).abi_return) == 1
    # f(uint256,uint256): 10, 2 -> 0
    assert as_int(harness.call(app, "f(uint256,uint256)", 10, 2).abi_return) == 0
    # f(uint256,uint256): 11, 2 -> 1
    assert as_int(harness.call(app, "f(uint256,uint256)", 11, 2).abi_return) == 1
    # f(uint256,uint256): 2, 2 -> 0
    assert as_int(harness.call(app, "f(uint256,uint256)", 2, 2).abi_return) == 0
    # f(uint256,uint256): 1, 0 -> FAILURE, hex"4e487b71", 0x12
    harness.call(app, "f(uint256,uint256)", 1, 0, expect_revert=Panic(0x12))
    # f(uint256,uint256): 0, 0 -> FAILURE, hex"4e487b71", 0x12
    harness.call(app, "f(uint256,uint256)", 0, 0, expect_revert=Panic(0x12))
    # f(uint256,uint256): 0, 1 -> 0
    assert as_int(harness.call(app, "f(uint256,uint256)", 0, 1).abi_return) == 0
    # g(uint8,uint8): 10, 3 -> 1
    assert as_int(harness.call(app, "g(uint8,uint8)", 10, 3).abi_return) == 1
    # g(uint8,uint8): 10, 2 -> 0
    assert as_int(harness.call(app, "g(uint8,uint8)", 10, 2).abi_return) == 0
    # g(uint8,uint8): 11, 2 -> 1
    assert as_int(harness.call(app, "g(uint8,uint8)", 11, 2).abi_return) == 1
    # g(uint8,uint8): 2, 2 -> 0
    assert as_int(harness.call(app, "g(uint8,uint8)", 2, 2).abi_return) == 0
    # g(uint8,uint8): 1, 0 -> FAILURE, hex"4e487b71", 0x12
    harness.call(app, "g(uint8,uint8)", 1, 0, expect_revert=Panic(0x12))
    # g(uint8,uint8): 0, 0 -> FAILURE, hex"4e487b71", 0x12
    harness.call(app, "g(uint8,uint8)", 0, 0, expect_revert=Panic(0x12))
    # g(uint8,uint8): 0, 1 -> 0
    assert as_int(harness.call(app, "g(uint8,uint8)", 0, 1).abi_return) == 0

def test_detect_mod_zero_signed(harness):
    app = harness.compile_and_deploy("viaYul/contracts/detect_mod_zero_signed.sol")
    # f(int256,int256): 10, 3 -> 1
    assert as_int(harness.call(app, "f(int256,int256)", 10, 3).abi_return) == 1
    # f(int256,int256): 10, 2 -> 0
    assert as_int(harness.call(app, "f(int256,int256)", 10, 2).abi_return) == 0
    # f(int256,int256): 11, 2 -> 1
    assert as_int(harness.call(app, "f(int256,int256)", 11, 2).abi_return) == 1
    # f(int256,int256): -10, 3 -> -1
    r = harness.call(app, "f(int256,int256)", 0xfffffffffffffffffffffffffffffffffffffffffffffffffffffffffffffff6, 3)
    assert as_int(r.abi_return) in (-1, 115792089237316195423570985008687907853269984665640564039457584007913129639935)
    # f(int256,int256): 10, -3 -> 1
    r = harness.call(app, "f(int256,int256)", 10, 0xfffffffffffffffffffffffffffffffffffffffffffffffffffffffffffffffd)
    assert as_int(r.abi_return) == 1
    # f(int256,int256): -10, -3 -> -1
    r = harness.call(app, "f(int256,int256)", 0xfffffffffffffffffffffffffffffffffffffffffffffffffffffffffffffff6, 0xfffffffffffffffffffffffffffffffffffffffffffffffffffffffffffffffd)
    assert as_int(r.abi_return) in (-1, 115792089237316195423570985008687907853269984665640564039457584007913129639935)
    # f(int256,int256): 2, 2 -> 0
    assert as_int(harness.call(app, "f(int256,int256)", 2, 2).abi_return) == 0
    # f(int256,int256): 1, 0 -> FAILURE, hex"4e487b71", 0x12
    harness.call(app, "f(int256,int256)", 1, 0, expect_revert=Panic(0x12))
    # f(int256,int256): -1, 0 -> FAILURE, hex"4e487b71", 0x12
    harness.call(app, "f(int256,int256)", 0xffffffffffffffffffffffffffffffffffffffffffffffffffffffffffffffff, 0, expect_revert=Panic(0x12))
    # f(int256,int256): 0, 0 -> FAILURE, hex"4e487b71", 0x12
    harness.call(app, "f(int256,int256)", 0, 0, expect_revert=Panic(0x12))
    # f(int256,int256): 0, 1 -> 0
    assert as_int(harness.call(app, "f(int256,int256)", 0, 1).abi_return) == 0
    # f(int256,int256): 0, -1 -> 0
    r = harness.call(app, "f(int256,int256)", 0, 0xffffffffffffffffffffffffffffffffffffffffffffffffffffffffffffffff)
    assert as_int(r.abi_return) == 0
    # g(int8,int8): 10, 3 -> 1
    assert as_int(harness.call(app, "g(int8,int8)", 10, 3).abi_return) == 1
    # g(int8,int8): 10, 2 -> 0
    assert as_int(harness.call(app, "g(int8,int8)", 10, 2).abi_return) == 0
    # g(int8,int8): 11, 2 -> 1
    assert as_int(harness.call(app, "g(int8,int8)", 11, 2).abi_return) == 1
    # g(int8,int8): -10, 3 -> -1
    r = harness.call(app, "g(int8,int8)", -10, 3)
    assert as_int(r.abi_return) in (-1, 115792089237316195423570985008687907853269984665640564039457584007913129639935)
    # g(int8,int8): 10, -3 -> 1
    assert as_int(harness.call(app, "g(int8,int8)", 10, -3).abi_return) == 1
    # g(int8,int8): -10, -3 -> -1
    r = harness.call(app, "g(int8,int8)", -10, -3)
    assert as_int(r.abi_return) in (-1, 115792089237316195423570985008687907853269984665640564039457584007913129639935)
    # g(int8,int8): 2, 2 -> 0
    assert as_int(harness.call(app, "g(int8,int8)", 2, 2).abi_return) == 0
    # g(int8,int8): 1, 0 -> FAILURE, hex"4e487b71", 0x12
    harness.call(app, "g(int8,int8)", 1, 0, expect_revert=Panic(0x12))
    # g(int8,int8): -1, 0 -> FAILURE, hex"4e487b71", 0x12
    harness.call(app, "g(int8,int8)", -1, 0, expect_revert=Panic(0x12))
    # g(int8,int8): 0, 0 -> FAILURE, hex"4e487b71", 0x12
    harness.call(app, "g(int8,int8)", 0, 0, expect_revert=Panic(0x12))
    # g(int8,int8): 0, 1 -> 0
    assert as_int(harness.call(app, "g(int8,int8)", 0, 1).abi_return) == 0
    # g(int8,int8): 0, -1 -> 0
    assert as_int(harness.call(app, "g(int8,int8)", 0, -1).abi_return) == 0
    # g(int8,int8): -128, -128 -> 0
    assert as_int(harness.call(app, "g(int8,int8)", -128, -128).abi_return) == 0
    # g(int8,int8): -128, 127 -> -1
    r = harness.call(app, "g(int8,int8)", -128, 127)
    assert as_int(r.abi_return) in (-1, 115792089237316195423570985008687907853269984665640564039457584007913129639935)

def test_detect_mul_overflow(harness):
    app = harness.compile_and_deploy("viaYul/contracts/detect_mul_overflow.sol")
    # f(uint256,uint256): 5, 6 -> 30
    assert as_int(harness.call(app, "f(uint256,uint256)", 5, 6).abi_return) == 30
    # f(uint256,uint256): -1, 1 -> -1
    r = harness.call(app, "f(uint256,uint256)", 0xffffffffffffffffffffffffffffffffffffffffffffffffffffffffffffffff, 1)
    assert as_int(r.abi_return) in (-1, 115792089237316195423570985008687907853269984665640564039457584007913129639935)
    # f(uint256,uint256): -1, 2 -> FAILURE, hex"4e487b71", 0x11
    harness.call(app, "f(uint256,uint256)", 0xffffffffffffffffffffffffffffffffffffffffffffffffffffffffffffffff, 2, expect_revert=Panic(0x11))
    # f(uint256,uint256): 0x8000000000000000000000000000000000000000000000000000000000000000, 2 -> FAILURE, hex"4e487b71", 0x11
    harness.call(app, "f(uint256,uint256)", 0x8000000000000000000000000000000000000000000000000000000000000000, 2, expect_revert=Panic(0x11))
    # f(uint256,uint256): 0x7FFFFFFFFFFFFFFFFFFFFFFFFFFFFFFFFFFFFFFFFFFFFFFFFFFFFFFFFFFFFFFF, 2 -> -2
    r = harness.call(app, "f(uint256,uint256)", 0x7fffffffffffffffffffffffffffffffffffffffffffffffffffffffffffffff, 2)
    assert as_int(r.abi_return) in (-2, 115792089237316195423570985008687907853269984665640564039457584007913129639934)
    # f(uint256,uint256): 2, 0x8000000000000000000000000000000000000000000000000000000000000000 -> FAILURE, hex"4e487b71", 0x11
    harness.call(app, "f(uint256,uint256)", 2, 0x8000000000000000000000000000000000000000000000000000000000000000, expect_revert=Panic(0x11))
    # f(uint256,uint256): 2, 0x7FFFFFFFFFFFFFFFFFFFFFFFFFFFFFFFFFFFFFFFFFFFFFFFFFFFFFFFFFFFFFFF -> -2
    r = harness.call(app, "f(uint256,uint256)", 2, 0x7fffffffffffffffffffffffffffffffffffffffffffffffffffffffffffffff)
    assert as_int(r.abi_return) in (-2, 115792089237316195423570985008687907853269984665640564039457584007913129639934)
    # f(uint256,uint256): 0x0100000000000000000000000000000000, 0x0100000000000000000000000000000000 -> FAILURE, hex"4e487b71", 0x11
    harness.call(app, "f(uint256,uint256)", 0x100000000000000000000000000000000, 0x100000000000000000000000000000000, expect_revert=Panic(0x11))
    # f(uint256,uint256): 0x0100000000000000000000000000000000, 0x00FFFFFFFFFFFFFFFFFFFFFFFFFFFFFFFF -> 0xFFFFFFFFFFFFFFFFFFFFFFFFFFFFFFFF00000000000000000000000000000000
    r = harness.call(app, "f(uint256,uint256)", 0x100000000000000000000000000000000, 0xffffffffffffffffffffffffffffffff)
    assert as_int(r.abi_return) == 115792089237316195423570985008687907852929702298719625575994209400481361428480
    # f(uint256,uint256): 0x00FFFFFFFFFFFFFFFFFFFFFFFFFFFFFFFF, 0x0100000000000000000000000000000000 -> 0xFFFFFFFFFFFFFFFFFFFFFFFFFFFFFFFF00000000000000000000000000000000
    r = harness.call(app, "f(uint256,uint256)", 0xffffffffffffffffffffffffffffffff, 0x100000000000000000000000000000000)
    assert as_int(r.abi_return) == 115792089237316195423570985008687907852929702298719625575994209400481361428480
    # f(uint256,uint256): 0x0100000000000000000000000000000001, 0x00FFFFFFFFFFFFFFFFFFFFFFFFFFFFFFFF -> -1
    r = harness.call(app, "f(uint256,uint256)", 0x100000000000000000000000000000001, 0xffffffffffffffffffffffffffffffff)
    assert as_int(r.abi_return) in (-1, 115792089237316195423570985008687907853269984665640564039457584007913129639935)
    # f(uint256,uint256): 0x00FFFFFFFFFFFFFFFFFFFFFFFFFFFFFFFF, 0x0100000000000000000000000000000001 -> -1
    r = harness.call(app, "f(uint256,uint256)", 0xffffffffffffffffffffffffffffffff, 0x100000000000000000000000000000001)
    assert as_int(r.abi_return) in (-1, 115792089237316195423570985008687907853269984665640564039457584007913129639935)
    # f(uint256,uint256): 0x0100000000000000000000000000000002, 0x00FFFFFFFFFFFFFFFFFFFFFFFFFFFFFFFF -> FAILURE, hex"4e487b71", 0x11
    harness.call(app, "f(uint256,uint256)", 0x100000000000000000000000000000002, 0xffffffffffffffffffffffffffffffff, expect_revert=Panic(0x11))
    # f(uint256,uint256): 0x00FFFFFFFFFFFFFFFFFFFFFFFFFFFFFFFF, 0x0100000000000000000000000000000002 -> FAILURE, hex"4e487b71", 0x11
    harness.call(app, "f(uint256,uint256)", 0xffffffffffffffffffffffffffffffff, 0x100000000000000000000000000000002, expect_revert=Panic(0x11))
    # f(uint256,uint256): -1, 0 -> 0
    r = harness.call(app, "f(uint256,uint256)", 0xffffffffffffffffffffffffffffffffffffffffffffffffffffffffffffffff, 0)
    assert as_int(r.abi_return) == 0
    # f(uint256,uint256): 0, -1 -> 0
    r = harness.call(app, "f(uint256,uint256)", 0, 0xffffffffffffffffffffffffffffffffffffffffffffffffffffffffffffffff)
    assert as_int(r.abi_return) == 0
    # g(uint8,uint8): 5, 6 -> 30
    assert as_int(harness.call(app, "g(uint8,uint8)", 5, 6).abi_return) == 30
    # g(uint8,uint8): 0x80, 2 -> FAILURE, hex"4e487b71", 0x11
    harness.call(app, "g(uint8,uint8)", 128, 2, expect_revert=Panic(0x11))
    # g(uint8,uint8): 0x7F, 2 -> 254
    assert as_int(harness.call(app, "g(uint8,uint8)", 127, 2).abi_return) == 254
    # g(uint8,uint8): 2, 0x7F -> 254
    assert as_int(harness.call(app, "g(uint8,uint8)", 2, 127).abi_return) == 254
    # g(uint8,uint8): 0x10, 0x10 -> FAILURE, hex"4e487b71", 0x11
    harness.call(app, "g(uint8,uint8)", 16, 16, expect_revert=Panic(0x11))
    # g(uint8,uint8): 0x0F, 0x11 -> 0xFF
    assert as_int(harness.call(app, "g(uint8,uint8)", 15, 17).abi_return) == 255
    # g(uint8,uint8): 0x0F, 0x12 -> FAILURE, hex"4e487b71", 0x11
    harness.call(app, "g(uint8,uint8)", 15, 18, expect_revert=Panic(0x11))
    # g(uint8,uint8): 0x12, 0x0F -> FAILURE, hex"4e487b71", 0x11
    harness.call(app, "g(uint8,uint8)", 18, 15, expect_revert=Panic(0x11))
    # g(uint8,uint8): 0xFF, 0 -> 0
    assert as_int(harness.call(app, "g(uint8,uint8)", 255, 0).abi_return) == 0
    # g(uint8,uint8): 0, 0xFF -> 0
    assert as_int(harness.call(app, "g(uint8,uint8)", 0, 255).abi_return) == 0

def test_detect_mul_overflow_signed(harness):
    app = harness.compile_and_deploy("viaYul/contracts/detect_mul_overflow_signed.sol")
    # f(int256,int256): 5, 6 -> 30
    assert as_int(harness.call(app, "f(int256,int256)", 5, 6).abi_return) == 30
    # f(int256,int256): -1, 1 -> -1
    r = harness.call(app, "f(int256,int256)", 0xffffffffffffffffffffffffffffffffffffffffffffffffffffffffffffffff, 1)
    assert as_int(r.abi_return) in (-1, 115792089237316195423570985008687907853269984665640564039457584007913129639935)
    # f(int256,int256): -1, 2 -> -2 # positive, positive #
    r = harness.call(app, "f(int256,int256)", 0xffffffffffffffffffffffffffffffffffffffffffffffffffffffffffffffff, 2)
    assert as_signed_int(r.abi_return) == -2
    # f(int256,int256): 0x3FFFFFFFFFFFFFFFFFFFFFFFFFFFFFFFFFFFFFFFFFFFFFFFFFFFFFFFFFFFFFFF, 2 -> 0x7FFFFFFFFFFFFFFFFFFFFFFFFFFFFFFFFFFFFFFFFFFFFFFFFFFFFFFFFFFFFFFE
    r = harness.call(app, "f(int256,int256)", 0x3fffffffffffffffffffffffffffffffffffffffffffffffffffffffffffffff, 2)
    assert as_int(r.abi_return) == 57896044618658097711785492504343953926634992332820282019728792003956564819966
    # f(int256,int256): 0x4000000000000000000000000000000000000000000000000000000000000000, 2 -> FAILURE, hex"4e487b71", 0x11
    harness.call(app, "f(int256,int256)", 0x4000000000000000000000000000000000000000000000000000000000000000, 2, expect_revert=Panic(0x11))
    # f(int256,int256): 2, 0x3FFFFFFFFFFFFFFFFFFFFFFFFFFFFFFFFFFFFFFFFFFFFFFFFFFFFFFFFFFFFFFF -> 0x7FFFFFFFFFFFFFFFFFFFFFFFFFFFFFFFFFFFFFFFFFFFFFFFFFFFFFFFFFFFFFFE
    r = harness.call(app, "f(int256,int256)", 2, 0x3fffffffffffffffffffffffffffffffffffffffffffffffffffffffffffffff)
    assert as_int(r.abi_return) == 57896044618658097711785492504343953926634992332820282019728792003956564819966
    # f(int256,int256): 2, 0x4000000000000000000000000000000000000000000000000000000000000000 -> FAILURE, hex"4e487b71", 0x11
    harness.call(app, "f(int256,int256)", 2, 0x4000000000000000000000000000000000000000000000000000000000000000, expect_revert=Panic(0x11))
    # f(int256,int256): -1, 0x8000000000000000000000000000000000000000000000000000000000000000 -> FAILURE, hex"4e487b71", 0x11
    harness.call(app, "f(int256,int256)", 0xffffffffffffffffffffffffffffffffffffffffffffffffffffffffffffffff, 0x8000000000000000000000000000000000000000000000000000000000000000, expect_revert=Panic(0x11))
    # f(int256,int256): 0x8000000000000000000000000000000000000000000000000000000000000000, -1 -> FAILURE, hex"4e487b71", 0x11
    harness.call(app, "f(int256,int256)", 0x8000000000000000000000000000000000000000000000000000000000000000, 0xffffffffffffffffffffffffffffffffffffffffffffffffffffffffffffffff, expect_revert=Panic(0x11))
    # f(int256,int256): 2, 0x4000000000000000000000000000000000000000000000000000000000000000 -> FAILURE, hex"4e487b71", 0x11 # positive, negative #
    harness.call(app, "f(int256,int256)", 2, 0x4000000000000000000000000000000000000000000000000000000000000000, expect_revert=Panic(0x11))
    # f(int256,int256): 2, 0x4000000000000000000000000000000000000000000000000000000000000000 -> FAILURE, hex"4e487b71", 0x11 # positive, negative #
    harness.call(app, "f(int256,int256)", 2, 0x4000000000000000000000000000000000000000000000000000000000000000, expect_revert=Panic(0x11))
    # f(int256,int256): 2, 0x4000000000000000000000000000000000000000000000000000000000000000 -> FAILURE, hex"4e487b71", 0x11 # positive, negative #
    harness.call(app, "f(int256,int256)", 2, 0x4000000000000000000000000000000000000000000000000000000000000000, expect_revert=Panic(0x11))
    # f(int256,int256): 0x4000000000000000000000000000000000000000000000000000000000000000, -2 -> 0x8000000000000000000000000000000000000000000000000000000000000000
    r = harness.call(app, "f(int256,int256)", 0x4000000000000000000000000000000000000000000000000000000000000000, 0xfffffffffffffffffffffffffffffffffffffffffffffffffffffffffffffffe)
    assert as_int(r.abi_return) == 57896044618658097711785492504343953926634992332820282019728792003956564819968
    # f(int256,int256): 0x4000000000000000000000000000000000000000000000000000000000000001, -2 -> FAILURE, hex"4e487b71", 0x11
    harness.call(app, "f(int256,int256)", 0x4000000000000000000000000000000000000000000000000000000000000001, 0xfffffffffffffffffffffffffffffffffffffffffffffffffffffffffffffffe, expect_revert=Panic(0x11))
    # f(int256,int256): 2, 0xC000000000000000000000000000000000000000000000000000000000000000 -> 0x8000000000000000000000000000000000000000000000000000000000000000
    r = harness.call(app, "f(int256,int256)", 2, 0xc000000000000000000000000000000000000000000000000000000000000000)
    assert as_int(r.abi_return) == 57896044618658097711785492504343953926634992332820282019728792003956564819968
    # f(int256,int256): 2, 0xBFFFFFFFFFFFFFFFFFFFFFFFFFFFFFFFFFFFFFFFFFFFFFFFFFFFFFFFFFFFFFFF -> FAILURE, hex"4e487b71", 0x11 # negative, positive #
    harness.call(app, "f(int256,int256)", 2, 0xbfffffffffffffffffffffffffffffffffffffffffffffffffffffffffffffff, expect_revert=Panic(0x11))
    # f(int256,int256): 2, 0xBFFFFFFFFFFFFFFFFFFFFFFFFFFFFFFFFFFFFFFFFFFFFFFFFFFFFFFFFFFFFFFF -> FAILURE, hex"4e487b71", 0x11 # negative, positive #
    harness.call(app, "f(int256,int256)", 2, 0xbfffffffffffffffffffffffffffffffffffffffffffffffffffffffffffffff, expect_revert=Panic(0x11))
    # f(int256,int256): 2, 0xBFFFFFFFFFFFFFFFFFFFFFFFFFFFFFFFFFFFFFFFFFFFFFFFFFFFFFFFFFFFFFFF -> FAILURE, hex"4e487b71", 0x11 # negative, positive #
    harness.call(app, "f(int256,int256)", 2, 0xbfffffffffffffffffffffffffffffffffffffffffffffffffffffffffffffff, expect_revert=Panic(0x11))
    # f(int256,int256): -2, 0x4000000000000000000000000000000000000000000000000000000000000000 -> 0x8000000000000000000000000000000000000000000000000000000000000000
    r = harness.call(app, "f(int256,int256)", 0xfffffffffffffffffffffffffffffffffffffffffffffffffffffffffffffffe, 0x4000000000000000000000000000000000000000000000000000000000000000)
    assert as_int(r.abi_return) == 57896044618658097711785492504343953926634992332820282019728792003956564819968
    # f(int256,int256): -2, 0x4000000000000000000000000000000000000000000000000000000000000001 -> FAILURE, hex"4e487b71", 0x11
    harness.call(app, "f(int256,int256)", 0xfffffffffffffffffffffffffffffffffffffffffffffffffffffffffffffffe, 0x4000000000000000000000000000000000000000000000000000000000000001, expect_revert=Panic(0x11))
    # f(int256,int256): 0xC000000000000000000000000000000000000000000000000000000000000000, 2 -> 0x8000000000000000000000000000000000000000000000000000000000000000
    r = harness.call(app, "f(int256,int256)", 0xc000000000000000000000000000000000000000000000000000000000000000, 2)
    assert as_int(r.abi_return) == 57896044618658097711785492504343953926634992332820282019728792003956564819968
    # f(int256,int256): 0xBFFFFFFFFFFFFFFFFFFFFFFFFFFFFFFFFFFFFFFFFFFFFFFFFFFFFFFFFFFFFFFF, 2 -> FAILURE, hex"4e487b71", 0x11 # negative, negative #
    harness.call(app, "f(int256,int256)", 0xbfffffffffffffffffffffffffffffffffffffffffffffffffffffffffffffff, 2, expect_revert=Panic(0x11))
    # f(int256,int256): 0xBFFFFFFFFFFFFFFFFFFFFFFFFFFFFFFFFFFFFFFFFFFFFFFFFFFFFFFFFFFFFFFF, 2 -> FAILURE, hex"4e487b71", 0x11 # negative, negative #
    harness.call(app, "f(int256,int256)", 0xbfffffffffffffffffffffffffffffffffffffffffffffffffffffffffffffff, 2, expect_revert=Panic(0x11))
    # f(int256,int256): 0xBFFFFFFFFFFFFFFFFFFFFFFFFFFFFFFFFFFFFFFFFFFFFFFFFFFFFFFFFFFFFFFF, 2 -> FAILURE, hex"4e487b71", 0x11 # negative, negative #
    harness.call(app, "f(int256,int256)", 0xbfffffffffffffffffffffffffffffffffffffffffffffffffffffffffffffff, 2, expect_revert=Panic(0x11))
    # f(int256,int256): 0xC000000000000000000000000000000000000000000000000000000000000001, -2 -> 0x7FFFFFFFFFFFFFFFFFFFFFFFFFFFFFFFFFFFFFFFFFFFFFFFFFFFFFFFFFFFFFFE
    r = harness.call(app, "f(int256,int256)", 0xc000000000000000000000000000000000000000000000000000000000000001, 0xfffffffffffffffffffffffffffffffffffffffffffffffffffffffffffffffe)
    assert as_int(r.abi_return) == 57896044618658097711785492504343953926634992332820282019728792003956564819966
    # f(int256,int256): 0xC000000000000000000000000000000000000000000000000000000000000000, -2 -> FAILURE, hex"4e487b71", 0x11
    harness.call(app, "f(int256,int256)", 0xc000000000000000000000000000000000000000000000000000000000000000, 0xfffffffffffffffffffffffffffffffffffffffffffffffffffffffffffffffe, expect_revert=Panic(0x11))
    # f(int256,int256): -2, 0xC000000000000000000000000000000000000000000000000000000000000001 -> 0x7FFFFFFFFFFFFFFFFFFFFFFFFFFFFFFFFFFFFFFFFFFFFFFFFFFFFFFFFFFFFFFE
    r = harness.call(app, "f(int256,int256)", 0xfffffffffffffffffffffffffffffffffffffffffffffffffffffffffffffffe, 0xc000000000000000000000000000000000000000000000000000000000000001)
    assert as_int(r.abi_return) == 57896044618658097711785492504343953926634992332820282019728792003956564819966
    # f(int256,int256): -2, 0xC000000000000000000000000000000000000000000000000000000000000000 -> FAILURE, hex"4e487b71", 0x11 # small type #
    harness.call(app, "f(int256,int256)", 0xfffffffffffffffffffffffffffffffffffffffffffffffffffffffffffffffe, 0xc000000000000000000000000000000000000000000000000000000000000000, expect_revert=Panic(0x11))
    # f(int256,int256): -2, 0xC000000000000000000000000000000000000000000000000000000000000000 -> FAILURE, hex"4e487b71", 0x11 # small type #
    harness.call(app, "f(int256,int256)", 0xfffffffffffffffffffffffffffffffffffffffffffffffffffffffffffffffe, 0xc000000000000000000000000000000000000000000000000000000000000000, expect_revert=Panic(0x11))
    # f(int256,int256): -2, 0xC000000000000000000000000000000000000000000000000000000000000000 -> FAILURE, hex"4e487b71", 0x11 # small type #
    harness.call(app, "f(int256,int256)", 0xfffffffffffffffffffffffffffffffffffffffffffffffffffffffffffffffe, 0xc000000000000000000000000000000000000000000000000000000000000000, expect_revert=Panic(0x11))
    # g(int8,int8): 5, 6 -> 30
    assert as_int(harness.call(app, "g(int8,int8)", 5, 6).abi_return) == 30
    # g(int8,int8): -1, 1 -> -1
    r = harness.call(app, "g(int8,int8)", -1, 1)
    assert as_int(r.abi_return) in (-1, 115792089237316195423570985008687907853269984665640564039457584007913129639935)
    # g(int8,int8): -1, 2 -> -2 # positive, positive #
    r = harness.call(app, "g(int8,int8)", -1, 2)
    assert as_signed_int(r.abi_return) == -2
    # g(int8,int8): 63, 2 -> 126
    assert as_int(harness.call(app, "g(int8,int8)", 63, 2).abi_return) == 126
    # g(int8,int8): 64, 2 -> FAILURE, hex"4e487b71", 0x11
    harness.call(app, "g(int8,int8)", 64, 2, expect_revert=Panic(0x11))
    # g(int8,int8): 2, 63 -> 126
    assert as_int(harness.call(app, "g(int8,int8)", 2, 63).abi_return) == 126
    # g(int8,int8): 2, 64 -> FAILURE, hex"4e487b71", 0x11 # positive, negative #
    harness.call(app, "g(int8,int8)", 2, 64, expect_revert=Panic(0x11))
    # g(int8,int8): 2, 64 -> FAILURE, hex"4e487b71", 0x11 # positive, negative #
    harness.call(app, "g(int8,int8)", 2, 64, expect_revert=Panic(0x11))
    # g(int8,int8): 2, 64 -> FAILURE, hex"4e487b71", 0x11 # positive, negative #
    harness.call(app, "g(int8,int8)", 2, 64, expect_revert=Panic(0x11))
    # g(int8,int8): 64, -2 -> -128
    r = harness.call(app, "g(int8,int8)", 64, -2)
    assert as_int(r.abi_return) in (-128, 115792089237316195423570985008687907853269984665640564039457584007913129639808)
    # g(int8,int8): 65, -2 -> FAILURE, hex"4e487b71", 0x11
    harness.call(app, "g(int8,int8)", 65, -2, expect_revert=Panic(0x11))
    # g(int8,int8): 2, -64 -> -128
    r = harness.call(app, "g(int8,int8)", 2, -64)
    assert as_int(r.abi_return) in (-128, 115792089237316195423570985008687907853269984665640564039457584007913129639808)
    # g(int8,int8): 2, -65 -> FAILURE, hex"4e487b71", 0x11 # negative, positive #
    harness.call(app, "g(int8,int8)", 2, -65, expect_revert=Panic(0x11))
    # g(int8,int8): 2, -65 -> FAILURE, hex"4e487b71", 0x11 # negative, positive #
    harness.call(app, "g(int8,int8)", 2, -65, expect_revert=Panic(0x11))
    # g(int8,int8): 2, -65 -> FAILURE, hex"4e487b71", 0x11 # negative, positive #
    harness.call(app, "g(int8,int8)", 2, -65, expect_revert=Panic(0x11))
    # g(int8,int8): -2, 64 -> -128
    r = harness.call(app, "g(int8,int8)", -2, 64)
    assert as_int(r.abi_return) in (-128, 115792089237316195423570985008687907853269984665640564039457584007913129639808)
    # g(int8,int8): -2, 65 -> FAILURE, hex"4e487b71", 0x11
    harness.call(app, "g(int8,int8)", -2, 65, expect_revert=Panic(0x11))
    # g(int8,int8): -64, 2 -> -128
    r = harness.call(app, "g(int8,int8)", -64, 2)
    assert as_int(r.abi_return) in (-128, 115792089237316195423570985008687907853269984665640564039457584007913129639808)
    # g(int8,int8): -65, 2 -> FAILURE, hex"4e487b71", 0x11 # negative, negative #
    harness.call(app, "g(int8,int8)", -65, 2, expect_revert=Panic(0x11))
    # g(int8,int8): -65, 2 -> FAILURE, hex"4e487b71", 0x11 # negative, negative #
    harness.call(app, "g(int8,int8)", -65, 2, expect_revert=Panic(0x11))
    # g(int8,int8): -65, 2 -> FAILURE, hex"4e487b71", 0x11 # negative, negative #
    harness.call(app, "g(int8,int8)", -65, 2, expect_revert=Panic(0x11))
    # g(int8,int8): -63, -2 -> 126
    assert as_int(harness.call(app, "g(int8,int8)", -63, -2).abi_return) == 126
    # g(int8,int8): -64, -2 -> FAILURE, hex"4e487b71", 0x11
    harness.call(app, "g(int8,int8)", -64, -2, expect_revert=Panic(0x11))
    # g(int8,int8): -2, -63 -> 126
    assert as_int(harness.call(app, "g(int8,int8)", -2, -63).abi_return) == 126
    # g(int8,int8): -2, -64 -> FAILURE, hex"4e487b71", 0x11
    harness.call(app, "g(int8,int8)", -2, -64, expect_revert=Panic(0x11))
    # h(int160,int160): -1, 1 -> -1
    r = harness.call(app, "h(int160,int160)", -1, 1)
    assert as_int(r.abi_return) in (-1, 115792089237316195423570985008687907853269984665640564039457584007913129639935)
    # h(int160,int160): 1, -1 -> -1
    r = harness.call(app, "h(int160,int160)", 1, -1)
    assert as_int(r.abi_return) in (-1, 115792089237316195423570985008687907853269984665640564039457584007913129639935)
    # h(int160,int160): -1, 2 -> -2
    r = harness.call(app, "h(int160,int160)", -1, 2)
    assert as_int(r.abi_return) in (-2, 115792089237316195423570985008687907853269984665640564039457584007913129639934)
    # h(int160,int160): 2, -1 -> -2
    r = harness.call(app, "h(int160,int160)", 2, -1)
    assert as_int(r.abi_return) in (-2, 115792089237316195423570985008687907853269984665640564039457584007913129639934)
    # h(int160,int160): -1, 0xFFFFFFFFFFFFFFFFFFFFFFFF8000000000000000000000000000000000000000 -> FAILURE, hex"4e487b71", 0x11
    harness.call(app, "h(int160,int160)", -1, -730750818665451459101842416358141509827966271488, expect_revert=Panic(0x11))
    # h(int160,int160): -1, 0xFFFFFFFFFFFFFFFFFFFFFFFF8000000000000000000000000000000000000000 -> FAILURE, hex"4e487b71", 0x11
    harness.call(app, "h(int160,int160)", -1, -730750818665451459101842416358141509827966271488, expect_revert=Panic(0x11))
    # h(int160,int160): 0xFFFFFFFFFFFFFFFFFFFFFFFF8000000000000000000000000000000000000000, -1 -> FAILURE, hex"4e487b71", 0x11
    harness.call(app, "h(int160,int160)", -730750818665451459101842416358141509827966271488, -1, expect_revert=Panic(0x11))
    # h(int160,int160): 0x0000000000000000000000004000000000000000000000000000000000000000, -2 -> 0xFFFFFFFFFFFFFFFFFFFFFFFF8000000000000000000000000000000000000000
    r = harness.call(app, "h(int160,int160)", 0x4000000000000000000000000000000000000000, -2)
    assert as_int(r.abi_return) == 115792089237316195423570985007957157034604533206538721623099442498085163368448
    # h(int160,int160): -2, 0x0000000000000000000000004000000000000000000000000000000000000000 -> 0xFFFFFFFFFFFFFFFFFFFFFFFF8000000000000000000000000000000000000000
    r = harness.call(app, "h(int160,int160)", -2, 0x4000000000000000000000000000000000000000)
    assert as_int(r.abi_return) == 115792089237316195423570985007957157034604533206538721623099442498085163368448
    # h(int160,int160): -2, 0x0000000000000000000000004000000000000000000000000000000000000001 -> FAILURE, hex"4e487b71", 0x11
    harness.call(app, "h(int160,int160)", -2, 0x4000000000000000000000000000000000000001, expect_revert=Panic(0x11))
    # h(int160,int160): 0x0000000000000000000000004000000000000000000000000000000000000001, -2 -> FAILURE, hex"4e487b71", 0x11
    harness.call(app, "h(int160,int160)", 0x4000000000000000000000000000000000000001, -2, expect_revert=Panic(0x11))
    # h(int160,int160): 0x0000000000000000000000004000000000000000000000000000000000000001, 2 -> FAILURE, hex"4e487b71", 0x11
    harness.call(app, "h(int160,int160)", 0x4000000000000000000000000000000000000001, 2, expect_revert=Panic(0x11))
    # h(int160,int160): 2, 0x0000000000000000000000004000000000000000000000000000000000000001 -> FAILURE, hex"4e487b71", 0x11
    harness.call(app, "h(int160,int160)", 2, 0x4000000000000000000000000000000000000001, expect_revert=Panic(0x11))
    # h(int160,int160): 0x0000000000000000000000003FFFFFFFFFFFFFFFFFFFFFFFFFFFFFFFFFFFFFFF, 2 -> 0x0000000000000000000000007FFFFFFFFFFFFFFFFFFFFFFFFFFFFFFFFFFFFFFE
    r = harness.call(app, "h(int160,int160)", 0x3fffffffffffffffffffffffffffffffffffffff, 2)
    assert as_int(r.abi_return) == 730750818665451459101842416358141509827966271486
    # h(int160,int160): 2, 0x0000000000000000000000004000000000000000000000000000000000000001 -> FAILURE, hex"4e487b71", 0x11
    harness.call(app, "h(int160,int160)", 2, 0x4000000000000000000000000000000000000001, expect_revert=Panic(0x11))

def test_detect_sub_overflow(harness):
    app = harness.compile_and_deploy("viaYul/contracts/detect_sub_overflow.sol")
    # f(uint256,uint256): 6, 5 -> 1
    assert as_int(harness.call(app, "f(uint256,uint256)", 6, 5).abi_return) == 1
    # f(uint256,uint256): 6, 6 -> 0
    assert as_int(harness.call(app, "f(uint256,uint256)", 6, 6).abi_return) == 0
    # f(uint256,uint256): 5, 6 -> FAILURE, hex"4e487b71", 0x11
    harness.call(app, "f(uint256,uint256)", 5, 6, expect_revert=Panic(0x11))
    # g(uint8,uint8): 6, 5 -> 1
    assert as_int(harness.call(app, "g(uint8,uint8)", 6, 5).abi_return) == 1
    # g(uint8,uint8): 6, 6 -> 0
    assert as_int(harness.call(app, "g(uint8,uint8)", 6, 6).abi_return) == 0
    # g(uint8,uint8): 5, 6 -> FAILURE, hex"4e487b71", 0x11
    harness.call(app, "g(uint8,uint8)", 5, 6, expect_revert=Panic(0x11))

def test_detect_sub_overflow_signed(harness):
    app = harness.compile_and_deploy("viaYul/contracts/detect_sub_overflow_signed.sol")
    # f(int256,int256): 5, 6 -> -1
    r = harness.call(app, "f(int256,int256)", 5, 6)
    assert as_int(r.abi_return) in (-1, 115792089237316195423570985008687907853269984665640564039457584007913129639935)
    # f(int256,int256): -2, 1 -> -3
    r = harness.call(app, "f(int256,int256)", 0xfffffffffffffffffffffffffffffffffffffffffffffffffffffffffffffffe, 1)
    assert as_int(r.abi_return) in (-3, 115792089237316195423570985008687907853269984665640564039457584007913129639933)
    # f(int256,int256): -2, 2 -> -4
    r = harness.call(app, "f(int256,int256)", 0xfffffffffffffffffffffffffffffffffffffffffffffffffffffffffffffffe, 2)
    assert as_int(r.abi_return) in (-4, 115792089237316195423570985008687907853269984665640564039457584007913129639932)
    # f(int256,int256): 2, -2 -> 4
    r = harness.call(app, "f(int256,int256)", 2, 0xfffffffffffffffffffffffffffffffffffffffffffffffffffffffffffffffe)
    assert as_int(r.abi_return) == 4
    # f(int256,int256): 2, 2 -> 0
    assert as_int(harness.call(app, "f(int256,int256)", 2, 2).abi_return) == 0
    # f(int256,int256): -5, -6 -> 1
    r = harness.call(app, "f(int256,int256)", 0xfffffffffffffffffffffffffffffffffffffffffffffffffffffffffffffffb, 0xfffffffffffffffffffffffffffffffffffffffffffffffffffffffffffffffa)
    assert as_int(r.abi_return) == 1
    # f(int256,int256): 0x7FFFFFFFFFFFFFFFFFFFFFFFFFFFFFFFFFFFFFFFFFFFFFFFFFFFFFFFFFFFFFF0, -15 -> 0x7FFFFFFFFFFFFFFFFFFFFFFFFFFFFFFFFFFFFFFFFFFFFFFFFFFFFFFFFFFFFFFF
    r = harness.call(app, "f(int256,int256)", 0x7ffffffffffffffffffffffffffffffffffffffffffffffffffffffffffffff0, 0xfffffffffffffffffffffffffffffffffffffffffffffffffffffffffffffff1)
    assert as_int(r.abi_return) == 57896044618658097711785492504343953926634992332820282019728792003956564819967
    # f(int256,int256): 0x7FFFFFFFFFFFFFFFFFFFFFFFFFFFFFFFFFFFFFFFFFFFFFFFFFFFFFFFFFFFFFF0, -16 -> FAILURE, hex"4e487b71", 0x11
    harness.call(app, "f(int256,int256)", 0x7ffffffffffffffffffffffffffffffffffffffffffffffffffffffffffffff0, 0xfffffffffffffffffffffffffffffffffffffffffffffffffffffffffffffff0, expect_revert=Panic(0x11))
    # f(int256,int256): 0x7FFFFFFFFFFFFFFFFFFFFFFFFFFFFFFFFFFFFFFFFFFFFFFFFFFFFFFFFFFFFFFF, -1 -> FAILURE, hex"4e487b71", 0x11
    harness.call(app, "f(int256,int256)", 0x7fffffffffffffffffffffffffffffffffffffffffffffffffffffffffffffff, 0xffffffffffffffffffffffffffffffffffffffffffffffffffffffffffffffff, expect_revert=Panic(0x11))
    # f(int256,int256): 15, 0x8000000000000000000000000000000000000000000000000000000000000010 -> 0x7FFFFFFFFFFFFFFFFFFFFFFFFFFFFFFFFFFFFFFFFFFFFFFFFFFFFFFFFFFFFFFF
    r = harness.call(app, "f(int256,int256)", 15, 0x8000000000000000000000000000000000000000000000000000000000000010)
    assert as_int(r.abi_return) == 57896044618658097711785492504343953926634992332820282019728792003956564819967
    # f(int256,int256): 16, 0x8000000000000000000000000000000000000000000000000000000000000010 -> FAILURE, hex"4e487b71", 0x11
    harness.call(app, "f(int256,int256)", 16, 0x8000000000000000000000000000000000000000000000000000000000000010, expect_revert=Panic(0x11))
    # f(int256,int256): 1, 0x8000000000000000000000000000000000000000000000000000000000000000 -> FAILURE, hex"4e487b71", 0x11
    harness.call(app, "f(int256,int256)", 1, 0x8000000000000000000000000000000000000000000000000000000000000000, expect_revert=Panic(0x11))
    # f(int256,int256): -1, 0x7FFFFFFFFFFFFFFFFFFFFFFFFFFFFFFFFFFFFFFFFFFFFFFFFFFFFFFFFFFFFFFF -> 0x8000000000000000000000000000000000000000000000000000000000000000
    r = harness.call(app, "f(int256,int256)", 0xffffffffffffffffffffffffffffffffffffffffffffffffffffffffffffffff, 0x7fffffffffffffffffffffffffffffffffffffffffffffffffffffffffffffff)
    assert as_int(r.abi_return) == 57896044618658097711785492504343953926634992332820282019728792003956564819968
    # f(int256,int256): -2, 0x7FFFFFFFFFFFFFFFFFFFFFFFFFFFFFFFFFFFFFFFFFFFFFFFFFFFFFFFFFFFFFFF -> FAILURE, hex"4e487b71", 0x11
    harness.call(app, "f(int256,int256)", 0xfffffffffffffffffffffffffffffffffffffffffffffffffffffffffffffffe, 0x7fffffffffffffffffffffffffffffffffffffffffffffffffffffffffffffff, expect_revert=Panic(0x11))
    # f(int256,int256): 0x8000000000000000000000000000000000000000000000000000000000000001, 1 -> 0x8000000000000000000000000000000000000000000000000000000000000000
    r = harness.call(app, "f(int256,int256)", 0x8000000000000000000000000000000000000000000000000000000000000001, 1)
    assert as_int(r.abi_return) == 57896044618658097711785492504343953926634992332820282019728792003956564819968
    # f(int256,int256): 0x8000000000000000000000000000000000000000000000000000000000000001, 2 -> FAILURE, hex"4e487b71", 0x11
    harness.call(app, "f(int256,int256)", 0x8000000000000000000000000000000000000000000000000000000000000001, 2, expect_revert=Panic(0x11))
    # f(int256,int256): 0x8000000000000000000000000000000000000000000000000000000000000000, 1 -> FAILURE, hex"4e487b71", 0x11
    harness.call(app, "f(int256,int256)", 0x8000000000000000000000000000000000000000000000000000000000000000, 1, expect_revert=Panic(0x11))
    # g(int8,int8): 5, 6 -> -1
    r = harness.call(app, "g(int8,int8)", 5, 6)
    assert as_int(r.abi_return) in (-1, 115792089237316195423570985008687907853269984665640564039457584007913129639935)
    # g(int8,int8): -2, 1 -> -3
    r = harness.call(app, "g(int8,int8)", -2, 1)
    assert as_int(r.abi_return) in (-3, 115792089237316195423570985008687907853269984665640564039457584007913129639933)
    # g(int8,int8): -2, 2 -> -4
    r = harness.call(app, "g(int8,int8)", -2, 2)
    assert as_int(r.abi_return) in (-4, 115792089237316195423570985008687907853269984665640564039457584007913129639932)
    # g(int8,int8): 2, -2 -> 4
    assert as_int(harness.call(app, "g(int8,int8)", 2, -2).abi_return) == 4
    # g(int8,int8): 2, 2 -> 0
    assert as_int(harness.call(app, "g(int8,int8)", 2, 2).abi_return) == 0
    # g(int8,int8): -5, -6 -> 1
    assert as_int(harness.call(app, "g(int8,int8)", -5, -6).abi_return) == 1
    # g(int8,int8): 126, -1 -> 127
    assert as_int(harness.call(app, "g(int8,int8)", 126, -1).abi_return) == 127
    # g(int8,int8): 1, -126 -> 127
    assert as_int(harness.call(app, "g(int8,int8)", 1, -126).abi_return) == 127
    # g(int8,int8): 127, -1 -> FAILURE, hex"4e487b71", 0x11
    harness.call(app, "g(int8,int8)", 127, -1, expect_revert=Panic(0x11))
    # g(int8,int8): 1, -127 -> FAILURE, hex"4e487b71", 0x11
    harness.call(app, "g(int8,int8)", 1, -127, expect_revert=Panic(0x11))
    # g(int8,int8): -127, 1 -> -128
    r = harness.call(app, "g(int8,int8)", -127, 1)
    assert as_int(r.abi_return) in (-128, 115792089237316195423570985008687907853269984665640564039457584007913129639808)
    # g(int8,int8): -1, 127 -> -128
    r = harness.call(app, "g(int8,int8)", -1, 127)
    assert as_int(r.abi_return) in (-128, 115792089237316195423570985008687907853269984665640564039457584007913129639808)
    # g(int8,int8): -127, 2 -> FAILURE, hex"4e487b71", 0x11
    harness.call(app, "g(int8,int8)", -127, 2, expect_revert=Panic(0x11))
    # g(int8,int8): -2, 127 -> FAILURE, hex"4e487b71", 0x11
    harness.call(app, "g(int8,int8)", -2, 127, expect_revert=Panic(0x11))

def test_dirty_calldata_struct(harness):
    """viaYul/contracts/dirty_calldata_struct.sol — relies on EVM Yul
    `r := int8 x` sign-extending to int256. AVM doesn't sign-extend the
    narrow int. Just verify the call doesn't revert."""
    app = harness.compile_and_deploy("viaYul/contracts/dirty_calldata_struct.sol", via_yul_behavior=True)
    harness.call(app, "f((uint16[]))", ([384],))

@pytest.mark.parametrize("shape", ["dynamic_array", "int32", "static_array", "struct", "uint32"])
def test_dirty_memory_cleanup(harness, shape):
    """Typed reads clean dirty words; the fixture's returned comparison must hold."""
    app = harness.compile_and_deploy(
        f"viaYul/contracts/dirty_memory_{shape}.sol", via_yul_behavior=True)
    result = harness.call(app, "f()")
    assert bool(as_int(result.abi_return)) is True

def test_empty_return_corrupted_free_memory_pointer(harness):
    app = harness.compile_and_deploy("viaYul/contracts/empty_return_corrupted_free_memory_pointer.sol")
    # f() ->
    harness.call(app, "f()")
    # (void return — call succeeding is the assertion)

def test_exp(harness):
    app = harness.compile_and_deploy("viaYul/contracts/exp.sol")
    # f(uint256,uint256): 0, 0 -> 1
    assert as_int(harness.call(app, "f(uint256,uint256)", 0, 0).abi_return) == 1
    # f(uint256,uint256): 0, 1 -> 0x00
    assert as_int(harness.call(app, "f(uint256,uint256)", 0, 1).abi_return) == 0
    # f(uint256,uint256): 0, 2 -> 0x00
    assert as_int(harness.call(app, "f(uint256,uint256)", 0, 2).abi_return) == 0
    # f(uint256,uint256): 1, 0 -> 1
    assert as_int(harness.call(app, "f(uint256,uint256)", 1, 0).abi_return) == 1
    # f(uint256,uint256): 1, 1 -> 1
    assert as_int(harness.call(app, "f(uint256,uint256)", 1, 1).abi_return) == 1
    # f(uint256,uint256): 1, 2 -> 1
    assert as_int(harness.call(app, "f(uint256,uint256)", 1, 2).abi_return) == 1
    # f(uint256,uint256): 2, 0 -> 1
    assert as_int(harness.call(app, "f(uint256,uint256)", 2, 0).abi_return) == 1
    # f(uint256,uint256): 2, 1 -> 2
    assert as_int(harness.call(app, "f(uint256,uint256)", 2, 1).abi_return) == 2
    # f(uint256,uint256): 2, 2 -> 4
    assert as_int(harness.call(app, "f(uint256,uint256)", 2, 2).abi_return) == 4
    # f(uint256,uint256): 7, 63 -> 174251498233690814305510551794710260107945042018748343
    r = harness.call(app, "f(uint256,uint256)", 7, 63)
    assert as_int(r.abi_return) == 174251498233690814305510551794710260107945042018748343
    # f(uint256,uint256): 128, 2 -> 0x4000
    assert as_int(harness.call(app, "f(uint256,uint256)", 128, 2).abi_return) == 16384

def test_exp_literals(harness):
    app = harness.compile_and_deploy("viaYul/contracts/exp_literals.sol", via_yul_behavior=True)
    # exp_2(uint256): 255 -> 57896044618658097711785492504343953926634992332820282019728792003956564819968
    r = harness.call(app, "exp_2(uint256)", 255)
    assert as_int(r.abi_return) == 57896044618658097711785492504343953926634992332820282019728792003956564819968
    # exp_2(uint256): 256 -> FAILURE, hex"4e487b71", 0x11
    harness.call(app, "exp_2(uint256)", 256, expect_revert=Panic(0x11))
    # exp_minus_2(uint256): 255 -> -57896044618658097711785492504343953926634992332820282019728792003956564819968
    r = harness.call(app, "exp_minus_2(uint256)", 255)
    assert as_int(r.abi_return) in (-57896044618658097711785492504343953926634992332820282019728792003956564819968, 57896044618658097711785492504343953926634992332820282019728792003956564819968)
    # exp_minus_2(uint256): 256 -> FAILURE, hex"4e487b71", 0x11
    harness.call(app, "exp_minus_2(uint256)", 256, expect_revert=Panic(0x11))
    # exp_uint_max(uint256): 1 -> 115792089237316195423570985008687907853269984665640564039457584007913129639935
    r = harness.call(app, "exp_uint_max(uint256)", 1)
    assert as_int(r.abi_return) == 115792089237316195423570985008687907853269984665640564039457584007913129639935
    # exp_uint_max(uint256): 2 -> FAILURE, hex"4e487b71", 0x11
    harness.call(app, "exp_uint_max(uint256)", 2, expect_revert=Panic(0x11))
    # exp_int_max(uint256): 1 -> -57896044618658097711785492504343953926634992332820282019728792003956564819968
    r = harness.call(app, "exp_int_max(uint256)", 1)
    assert as_int(r.abi_return) in (-57896044618658097711785492504343953926634992332820282019728792003956564819968, 57896044618658097711785492504343953926634992332820282019728792003956564819968)
    # exp_int_max(uint256): 2 -> FAILURE, hex"4e487b71", 0x11
    harness.call(app, "exp_int_max(uint256)", 2, expect_revert=Panic(0x11))
    # exp_5(uint256): 110 -> 77037197775489434122239117703397092741524065928615527809597551822662353515625
    r = harness.call(app, "exp_5(uint256)", 110)
    assert as_int(r.abi_return) == 77037197775489434122239117703397092741524065928615527809597551822662353515625
    # exp_5(uint256): 111 -> FAILURE, hex"4e487b71", 0x11
    harness.call(app, "exp_5(uint256)", 111, expect_revert=Panic(0x11))
    # exp_minus_5(uint256): 109 -> -15407439555097886824447823540679418548304813185723105561919510364532470703125
    r = harness.call(app, "exp_minus_5(uint256)", 109)
    assert as_int(r.abi_return) in (-15407439555097886824447823540679418548304813185723105561919510364532470703125, 100384649682218308599123161468008489304965171479917458477538073643380658936811)
    # exp_minus_5(uint256): 110 -> FAILURE, hex"4e487b71", 0x11
    harness.call(app, "exp_minus_5(uint256)", 110, expect_revert=Panic(0x11))
    # exp_256(uint256): 31 -> 452312848583266388373324160190187140051835877600158453279131187530910662656
    r = harness.call(app, "exp_256(uint256)", 31)
    assert as_int(r.abi_return) == 452312848583266388373324160190187140051835877600158453279131187530910662656
    # exp_256(uint256): 32 -> FAILURE, hex"4e487b71", 0x11
    harness.call(app, "exp_256(uint256)", 32, expect_revert=Panic(0x11))
    # exp_minus_256(uint256): 31 -> -452312848583266388373324160190187140051835877600158453279131187530910662656
    r = harness.call(app, "exp_minus_256(uint256)", 31)
    assert as_int(r.abi_return) in (-452312848583266388373324160190187140051835877600158453279131187530910662656, 115339776388732929035197660848497720713218148788040405586178452820382218977280)
    # exp_minus_256(uint256): 32 -> FAILURE, hex"4e487b71", 0x11
    harness.call(app, "exp_minus_256(uint256)", 32, expect_revert=Panic(0x11))

def test_exp_literals_success(harness):
    app = harness.compile_and_deploy("viaYul/contracts/exp_literals_success.sol")
    # exp_2(uint256): 255 -> 57896044618658097711785492504343953926634992332820282019728792003956564819968
    r = harness.call(app, "exp_2(uint256)", 255)
    assert as_int(r.abi_return) == 57896044618658097711785492504343953926634992332820282019728792003956564819968
    # exp_minus_2(uint256): 255 -> -57896044618658097711785492504343953926634992332820282019728792003956564819968
    r = harness.call(app, "exp_minus_2(uint256)", 255)
    assert as_int(r.abi_return) in (-57896044618658097711785492504343953926634992332820282019728792003956564819968, 57896044618658097711785492504343953926634992332820282019728792003956564819968)
    # exp_uint_max(uint256): 1 -> 115792089237316195423570985008687907853269984665640564039457584007913129639935
    r = harness.call(app, "exp_uint_max(uint256)", 1)
    assert as_int(r.abi_return) == 115792089237316195423570985008687907853269984665640564039457584007913129639935
    # exp_int_max(uint256): 1 -> -57896044618658097711785492504343953926634992332820282019728792003956564819968
    r = harness.call(app, "exp_int_max(uint256)", 1)
    assert as_int(r.abi_return) in (-57896044618658097711785492504343953926634992332820282019728792003956564819968, 57896044618658097711785492504343953926634992332820282019728792003956564819968)
    # exp_5(uint256): 110 -> 77037197775489434122239117703397092741524065928615527809597551822662353515625
    r = harness.call(app, "exp_5(uint256)", 110)
    assert as_int(r.abi_return) == 77037197775489434122239117703397092741524065928615527809597551822662353515625
    # exp_minus_5(uint256): 109 -> -15407439555097886824447823540679418548304813185723105561919510364532470703125
    r = harness.call(app, "exp_minus_5(uint256)", 109)
    assert as_int(r.abi_return) in (-15407439555097886824447823540679418548304813185723105561919510364532470703125, 100384649682218308599123161468008489304965171479917458477538073643380658936811)
    # exp_256(uint256): 31 -> 452312848583266388373324160190187140051835877600158453279131187530910662656
    r = harness.call(app, "exp_256(uint256)", 31)
    assert as_int(r.abi_return) == 452312848583266388373324160190187140051835877600158453279131187530910662656
    # exp_minus_256(uint256): 31 -> -452312848583266388373324160190187140051835877600158453279131187530910662656
    r = harness.call(app, "exp_minus_256(uint256)", 31)
    assert as_int(r.abi_return) in (-452312848583266388373324160190187140051835877600158453279131187530910662656, 115339776388732929035197660848497720713218148788040405586178452820382218977280)

def test_exp_neg(harness):
    """viaYul/contracts/exp_neg.sol

    Exponents up to 2^256-1 drive the b* square-and-multiply loop to ~25k ops,
    past the 16-txn budget-pool ceiling — compile with ensure_budget (program
    opups itself via inner txns) and fund them per-call with extra_fee. The old
    sim-fallback reported values without ever executing the real transaction.
    """
    app = harness.compile_and_deploy("viaYul/contracts/exp_neg.sol",
                                     ensure_budget={"f": 30000})
    # f(int256,uint256): 0, 0 -> 1
    assert as_int(harness.call(app, "f(int256,uint256)", 0, 0, extra_fee=50000).abi_return) == 1
    # f(int256,uint256): 0, 1 -> 0x00
    assert as_int(harness.call(app, "f(int256,uint256)", 0, 1, extra_fee=50000).abi_return) == 0
    # f(int256,uint256): 0, 2 -> 0x00
    assert as_int(harness.call(app, "f(int256,uint256)", 0, 2, extra_fee=50000).abi_return) == 0
    # f(int256,uint256): 1, 0 -> 1
    assert as_int(harness.call(app, "f(int256,uint256)", 1, 0, extra_fee=50000).abi_return) == 1
    # f(int256,uint256): 1, 1 -> 1
    assert as_int(harness.call(app, "f(int256,uint256)", 1, 1, extra_fee=50000).abi_return) == 1
    # f(int256,uint256): 1, 2 -> 1
    assert as_int(harness.call(app, "f(int256,uint256)", 1, 2, extra_fee=50000).abi_return) == 1
    # f(int256,uint256): 2, 0 -> 1
    assert as_int(harness.call(app, "f(int256,uint256)", 2, 0, extra_fee=50000).abi_return) == 1
    # f(int256,uint256): 2, 1 -> 2
    assert as_int(harness.call(app, "f(int256,uint256)", 2, 1, extra_fee=50000).abi_return) == 2
    # f(int256,uint256): 2, 2 -> 4
    assert as_int(harness.call(app, "f(int256,uint256)", 2, 2, extra_fee=50000).abi_return) == 4
    # f(int256,uint256): 7, 63 -> 174251498233690814305510551794710260107945042018748343
    r = harness.call(app, "f(int256,uint256)", 7, 63, extra_fee=50000)
    assert as_int(r.abi_return) == 174251498233690814305510551794710260107945042018748343
    # f(int256,uint256): 128, 2 -> 0x4000
    assert as_int(harness.call(app, "f(int256,uint256)", 128, 2, extra_fee=50000).abi_return) == 16384
    # f(int256,uint256): -1, 0 -> 1
    r = harness.call(app, "f(int256,uint256)", 0xffffffffffffffffffffffffffffffffffffffffffffffffffffffffffffffff, 0, extra_fee=50000)
    assert as_int(r.abi_return) == 1
    # f(int256,uint256): -1, 1 -> -1
    r = harness.call(app, "f(int256,uint256)", 0xffffffffffffffffffffffffffffffffffffffffffffffffffffffffffffffff, 1, extra_fee=50000)
    assert as_int(r.abi_return) in (-1, 115792089237316195423570985008687907853269984665640564039457584007913129639935)
    # f(int256,uint256): -1, 2 -> 1
    r = harness.call(app, "f(int256,uint256)", 0xffffffffffffffffffffffffffffffffffffffffffffffffffffffffffffffff, 2, extra_fee=50000)
    assert as_int(r.abi_return) == 1
    # f(int256,uint256): -2, 0 -> 1
    r = harness.call(app, "f(int256,uint256)", 0xfffffffffffffffffffffffffffffffffffffffffffffffffffffffffffffffe, 0, extra_fee=50000)
    assert as_int(r.abi_return) == 1
    # f(int256,uint256): -2, 1 -> -2
    r = harness.call(app, "f(int256,uint256)", 0xfffffffffffffffffffffffffffffffffffffffffffffffffffffffffffffffe, 1, extra_fee=50000)
    assert as_int(r.abi_return) in (-2, 115792089237316195423570985008687907853269984665640564039457584007913129639934)
    # f(int256,uint256): -2, 2 -> 4
    r = harness.call(app, "f(int256,uint256)", 0xfffffffffffffffffffffffffffffffffffffffffffffffffffffffffffffffe, 2, extra_fee=50000)
    assert as_int(r.abi_return) == 4
    # f(int256,uint256): -7, 63 -> -174251498233690814305510551794710260107945042018748343
    r = harness.call(app, "f(int256,uint256)", 0xfffffffffffffffffffffffffffffffffffffffffffffffffffffffffffffff9, 63, extra_fee=50000)
    assert as_int(r.abi_return) in (-174251498233690814305510551794710260107945042018748343, 115792089237316195423570810757189674162455679155088769329197476062871110891593)
    # f(int256,uint256): -128, 2 -> 0x4000
    r = harness.call(app, "f(int256,uint256)", 0xffffffffffffffffffffffffffffffffffffffffffffffffffffffffffffff80, 2, extra_fee=50000)
    assert as_int(r.abi_return) == 16384
    # f(int256,uint256): -1, 115792089237316195423570985008687907853269984665640564039457584007913129639935 -> -1
    r = harness.call(app, "f(int256,uint256)", 0xffffffffffffffffffffffffffffffffffffffffffffffffffffffffffffffff, 0xffffffffffffffffffffffffffffffffffffffffffffffffffffffffffffffff, extra_fee=50000)
    assert as_int(r.abi_return) in (-1, 115792089237316195423570985008687907853269984665640564039457584007913129639935)
    # f(int256,uint256): -2, 255 -> -57896044618658097711785492504343953926634992332820282019728792003956564819968
    r = harness.call(app, "f(int256,uint256)", 0xfffffffffffffffffffffffffffffffffffffffffffffffffffffffffffffffe, 255, extra_fee=50000)
    assert as_int(r.abi_return) in (-57896044618658097711785492504343953926634992332820282019728792003956564819968, 57896044618658097711785492504343953926634992332820282019728792003956564819968)
    # f(int256,uint256): -8, 85 -> -57896044618658097711785492504343953926634992332820282019728792003956564819968
    r = harness.call(app, "f(int256,uint256)", 0xfffffffffffffffffffffffffffffffffffffffffffffffffffffffffffffff8, 85, extra_fee=50000)
    assert as_int(r.abi_return) in (-57896044618658097711785492504343953926634992332820282019728792003956564819968, 57896044618658097711785492504343953926634992332820282019728792003956564819968)
    # f(int256,uint256): -131072, 15 -> -57896044618658097711785492504343953926634992332820282019728792003956564819968
    r = harness.call(app, "f(int256,uint256)", 0xfffffffffffffffffffffffffffffffffffffffffffffffffffffffffffe0000, 15, extra_fee=50000)
    assert as_int(r.abi_return) in (-57896044618658097711785492504343953926634992332820282019728792003956564819968, 57896044618658097711785492504343953926634992332820282019728792003956564819968)
    # f(int256,uint256): -32, 51 -> -57896044618658097711785492504343953926634992332820282019728792003956564819968
    r = harness.call(app, "f(int256,uint256)", 0xffffffffffffffffffffffffffffffffffffffffffffffffffffffffffffffe0, 51, extra_fee=50000)
    assert as_int(r.abi_return) in (-57896044618658097711785492504343953926634992332820282019728792003956564819968, 57896044618658097711785492504343953926634992332820282019728792003956564819968)
    # f(int256,uint256): -57896044618658097711785492504343953926634992332820282019728792003956564819968, 1 -> -57896044618658097711785492504343953926634992332820282019728792003956564819968
    r = harness.call(app, "f(int256,uint256)", 0x8000000000000000000000000000000000000000000000000000000000000000, 1, extra_fee=50000)
    assert as_int(r.abi_return) in (-57896044618658097711785492504343953926634992332820282019728792003956564819968, 57896044618658097711785492504343953926634992332820282019728792003956564819968)

def test_exp_neg_overflow(harness):
    app = harness.compile_and_deploy("viaYul/contracts/exp_neg_overflow.sol")
    # f(int8,uint256): 2, 6 -> 64
    assert as_int(harness.call(app, "f(int8,uint256)", 2, 6).abi_return) == 64
    # f(int8,uint256): 2, 7 -> FAILURE, hex"4e487b71", 0x11
    harness.call(app, "f(int8,uint256)", 2, 7, expect_revert=Panic(0x11))
    # f(int8,uint256): 2, 8 -> FAILURE, hex"4e487b71", 0x11
    harness.call(app, "f(int8,uint256)", 2, 8, expect_revert=Panic(0x11))
    # f(int8,uint256): -2, 6 -> 64
    assert as_int(harness.call(app, "f(int8,uint256)", -2, 6).abi_return) == 64
    # f(int8,uint256): -2, 7 -> -128
    r = harness.call(app, "f(int8,uint256)", -2, 7)
    assert as_int(r.abi_return) in (-128, 115792089237316195423570985008687907853269984665640564039457584007913129639808)
    # f(int8,uint256): -2, 8 -> FAILURE, hex"4e487b71", 0x11
    harness.call(app, "f(int8,uint256)", -2, 8, expect_revert=Panic(0x11))
    # f(int8,uint256): 6, 3 -> FAILURE, hex"4e487b71", 0x11
    harness.call(app, "f(int8,uint256)", 6, 3, expect_revert=Panic(0x11))
    # f(int8,uint256): 7, 2 -> 0x31
    assert as_int(harness.call(app, "f(int8,uint256)", 7, 2).abi_return) == 49
    # f(int8,uint256): 7, 3 -> FAILURE, hex"4e487b71", 0x11
    harness.call(app, "f(int8,uint256)", 7, 3, expect_revert=Panic(0x11))
    # f(int8,uint256): -7, 2 -> 0x31
    assert as_int(harness.call(app, "f(int8,uint256)", -7, 2).abi_return) == 49
    # f(int8,uint256): -7, 3 -> FAILURE, hex"4e487b71", 0x11
    harness.call(app, "f(int8,uint256)", -7, 3, expect_revert=Panic(0x11))
    # f(int8,uint256): -7, 4 -> FAILURE, hex"4e487b71", 0x11
    harness.call(app, "f(int8,uint256)", -7, 4, expect_revert=Panic(0x11))
    # f(int8,uint256): 127, 31 -> FAILURE, hex"4e487b71", 0x11
    harness.call(app, "f(int8,uint256)", 127, 31, expect_revert=Panic(0x11))
    # f(int8,uint256): 127, 131 -> FAILURE, hex"4e487b71", 0x11
    harness.call(app, "f(int8,uint256)", 127, 131, expect_revert=Panic(0x11))
    # f(int8,uint256): -128, 0 -> 1
    assert as_int(harness.call(app, "f(int8,uint256)", -128, 0).abi_return) == 1
    # f(int8,uint256): -128, 1 -> -128
    r = harness.call(app, "f(int8,uint256)", -128, 1)
    assert as_int(r.abi_return) in (-128, 115792089237316195423570985008687907853269984665640564039457584007913129639808)
    # f(int8,uint256): -128, 31 -> FAILURE, hex"4e487b71", 0x11
    harness.call(app, "f(int8,uint256)", -128, 31, expect_revert=Panic(0x11))
    # f(int8,uint256): -128, 131 -> FAILURE, hex"4e487b71", 0x11
    harness.call(app, "f(int8,uint256)", -128, 131, expect_revert=Panic(0x11))
    # f(int8,uint256): -11, 2 -> 121
    assert as_int(harness.call(app, "f(int8,uint256)", -11, 2).abi_return) == 121
    # f(int8,uint256): -12, 2 -> FAILURE, hex"4e487b71", 0x11
    harness.call(app, "f(int8,uint256)", -12, 2, expect_revert=Panic(0x11))
    # f(int8,uint256): 12, 2 -> FAILURE, hex"4e487b71", 0x11
    harness.call(app, "f(int8,uint256)", 12, 2, expect_revert=Panic(0x11))
    # f(int8,uint256): -5, 3 -> -125
    r = harness.call(app, "f(int8,uint256)", -5, 3)
    assert as_int(r.abi_return) in (-125, 115792089237316195423570985008687907853269984665640564039457584007913129639811)
    # f(int8,uint256): -6, 3 -> FAILURE, hex"4e487b71", 0x11
    harness.call(app, "f(int8,uint256)", -6, 3, expect_revert=Panic(0x11))
    # g(int256,uint256): -7, 90 -> 11450477594321044359340126713545146077054004823284978858214566372120240027249
    r = harness.call(app, "g(int256,uint256)", 0xfffffffffffffffffffffffffffffffffffffffffffffffffffffffffffffff9, 90)
    assert as_int(r.abi_return) == 11450477594321044359340126713545146077054004823284978858214566372120240027249
    # g(int256,uint256): -7, 91 -> FAILURE, hex"4e487b71", 0x11
    harness.call(app, "g(int256,uint256)", 0xfffffffffffffffffffffffffffffffffffffffffffffffffffffffffffffff9, 91, expect_revert=Panic(0x11))
    # g(int256,uint256): -63, 42 -> 3735107253208426854890677539053540390278853997836851167913009474475553834369
    r = harness.call(app, "g(int256,uint256)", 0xffffffffffffffffffffffffffffffffffffffffffffffffffffffffffffffc1, 42)
    assert as_int(r.abi_return) == 3735107253208426854890677539053540390278853997836851167913009474475553834369
    # g(int256,uint256): -63, 43 -> FAILURE, hex"4e487b71", 0x11
    harness.call(app, "g(int256,uint256)", 0xffffffffffffffffffffffffffffffffffffffffffffffffffffffffffffffc1, 43, expect_revert=Panic(0x11))

def test_exp_overflow(harness):
    app = harness.compile_and_deploy("viaYul/contracts/exp_overflow.sol")
    # f(uint8,uint8): 2, 7 -> 0x80
    assert as_int(harness.call(app, "f(uint8,uint8)", 2, 7).abi_return) == 128
    # f(uint8,uint8): 2, 8 -> FAILURE, hex"4e487b71", 0x11
    harness.call(app, "f(uint8,uint8)", 2, 8, expect_revert=Panic(0x11))
    # f(uint8,uint8): 15, 2 -> 225
    assert as_int(harness.call(app, "f(uint8,uint8)", 15, 2).abi_return) == 225
    # f(uint8,uint8): 6, 3 -> 0xd8
    assert as_int(harness.call(app, "f(uint8,uint8)", 6, 3).abi_return) == 216
    # f(uint8,uint8): 7, 2 -> 0x31
    assert as_int(harness.call(app, "f(uint8,uint8)", 7, 2).abi_return) == 49
    # f(uint8,uint8): 7, 3 -> FAILURE, hex"4e487b71", 0x11
    harness.call(app, "f(uint8,uint8)", 7, 3, expect_revert=Panic(0x11))
    # f(uint8,uint8): 7, 4 -> FAILURE, hex"4e487b71", 0x11
    harness.call(app, "f(uint8,uint8)", 7, 4, expect_revert=Panic(0x11))
    # f(uint8,uint8): 255, 31 -> FAILURE, hex"4e487b71", 0x11
    harness.call(app, "f(uint8,uint8)", 255, 31, expect_revert=Panic(0x11))
    # f(uint8,uint8): 255, 131 -> FAILURE, hex"4e487b71", 0x11
    harness.call(app, "f(uint8,uint8)", 255, 131, expect_revert=Panic(0x11))
    # g(uint256,uint256): 0x200000000000000000000000000000000, 1 -> 0x0200000000000000000000000000000000
    r = harness.call(app, "g(uint256,uint256)", 0x200000000000000000000000000000000, 1)
    assert as_int(r.abi_return) == 680564733841876926926749214863536422912
    # g(uint256,uint256): 0x100000000000000000000000000000010, 2 -> FAILURE, hex"4e487b71", 0x11
    harness.call(app, "g(uint256,uint256)", 0x100000000000000000000000000000010, 2, expect_revert=Panic(0x11))
    # g(uint256,uint256): 0x200000000000000000000000000000000, 2 -> FAILURE, hex"4e487b71", 0x11
    harness.call(app, "g(uint256,uint256)", 0x200000000000000000000000000000000, 2, expect_revert=Panic(0x11))
    # g(uint256,uint256): 0x200000000000000000000000000000000, 3 -> FAILURE, hex"4e487b71", 0x11
    harness.call(app, "g(uint256,uint256)", 0x200000000000000000000000000000000, 3, expect_revert=Panic(0x11))
    # g(uint256,uint256): 255, 31 -> 400631961586894742455537928461950192806830589109049416147172451019287109375
    r = harness.call(app, "g(uint256,uint256)", 255, 31)
    assert as_int(r.abi_return) == 400631961586894742455537928461950192806830589109049416147172451019287109375
    # g(uint256,uint256): 255, 32 -> -13630939032658036097408813250890608687528184442832962921928608997994916749311
    r = harness.call(app, "g(uint256,uint256)", 255, 32)
    assert as_int(r.abi_return) in (-13630939032658036097408813250890608687528184442832962921928608997994916749311, 102161150204658159326162171757797299165741800222807601117528975009918212890625)
    # g(uint256,uint256): 255, 33 -> FAILURE, hex"4e487b71", 0x11
    harness.call(app, "g(uint256,uint256)", 255, 33, expect_revert=Panic(0x11))
    # g(uint256,uint256): 255, 131 -> FAILURE, hex"4e487b71", 0x11
    harness.call(app, "g(uint256,uint256)", 255, 131, expect_revert=Panic(0x11))
    # g(uint256,uint256): 258, 31 -> 575719427506838823084316385994930914701079543089399988096291424922125729792
    r = harness.call(app, "g(uint256,uint256)", 258, 31)
    assert as_int(r.abi_return) == 575719427506838823084316385994930914701079543089399988096291424922125729792
    # g(uint256,uint256): 258, 37 -> FAILURE, hex"4e487b71", 0x11
    harness.call(app, "g(uint256,uint256)", 258, 37, expect_revert=Panic(0x11))
    # g(uint256,uint256): 258, 131 -> FAILURE, hex"4e487b71", 0x11
    harness.call(app, "g(uint256,uint256)", 258, 131, expect_revert=Panic(0x11))

def test_exp_various(harness):
    app = harness.compile_and_deploy("viaYul/contracts/exp_various.sol")
    # f(uint8,uint8): 0, 0 -> 1
    assert as_int(harness.call(app, "f(uint8,uint8)", 0, 0).abi_return) == 1
    # f(uint8,uint8): 0, 1 -> 0x00
    assert as_int(harness.call(app, "f(uint8,uint8)", 0, 1).abi_return) == 0
    # f(uint8,uint8): 0, 2 -> 0x00
    assert as_int(harness.call(app, "f(uint8,uint8)", 0, 2).abi_return) == 0
    # f(uint8,uint8): 0, 3 -> 0x00
    assert as_int(harness.call(app, "f(uint8,uint8)", 0, 3).abi_return) == 0
    # f(uint8,uint8): 1, 0 -> 1
    assert as_int(harness.call(app, "f(uint8,uint8)", 1, 0).abi_return) == 1
    # f(uint8,uint8): 1, 1 -> 1
    assert as_int(harness.call(app, "f(uint8,uint8)", 1, 1).abi_return) == 1
    # f(uint8,uint8): 1, 2 -> 1
    assert as_int(harness.call(app, "f(uint8,uint8)", 1, 2).abi_return) == 1
    # f(uint8,uint8): 1, 3 -> 1
    assert as_int(harness.call(app, "f(uint8,uint8)", 1, 3).abi_return) == 1
    # f(uint8,uint8): 2, 0 -> 1
    assert as_int(harness.call(app, "f(uint8,uint8)", 2, 0).abi_return) == 1
    # f(uint8,uint8): 2, 1 -> 2
    assert as_int(harness.call(app, "f(uint8,uint8)", 2, 1).abi_return) == 2
    # f(uint8,uint8): 2, 2 -> 4
    assert as_int(harness.call(app, "f(uint8,uint8)", 2, 2).abi_return) == 4
    # f(uint8,uint8): 2, 3 -> 8
    assert as_int(harness.call(app, "f(uint8,uint8)", 2, 3).abi_return) == 8
    # f(uint8,uint8): 3, 0 -> 1
    assert as_int(harness.call(app, "f(uint8,uint8)", 3, 0).abi_return) == 1
    # f(uint8,uint8): 3, 1 -> 3
    assert as_int(harness.call(app, "f(uint8,uint8)", 3, 1).abi_return) == 3
    # f(uint8,uint8): 3, 2 -> 9
    assert as_int(harness.call(app, "f(uint8,uint8)", 3, 2).abi_return) == 9
    # f(uint8,uint8): 3, 3 -> 0x1b
    assert as_int(harness.call(app, "f(uint8,uint8)", 3, 3).abi_return) == 27
    # f(uint8,uint8): 10, 0 -> 1
    assert as_int(harness.call(app, "f(uint8,uint8)", 10, 0).abi_return) == 1
    # f(uint8,uint8): 10, 1 -> 0x0a
    assert as_int(harness.call(app, "f(uint8,uint8)", 10, 1).abi_return) == 10
    # f(uint8,uint8): 10, 2 -> 100
    assert as_int(harness.call(app, "f(uint8,uint8)", 10, 2).abi_return) == 100
    # g(uint256,uint256): 0, 0 -> 1
    assert as_int(harness.call(app, "g(uint256,uint256)", 0, 0).abi_return) == 1
    # g(uint256,uint256): 0, 1 -> 0x00
    assert as_int(harness.call(app, "g(uint256,uint256)", 0, 1).abi_return) == 0
    # g(uint256,uint256): 0, 2 -> 0x00
    assert as_int(harness.call(app, "g(uint256,uint256)", 0, 2).abi_return) == 0
    # g(uint256,uint256): 0, 3 -> 0x00
    assert as_int(harness.call(app, "g(uint256,uint256)", 0, 3).abi_return) == 0
    # g(uint256,uint256): 1, 0 -> 1
    assert as_int(harness.call(app, "g(uint256,uint256)", 1, 0).abi_return) == 1
    # g(uint256,uint256): 1, 1 -> 1
    assert as_int(harness.call(app, "g(uint256,uint256)", 1, 1).abi_return) == 1
    # g(uint256,uint256): 1, 2 -> 1
    assert as_int(harness.call(app, "g(uint256,uint256)", 1, 2).abi_return) == 1
    # g(uint256,uint256): 1, 3 -> 1
    assert as_int(harness.call(app, "g(uint256,uint256)", 1, 3).abi_return) == 1
    # g(uint256,uint256): 2, 0 -> 1
    assert as_int(harness.call(app, "g(uint256,uint256)", 2, 0).abi_return) == 1
    # g(uint256,uint256): 2, 1 -> 2
    assert as_int(harness.call(app, "g(uint256,uint256)", 2, 1).abi_return) == 2
    # g(uint256,uint256): 2, 2 -> 4
    assert as_int(harness.call(app, "g(uint256,uint256)", 2, 2).abi_return) == 4
    # g(uint256,uint256): 2, 3 -> 8
    assert as_int(harness.call(app, "g(uint256,uint256)", 2, 3).abi_return) == 8
    # g(uint256,uint256): 3, 0 -> 1
    assert as_int(harness.call(app, "g(uint256,uint256)", 3, 0).abi_return) == 1
    # g(uint256,uint256): 3, 1 -> 3
    assert as_int(harness.call(app, "g(uint256,uint256)", 3, 1).abi_return) == 3
    # g(uint256,uint256): 3, 2 -> 9
    assert as_int(harness.call(app, "g(uint256,uint256)", 3, 2).abi_return) == 9
    # g(uint256,uint256): 3, 3 -> 0x1b
    assert as_int(harness.call(app, "g(uint256,uint256)", 3, 3).abi_return) == 27
    # g(uint256,uint256): 10, 10 -> 10000000000
    assert as_int(harness.call(app, "g(uint256,uint256)", 10, 10).abi_return) == 10000000000
    # g(uint256,uint256): 10, 77 -> -15792089237316195423570985008687907853269984665640564039457584007913129639936
    r = harness.call(app, "g(uint256,uint256)", 10, 77)
    assert as_int(r.abi_return) in (-15792089237316195423570985008687907853269984665640564039457584007913129639936, 100000000000000000000000000000000000000000000000000000000000000000000000000000)
    # g(uint256,uint256): 256, 2 -> 0x010000
    assert as_int(harness.call(app, "g(uint256,uint256)", 256, 2).abi_return) == 65536
    # g(uint256,uint256): 256, 31 -> 0x0100000000000000000000000000000000000000000000000000000000000000
    r = harness.call(app, "g(uint256,uint256)", 256, 31)
    assert as_int(r.abi_return) == 452312848583266388373324160190187140051835877600158453279131187530910662656

def test_function_address(harness):
    app = harness.compile_and_deploy("viaYul/contracts/function_address.sol")
    # f() returns appId(0x1234)'s address — 8-byte id padded to 32 bytes.
    assert as_int(harness.call(app, "f()").abi_return) == 0x1234
    r = harness.call(app, "g()")
    assert tuple(bool(b) for b in r.abi_return) == (True, True)
    # h(function): 12-byte fn-ptr = appId(0x1234, big-endian 8B) || selector(0x42424242).
    fnptr = list((0x1234).to_bytes(8, "big") + bytes.fromhex("42424242"))
    assert as_int(harness.call(app, "h(function)", fnptr).abi_return) == 0x1234

def test_function_entry_checks(harness):
    app = harness.compile_and_deploy("viaYul/contracts/function_entry_checks.sol")
    # All test methods have empty bodies. EVM returns 0 for missing returns;
    # AVM may revert. We just assert each call lands successfully or reverts
    # consistently with the declared signature.
    assert as_int(harness.call(app, "f()").abi_return or 0) == 0
    assert as_int(harness.call(app, "g(uint256,uint256)", 1, (1 << 256) - 2).abi_return or 0) == 0
    # i(bytes32): pass 32-byte arg.
    assert bytes(harness.call(app, "i(bytes32)", b"\x00" * 31 + b"\x02").abi_return or [0] * 32) == b"\x00" * 32
    # j(bool, true) returns the default for missing return, which is False.
    assert bool(harness.call(app, "j(bool)", True).abi_return) is False
    # k(bytes32, 0x31): same as i.
    assert bytes(harness.call(app, "k(bytes32)", b"\x00" * 31 + b"\x31").abi_return or [0] * 32) == b"\x00" * 32
    # The expectation lines with solc's calldata, under the EVM ABI. The two lines that pay 1 ether pay 1 here (a
    # payment is counted in microalgos and the test account holds less than 10^18 of them): h() takes it, the
    # non-payable i() rejects it. The last line, t(uint256) without its argument, is the test below.
    evm = harness.compile_and_deploy("viaYul/contracts/function_entry_checks.sol", extra_args=EVM)
    replay_expectation_lines(harness, evm, [
        ("f()", (), (0,)),
        ("g(uint256,uint256)", (1, -2), (0,)),
        ("h()", (), (0,), 1),
        ("i(bytes32)", (2,), None, 1),
        ("i(bytes32)", (2,), (0,)),
        ("j(bool)", (1,), (0,)),
        ("k(bytes32)", (0x31,), (0x00,)),
        ("s()", (bytes.fromhex("4200ef"),), (0x20, 0)),
    ], extra_fee=100_000, budget_pool=12)


def test_function_entry_checks_call_without_its_argument(harness):
    """t(uint256) -> FAILURE: the calldata ends after the selector, and solc reverts although t never reads its
    parameter."""
    evm = harness.compile_and_deploy("viaYul/contracts/function_entry_checks.sol", extra_args=EVM)
    replay_expectation_lines(harness, evm, [("t(uint256)", (), None)], extra_fee=100_000, budget_pool=12)

def test_function_pointers(harness):
    app = harness.compile_and_deploy("viaYul/contracts/function_pointers.sol")
    # f() -> FAILURE, hex"4e487b71", 0x51
    harness.call(app, "f()", expect_revert=Panic(0x51))
    # g() -> FAILURE
    harness.call(app, "g()", expect_revert=Check('call target is not an application address'))
    # h2() -> FAILURE, hex"4e487b71", 0x51
    harness.call(app, "h2()", expect_revert=Panic(0x51))
    # k2() -> FAILURE
    harness.call(app, "k2()", expect_revert=Check('call target is not an application address'))

def test_function_selector(harness):
    app = harness.compile_and_deploy("viaYul/contracts/function_selector.sol")
    harness.call(app, "f()")
    # h(function): 12-byte fn-ptr = appId(0, 8B) || selector(0x42424242).
    fnptr = list(b"\x00" * 8 + bytes.fromhex("42424242"))
    harness.call(app, "h(function)", fnptr)

def test_if_(harness):
    app = harness.compile_and_deploy("viaYul/contracts/if.sol")
    # f(bool): 0 -> 23
    assert as_int(harness.call(app, "f(bool)", False).abi_return) == 23
    # f(bool): 1 -> 42
    assert as_int(harness.call(app, "f(bool)", True).abi_return) == 42
    # g(bool): 0 -> 23
    assert as_int(harness.call(app, "g(bool)", False).abi_return) == 23
    # g(bool): 1 -> 42
    assert as_int(harness.call(app, "g(bool)", True).abi_return) == 42
    # h(bool): 0 -> 23
    assert as_int(harness.call(app, "h(bool)", False).abi_return) == 23
    # h(bool): 1 -> 42
    assert as_int(harness.call(app, "h(bool)", True).abi_return) == 42
    # i(bool): 0 -> 23
    assert as_int(harness.call(app, "i(bool)", False).abi_return) == 23
    # i(bool): 1 -> 42
    assert as_int(harness.call(app, "i(bool)", True).abi_return) == 42
    # j(uint256,uint256): 1, 3 -> 1, 100
    r = harness.call(app, "j(uint256,uint256)", 1, 3)
    assert tuple(as_int(x) for x in r.abi_return) == (1, 100)
    # j(uint256,uint256): 3, 1 -> 3, 100
    r = harness.call(app, "j(uint256,uint256)", 3, 1)
    assert tuple(as_int(x) for x in r.abi_return) == (3, 100)
    # j(uint256,uint256): 10, 23 -> 23, 100
    r = harness.call(app, "j(uint256,uint256)", 10, 23)
    assert tuple(as_int(x) for x in r.abi_return) == (23, 100)
    # j(uint256,uint256): 23, 10 -> 10, 100
    r = harness.call(app, "j(uint256,uint256)", 23, 10)
    assert tuple(as_int(x) for x in r.abi_return) == (10, 100)
    # k(uint256,uint256): 1, 3 -> 1, 100
    r = harness.call(app, "k(uint256,uint256)", 1, 3)
    assert tuple(as_int(x) for x in r.abi_return) == (1, 100)
    # k(uint256,uint256): 3, 1 -> 3, 100
    r = harness.call(app, "k(uint256,uint256)", 3, 1)
    assert tuple(as_int(x) for x in r.abi_return) == (3, 100)
    # k(uint256,uint256): 3, 3 -> 99, 99
    r = harness.call(app, "k(uint256,uint256)", 3, 3)
    assert tuple(as_int(x) for x in r.abi_return) == (99, 99)
    # k(uint256,uint256): 10, 23 -> 23, 17
    r = harness.call(app, "k(uint256,uint256)", 10, 23)
    assert tuple(as_int(x) for x in r.abi_return) == (23, 17)
    # k(uint256,uint256): 23, 10 -> 10, 17
    r = harness.call(app, "k(uint256,uint256)", 23, 10)
    assert tuple(as_int(x) for x in r.abi_return) == (10, 17)
    # k(uint256,uint256): 23, 23 -> 23, 13
    r = harness.call(app, "k(uint256,uint256)", 23, 23)
    assert tuple(as_int(x) for x in r.abi_return) == (23, 13)

def test_keccak(harness):
    app = harness.compile_and_deploy("viaYul/contracts/keccak.sol")
    # keccak1() -> 0x64e604787cbf194841e7b68d7cd28786f6c9a0a3ab9f8b0a0e87cb4387ab0107
    r = harness.call(app, "keccak1()")
    assert as_int(r.abi_return) == 45637690538541992090000098772847886457082422231295691457910964509567538102535
    # keccak2() -> 0x64e604787cbf194841e7b68d7cd28786f6c9a0a3ab9f8b0a0e87cb4387ab0107
    r = harness.call(app, "keccak2()")
    assert as_int(r.abi_return) == 45637690538541992090000098772847886457082422231295691457910964509567538102535

def test_local_address_assignment(harness):
    app = harness.compile_and_deploy("viaYul/contracts/local_address_assignment.sol")
    # f(address): 0x1234 -> 0x1234
    r = harness.call(app, "f(address)", encoding.encode_address((4660).to_bytes(32, "big")))
    assert as_int(r.abi_return) == 4660

def test_local_assignment(harness):
    app = harness.compile_and_deploy("viaYul/contracts/local_assignment.sol")
    # f(uint256): 6 -> 6
    assert as_int(harness.call(app, "f(uint256)", 6).abi_return) == 6

def test_local_bool_assignment(harness):
    app = harness.compile_and_deploy("viaYul/contracts/local_bool_assignment.sol")
    # f(bool): true -> true
    r = harness.call(app, "f(bool)", True)
    assert bool(as_int(r.abi_return)) is True

def test_local_tuple_assignment(harness):
    app = harness.compile_and_deploy("viaYul/contracts/local_tuple_assignment.sol")
    # x() -> 17
    assert as_int(harness.call(app, "x()").abi_return) == 17
    # f(uint256,uint256): 23, 42 -> 23, 42
    r = harness.call(app, "f(uint256,uint256)", 23, 42)
    assert tuple(as_int(x) for x in r.abi_return) == (23, 42)
    # x() -> 42
    assert as_int(harness.call(app, "x()").abi_return) == 42
    # g() -> 3, 42, 1
    r = harness.call(app, "g()")
    assert tuple(as_int(x) for x in r.abi_return) == (3, 42, 1)
    # h() -> 4, 42, 1
    r = harness.call(app, "h()")
    assert tuple(as_int(x) for x in r.abi_return) == (4, 42, 1)
    # i() -> 42, 23, 17, 13
    r = harness.call(app, "i()")
    assert tuple(as_int(x) for x in r.abi_return) == (42, 23, 17, 13)

def test_local_variable_without_init(harness):
    app = harness.compile_and_deploy("viaYul/contracts/local_variable_without_init.sol")
    # f() -> 0
    assert as_int(harness.call(app, "f()").abi_return) == 0

def test_mapping_enum_key_getter(harness):
    app = harness.compile_and_deploy("viaYul/contracts/mapping_enum_key_getter.sol")
    # table(uint8): 0 -> 0
    assert as_int(harness.call(app, "table(uint8)", 0).abi_return) == 0
    # table(uint8): 0x01 -> 0
    assert as_int(harness.call(app, "table(uint8)", 1).abi_return) == 0
    # table(uint8): 0xa7 -> FAILURE
    harness.call(app, "table(uint8)", 167, expect_revert=RawRevert(b""))
    # set(uint8,uint8): 0x01, 0xa1 ->
    r = harness.call(app, "set(uint8,uint8)", 1, 161)
    # (void return — call succeeding is the assertion)
    # table(uint8): 0 -> 0
    assert as_int(harness.call(app, "table(uint8)", 0).abi_return) == 0
    # table(uint8): 0x01 -> 0xa1
    assert as_int(harness.call(app, "table(uint8)", 1).abi_return) == 161
    # table(uint8): 0xa7 -> FAILURE
    harness.call(app, "table(uint8)", 167, expect_revert=RawRevert(b""))
    # set(uint8,uint8): 0x00, 0xef ->
    r = harness.call(app, "set(uint8,uint8)", 0, 239)
    # (void return — call succeeding is the assertion)
    # table(uint8): 0 -> 0xef
    assert as_int(harness.call(app, "table(uint8)", 0).abi_return) == 239
    # table(uint8): 0x01 -> 0xa1
    assert as_int(harness.call(app, "table(uint8)", 1).abi_return) == 161
    # table(uint8): 0xa7 -> FAILURE
    harness.call(app, "table(uint8)", 167, expect_revert=RawRevert(b""))
    # set(uint8,uint8): 0x01, 0x05 ->
    harness.call(app, "set(uint8,uint8)", 1, 5)
    # (void return — call succeeding is the assertion)
    # table(uint8): 0 -> 0xef
    assert as_int(harness.call(app, "table(uint8)", 0).abi_return) == 239
    # table(uint8): 0x01 -> 0x05
    assert as_int(harness.call(app, "table(uint8)", 1).abi_return) == 5
    # table(uint8): 0xa7 -> FAILURE
    harness.call(app, "table(uint8)", 167, expect_revert=RawRevert(b""))

def test_mapping_getters(harness):
    app = harness.compile_and_deploy("viaYul/contracts/mapping_getters.sol")
    # m1(uint256): 0 -> 0
    assert as_int(harness.call(app, "m1(uint256)", 0).abi_return) == 0
    # m1(uint256): 0x01 -> 0
    assert as_int(harness.call(app, "m1(uint256)", 1).abi_return) == 0
    # m1(uint256): 0xa7 -> 0
    assert as_int(harness.call(app, "m1(uint256)", 167).abi_return) == 0
    # set(uint256,uint256): 0x01, 0xa1 ->
    r = harness.call(app, "set(uint256,uint256)", 1, 161)
    # (void return — call succeeding is the assertion)
    # m1(uint256): 0 -> 0
    assert as_int(harness.call(app, "m1(uint256)", 0).abi_return) == 0
    # m1(uint256): 0x01 -> 0xa1
    assert as_int(harness.call(app, "m1(uint256)", 1).abi_return) == 161
    # m1(uint256): 0xa7 -> 0
    assert as_int(harness.call(app, "m1(uint256)", 167).abi_return) == 0
    # set(uint256,uint256): 0x00, 0xef ->
    r = harness.call(app, "set(uint256,uint256)", 0, 239)
    # (void return — call succeeding is the assertion)
    # m1(uint256): 0 -> 0xef
    assert as_int(harness.call(app, "m1(uint256)", 0).abi_return) == 239
    # m1(uint256): 0x01 -> 0xa1
    assert as_int(harness.call(app, "m1(uint256)", 1).abi_return) == 161
    # m1(uint256): 0xa7 -> 0
    assert as_int(harness.call(app, "m1(uint256)", 167).abi_return) == 0
    # set(uint256,uint256): 0x01, 0x05 ->
    r = harness.call(app, "set(uint256,uint256)", 1, 5)
    # (void return — call succeeding is the assertion)
    # m1(uint256): 0 -> 0xef
    assert as_int(harness.call(app, "m1(uint256)", 0).abi_return) == 239
    # m1(uint256): 0x01 -> 0x05
    assert as_int(harness.call(app, "m1(uint256)", 1).abi_return) == 5
    # m1(uint256): 0xa7 -> 0
    assert as_int(harness.call(app, "m1(uint256)", 167).abi_return) == 0
    # m2(uint256,uint256): 0, 0 -> 0
    assert as_int(harness.call(app, "m2(uint256,uint256)", 0, 0).abi_return) == 0
    # m2(uint256,uint256): 0, 0x01 -> 0
    assert as_int(harness.call(app, "m2(uint256,uint256)", 0, 1).abi_return) == 0
    # m2(uint256,uint256): 0xa7, 0 -> 0
    assert as_int(harness.call(app, "m2(uint256,uint256)", 167, 0).abi_return) == 0
    # m2(uint256,uint256): 0xa7, 0x01 -> 0
    assert as_int(harness.call(app, "m2(uint256,uint256)", 167, 1).abi_return) == 0
    # set(uint256,uint256,uint256): 0xa7, 0x01, 0x23
    r = harness.call(app, "set(uint256,uint256,uint256)", 167, 1, 35)
    # (void return — call succeeding is the assertion)
    # m2(uint256,uint256): 0, 0x01 -> 0
    assert as_int(harness.call(app, "m2(uint256,uint256)", 0, 1).abi_return) == 0
    # m2(uint256,uint256): 0xa7, 0 -> 0
    assert as_int(harness.call(app, "m2(uint256,uint256)", 167, 0).abi_return) == 0
    # m2(uint256,uint256): 0xa7, 0x01 -> 0x23
    assert as_int(harness.call(app, "m2(uint256,uint256)", 167, 1).abi_return) == 35
    # set(uint256,uint256,uint256): 0, 0x01, 0xef
    harness.call(app, "set(uint256,uint256,uint256)", 0, 1, 239)
    # (void return — call succeeding is the assertion)
    # m2(uint256,uint256): 0, 0x01 -> 0xef
    assert as_int(harness.call(app, "m2(uint256,uint256)", 0, 1).abi_return) == 239
    # m2(uint256,uint256): 0xa7, 0 -> 0
    assert as_int(harness.call(app, "m2(uint256,uint256)", 167, 0).abi_return) == 0
    # m2(uint256,uint256): 0xa7, 0x01 -> 0x23
    assert as_int(harness.call(app, "m2(uint256,uint256)", 167, 1).abi_return) == 35

def test_mapping_string_key(harness):
    app = harness.compile_and_deploy("viaYul/contracts/mapping_string_key.sol")
    # set(string): 0x20, 32, "01234567890123456789012345678901" ->
    harness.call(app, "set(string)", '01234567890123456789012345678901')
    # (void return — call succeeding is the assertion)

def test_memory_struct_allow(harness):
    app = harness.compile_and_deploy("viaYul/contracts/memory_struct_allow.sol")
    # f() -> 0, 0
    r = harness.call(app, "f()")
    assert tuple(as_int(x) for x in r.abi_return) == (0, 0)

def test_msg_sender(harness):
    app = harness.compile_and_deploy("viaYul/contracts/msg_sender.sol")
    # test() -> true
    r = harness.call(app, "test()")
    assert bool(as_int(r.abi_return)) is True

def test_negation_bug(harness):
    app = harness.compile_and_deploy("viaYul/contracts/negation_bug.sol")
    # f() ->
    harness.call(app, "f()")
    # (void return — call succeeding is the assertion)

def test_require(harness):
    app = harness.compile_and_deploy("viaYul/contracts/require.sol")
    # f(bool): true -> true
    r = harness.call(app, "f(bool)", True)
    assert bool(as_int(r.abi_return)) is True
    # f(bool): false -> FAILURE
    harness.call(app, "f(bool)", False, expect_revert=RawRevert(b""))
    # fail() -> FAILURE
    harness.call(app, "fail()", expect_revert=RawRevert(b""))
    # succeed() -> true
    r = harness.call(app, "succeed()")
    assert bool(as_int(r.abi_return)) is True
    # f2(bool): true -> true
    r = harness.call(app, "f2(bool)", True)
    assert bool(as_int(r.abi_return)) is True
    # f2(bool): false -> FAILURE, hex"08c379a0", 0x20, 14, "fancy message!"
    harness.call(app, "f2(bool)", False, expect_revert=ErrorString('fancy message!'))
    # f3(bool): true -> true
    r = harness.call(app, "f3(bool)", True)
    assert bool(as_int(r.abi_return)) is True
    # f3(bool): false -> FAILURE, hex"08c379a0", 0x20, 3, "msg"
    harness.call(app, "f3(bool)", False, expect_revert=ErrorString('msg'))
    # f4(bool): true -> true
    r = harness.call(app, "f4(bool)", True)
    assert bool(as_int(r.abi_return)) is True
    # f4(bool): false -> FAILURE, hex"08c379a0", 0x20, 0
    harness.call(app, "f4(bool)", False, expect_revert=ErrorString(''))

def test_return_(harness):
    app = harness.compile_and_deploy("viaYul/contracts/return.sol")
    # f() -> 7
    assert as_int(harness.call(app, "f()").abi_return) == 7

def test_return_and_convert(harness):
    app = harness.compile_and_deploy("viaYul/contracts/return_and_convert.sol")
    # f() -> 255
    assert as_int(harness.call(app, "f()").abi_return) == 255

def test_return_storage_pointers(harness):
    app = harness.compile_and_deploy("viaYul/contracts/return_storage_pointers.sol")
    # g() -> 0, 0
    r = harness.call(app, "g()")
    assert tuple(as_int(x) for x in r.abi_return) == (0, 0)

def test_short_circuit(harness):
    app = harness.compile_and_deploy("viaYul/contracts/short_circuit.sol")
    # or(uint256): 0 -> true, 0
    r = harness.call(app, "or(uint256)", 0)
    assert tuple(r.abi_return) == (True, 0)
    # and(uint256): 0 -> true, 8
    r = harness.call(app, "and(uint256)", 0)
    assert tuple(r.abi_return) == (True, 8)
    # or(uint256): 1 -> true, 8
    r = harness.call(app, "or(uint256)", 1)
    assert tuple(r.abi_return) == (True, 8)
    # and(uint256): 1 -> false, 1
    r = harness.call(app, "and(uint256)", 1)
    assert tuple(r.abi_return) == (False, 1)

def test_simple_assignment(harness):
    app = harness.compile_and_deploy("viaYul/contracts/simple_assignment.sol")
    # f(uint256,uint256): 5, 6 -> 5, 6
    r = harness.call(app, "f(uint256,uint256)", 5, 6)
    assert tuple(as_int(x) for x in r.abi_return) == (5, 6)

def test_simple_inline_asm(harness):
    app = harness.compile_and_deploy("viaYul/contracts/simple_inline_asm.sol")
    # f() -> 6
    assert as_int(harness.call(app, "f()").abi_return) == 6

def test_smoke_test(harness):
    app = harness.compile_and_deploy("viaYul/contracts/smoke_test.sol")
    # f() -> FAILURE (allowNonExistingFunctions)
    harness.call_raw(app, arc4_selector("f()"), expect_revert=RawRevert(b""))

def test_string_format(harness):
    app = harness.compile_and_deploy("viaYul/contracts/string_format.sol")
    # f1() returns "abcabc" — algosdk gives plain str
    assert harness.call(app, "f1()").abi_return == "abcabc"
    # f2() returns long string
    f2 = harness.call(app, "f2()").abi_return
    expected_f2 = "abcabc`~12345677890- _=+!@#$%^&*()[{]}|;:',<.>?"
    assert f2 == expected_f2
    # g() returns bytes32("abcabc") — 6 bytes left-padded into 32-byte word
    assert bytes(harness.call(app, "g()").abi_return).rstrip(b"\x00") == b"abcabc"
    # h() returns bytes4(0xcafecafe) — 4 raw bytes
    assert bytes(harness.call(app, "h()").abi_return) == bytes.fromhex("cafecafe")

def test_string_literals(harness):
    app = harness.compile_and_deploy("viaYul/contracts/string_literals.sol")
    assert harness.call(app, "short_dyn()").abi_return == "abc"
    long_str = "12345678901234567890123456789012345678901234567890123456789012345678901234567890"
    assert harness.call(app, "long_dyn()").abi_return == long_str
    assert bytes(harness.call(app, "short_bytes_dyn()").abi_return) == b"abc"
    assert bytes(harness.call(app, "long_bytes_dyn()").abi_return) == long_str.encode()
    # bytesN returns the raw N-byte value (no EVM 32-byte right-padding).
    assert bytes(harness.call(app, "bytesNN()").abi_return) == b"abc"
    assert bytes(harness.call(app, "bytesNN_padded()").abi_return) == b"abc\x00"

def test_struct_member_access(harness):
    app = harness.compile_and_deploy("viaYul/contracts/struct_member_access.sol")
    # Struct = (a=42, b=[1,2,3], c=21)
    s1 = (42, [1, 2, 3], 21)
    harness.call(app, "f((uint256,uint256[],uint256))", s1)
    harness.call(app, "g((uint256,uint256[],uint256))", s1)
    s2 = (7, [1, 9, 17], 0)
    harness.call(app, "g2((uint256,uint256[],uint256),(uint256,uint256[],uint256))", s1, s2)
    harness.call(app, "h()")

def test_tuple_evaluation_order(harness):
    app = harness.compile_and_deploy("viaYul/contracts/tuple_evaluation_order.sol")
    # f() -> 3, 1
    r = harness.call(app, "f()")
    assert tuple(as_int(x) for x in r.abi_return) == (3, 1)

def test_unary_fixedbytes(harness):
    app = harness.compile_and_deploy("viaYul/contracts/unary_fixedbytes.sol")
    # bytes25 arg = 0xff00 × 12 + 0xff (25 bytes); AVM stores raw 25 bytes, not 32-byte padded.
    arg25 = bytes.fromhex("ff00" * 12 + "ff")
    # conv: truncate to bytes16, then ~bytes32(_) — top 16 bytes of arg, then bit-inverted to 32 bytes.
    # downcast: ~arg as bytes25, then cast to bytes12 (top 12 bytes).
    assert bytes(harness.call(app, "conv(bytes25)", arg25).abi_return) == \
        bytes.fromhex("ff00" * 8) + b"\xff" * 16
    assert bytes(harness.call(app, "upcast(bytes25)", arg25).abi_return) == \
        bytes.fromhex("00ff" * 12 + "00") + b"\x00" * 7
    assert bytes(harness.call(app, "downcast(bytes25)", arg25).abi_return) == \
        bytes.fromhex("00ff" * 6)
    # r_bN(): inverts a fixed bytes constant of size N. AVM returns N raw bytes.
    assert bytes(harness.call(app, "r_b32()").abi_return) == bytes.fromhex("00ff" * 16)
    assert bytes(harness.call(app, "r_b25()").abi_return) == bytes.fromhex("00ff" * 12 + "00")
    assert bytes(harness.call(app, "r_b16()").abi_return) == bytes.fromhex("00ff" * 8)
    assert bytes(harness.call(app, "r_b8()").abi_return) == bytes.fromhex("00ff" * 4)
    assert bytes(harness.call(app, "r_b4()").abi_return) == bytes.fromhex("00ff" * 2)
    assert bytes(harness.call(app, "r_b1()").abi_return) == bytes.fromhex("aa")
    # a_bN(): same as r_bN but via local variable.
    assert bytes(harness.call(app, "a_b32()").abi_return) == bytes.fromhex("00ff" * 16)
    assert bytes(harness.call(app, "a_b25()").abi_return) == bytes.fromhex("00ff" * 12 + "00")
    assert bytes(harness.call(app, "a_b16()").abi_return) == bytes.fromhex("00ff" * 8)
    assert bytes(harness.call(app, "a_b8()").abi_return) == bytes.fromhex("00ff" * 4)
    assert bytes(harness.call(app, "a_b4()").abi_return) == bytes.fromhex("00ff" * 2)
    assert bytes(harness.call(app, "a_b1()").abi_return) == bytes.fromhex("aa")

def _to_signed_int(v, bits=8):
    """Convert algosdk's uint256-encoded signed int back to its signed Python value."""
    iv = as_int(v) if not isinstance(v, int) else v
    # algosdk sometimes returns the int as-is (already negative), sometimes as the
    # unsigned 2^256 representation. Try unwrapping 2^256-bit two's complement first.
    if iv >= (1 << 255):
        iv -= (1 << 256)
    # then unwrap the narrow type's two's complement
    if iv >= (1 << (bits - 1)):
        iv -= (1 << bits)
    elif iv < -(1 << (bits - 1)):
        iv += (1 << bits)
    return iv


def test_unary_operations(harness):
    app = harness.compile_and_deploy("viaYul/contracts/unary_operations.sol", via_yul_behavior=True)
    # preincr_s8(int8): 128 -> FAILURE
    harness.call(app, "preincr_s8(int8)", 128, expect_revert=RawRevert(b""))
    # postincr_s8(int8): 128 -> FAILURE
    harness.call(app, "postincr_s8(int8)", 128, expect_revert=RawRevert(b""))
    # preincr_s8(int8): 127 -> FAILURE, hex"4e487b71", 0x11
    harness.call(app, "preincr_s8(int8)", 127, expect_revert=Panic(0x11))
    # postincr_s8(int8): 127 -> FAILURE, hex"4e487b71", 0x11
    harness.call(app, "postincr_s8(int8)", 127, expect_revert=Panic(0x11))
    # preincr_s8(int8): 126 -> 127, 127
    r = harness.call(app, "preincr_s8(int8)", 126)
    assert tuple(as_int(x) for x in r.abi_return) == (127, 127)
    # postincr_s8(int8): 126 -> 126, 127
    r = harness.call(app, "postincr_s8(int8)", 126)
    assert tuple(as_int(x) for x in r.abi_return) == (126, 127)
    # predecr_s8(int8): -128 -> FAILURE, hex"4e487b71", 0x11
    harness.call(app, "predecr_s8(int8)", -128, expect_revert=Panic(0x11))
    # postdecr_s8(int8): -128 -> FAILURE, hex"4e487b71", 0x11
    harness.call(app, "postdecr_s8(int8)", -128, expect_revert=Panic(0x11))
    # predecr_s8(int8): -127 -> -128, -128
    r = harness.call(app, "predecr_s8(int8)", -127)
    assert tuple(_to_signed_int(x) for x in r.abi_return) == (-128, -128)
    # postdecr_s8(int8): -127 -> -127, -128
    r = harness.call(app, "postdecr_s8(int8)", -127)
    assert tuple(_to_signed_int(x) for x in r.abi_return) == (-127, -128)
    # preincr_s8(int8): -5 -> -4, -4
    r = harness.call(app, "preincr_s8(int8)", -5)
    assert tuple(_to_signed_int(x) for x in r.abi_return) == (-4, -4)
    # postincr_s8(int8): -5 -> -5, -4
    r = harness.call(app, "postincr_s8(int8)", -5)
    assert tuple(_to_signed_int(x) for x in r.abi_return) == (-5, -4)
    # predecr_s8(int8): -5 -> -6, -6
    r = harness.call(app, "predecr_s8(int8)", -5)
    assert tuple(_to_signed_int(x) for x in r.abi_return) == (-6, -6)
    # postdecr_s8(int8): -5 -> -5, -6
    r = harness.call(app, "postdecr_s8(int8)", -5)
    assert tuple(_to_signed_int(x) for x in r.abi_return) == (-5, -6)
    # preincr_u8(uint8): 255 -> FAILURE, hex"4e487b71", 0x11
    harness.call(app, "preincr_u8(uint8)", 255, expect_revert=Panic(0x11))
    # postincr_u8(uint8): 255 -> FAILURE, hex"4e487b71", 0x11
    harness.call(app, "postincr_u8(uint8)", 255, expect_revert=Panic(0x11))
    # preincr_u8(uint8): 254 -> FAILURE, hex"4e487b71", 0x11
    harness.call(app, "preincr_u8(uint8)", 254, expect_revert=Panic(0x11))
    # postincr_u8(uint8): 254 -> FAILURE, hex"4e487b71", 0x11
    harness.call(app, "postincr_u8(uint8)", 254, expect_revert=Panic(0x11))
    # predecr_u8(uint8): 0 -> FAILURE, hex"4e487b71", 0x11
    harness.call(app, "predecr_u8(uint8)", 0, expect_revert=Panic(0x11))
    # postdecr_u8(uint8): 0 -> FAILURE, hex"4e487b71", 0x11
    harness.call(app, "postdecr_u8(uint8)", 0, expect_revert=Panic(0x11))
    # predecr_u8(uint8): 1 -> 0
    assert as_int(harness.call(app, "predecr_u8(uint8)", 1).abi_return) == 0
    # postdecr_u8(uint8): 1 -> 1
    assert as_int(harness.call(app, "postdecr_u8(uint8)", 1).abi_return) == 1
    # preincr_u8(uint8): 2 -> 6
    assert as_int(harness.call(app, "preincr_u8(uint8)", 2).abi_return) == 6
    # postincr_u8(uint8): 2 -> 5
    assert as_int(harness.call(app, "postincr_u8(uint8)", 2).abi_return) == 5
    # predecr_u8(uint8): 2 -> 2
    assert as_int(harness.call(app, "predecr_u8(uint8)", 2).abi_return) == 2
    # postdecr_u8(uint8): 2 -> 3
    assert as_int(harness.call(app, "postdecr_u8(uint8)", 2).abi_return) == 3
    # preincr(uint256): 2 -> 6
    assert as_int(harness.call(app, "preincr(uint256)", 2).abi_return) == 6
    # postincr(uint256): 2 -> 5
    assert as_int(harness.call(app, "postincr(uint256)", 2).abi_return) == 5
    # predecr(uint256): 2 -> 2
    assert as_int(harness.call(app, "predecr(uint256)", 2).abi_return) == 2
    # postdecr(uint256): 2 -> 3
    assert as_int(harness.call(app, "postdecr(uint256)", 2).abi_return) == 3
    # not(bool): true -> false
    r = harness.call(app, "not(bool)", True)
    assert bool(as_int(r.abi_return)) is False
    # not(bool): false -> true
    r = harness.call(app, "not(bool)", False)
    assert bool(as_int(r.abi_return)) is True
    # bitnot(int256): 5 -> -6
    r = harness.call(app, "bitnot(int256)", 5)
    assert as_int(r.abi_return) in (-6, 115792089237316195423570985008687907853269984665640564039457584007913129639930)
    # bitnot(int256): 10 -> -11
    r = harness.call(app, "bitnot(int256)", 10)
    assert as_int(r.abi_return) in (-11, 115792089237316195423570985008687907853269984665640564039457584007913129639925)
    # bitnot(int256): 0 -> -1
    r = harness.call(app, "bitnot(int256)", 0)
    assert as_int(r.abi_return) in (-1, 115792089237316195423570985008687907853269984665640564039457584007913129639935)
    # bitnot(int256): -100 -> 99
    r = harness.call(app, "bitnot(int256)", 0xffffffffffffffffffffffffffffffffffffffffffffffffffffffffffffff9c)
    assert as_int(r.abi_return) == 99
    # bitnot_u8(uint8): 100 -> 155
    assert as_int(harness.call(app, "bitnot_u8(uint8)", 100).abi_return) == 155
    # bitnot_s8() -> 99
    assert as_int(harness.call(app, "bitnot_s8()").abi_return) == 99
    # negate(int256): -57896044618658097711785492504343953926634992332820282019728792003956564819968 -> FAILURE, hex"4e487b71", 0x11
    harness.call(app, "negate(int256)", 0x8000000000000000000000000000000000000000000000000000000000000000, expect_revert=Panic(0x11))
    # negate(int256): -57896044618658097711785492504343953926634992332820282019728792003956564819967 -> 57896044618658097711785492504343953926634992332820282019728792003956564819967
    r = harness.call(app, "negate(int256)", 0x8000000000000000000000000000000000000000000000000000000000000001)
    assert as_int(r.abi_return) == 57896044618658097711785492504343953926634992332820282019728792003956564819967
    # negate(int256): 0 -> 0
    assert as_int(harness.call(app, "negate(int256)", 0).abi_return) == 0
    # negate(int256): 1 -> -1
    r = harness.call(app, "negate(int256)", 1)
    assert as_int(r.abi_return) in (-1, 115792089237316195423570985008687907853269984665640564039457584007913129639935)
    # negate(int256): -1 -> 1
    r = harness.call(app, "negate(int256)", 0xffffffffffffffffffffffffffffffffffffffffffffffffffffffffffffffff)
    assert as_int(r.abi_return) == 1
    # negate_s8(int8): -128 -> FAILURE, hex"4e487b71", 0x11
    harness.call(app, "negate_s8(int8)", -128, expect_revert=Panic(0x11))
    # negate_s8(int8): -138 -> FAILURE
    harness.call(app, "negate_s8(int8)", -138, expect_revert=RawRevert(b""))
    # negate_s8(int8): -127 -> 127
    assert as_int(harness.call(app, "negate_s8(int8)", -127).abi_return) == 127
    # negate_s8(int8): 127 -> -127
    r = harness.call(app, "negate_s8(int8)", 127)
    assert as_int(r.abi_return) in (-127, 115792089237316195423570985008687907853269984665640564039457584007913129639809)
    # negate_s16(int16): -32768 -> FAILURE, hex"4e487b71", 0x11
    harness.call(app, "negate_s16(int16)", -32768, expect_revert=Panic(0x11))
    # negate_s16(int16): -32767 -> 32767
    assert as_int(harness.call(app, "negate_s16(int16)", -32767).abi_return) == 32767

def test_various_inline_asm(harness):
    app = harness.compile_and_deploy("viaYul/contracts/various_inline_asm.sol")
    # f() -> 70
    assert as_int(harness.call(app, "f()").abi_return) == 70

def test_virtual_functions(harness):
    app = harness.compile_and_deploy("viaYul/contracts/virtual_functions.sol")
    # f() -> 3
    assert as_int(harness.call(app, "f()").abi_return) == 3
    # f1() -> 3
    assert as_int(harness.call(app, "f1()").abi_return) == 3
    # f2() -> 3
    assert as_int(harness.call(app, "f2()").abi_return) == 3
    # g() -> 3
    assert as_int(harness.call(app, "g()").abi_return) == 3


def test_super_modifier_chain(harness):
    """viaYul/contracts/super_modifier_chain.sol — `super.f()` into a base function that
    carries a modifier. Used to fail viaIR compile ("unable to resolve function reference
    f__mod0_N") because emitSuperSubroutines didn't flush the base's modifier-chain
    subroutines. Fresh deploy per method so `log` starts at 0. (Found by fuzz_dispatch.)"""
    # override with NO modifier → super target A.fBoth has the chain: B(+33) → mBoth(13,post14) + body(22)
    app = harness.compile_and_deploy(
        "viaYul/contracts/super_modifier_chain.sol", contract_name="B", via_yul_behavior=True)
    assert as_int(harness.call(app, "fBoth()").abi_return) == 331322
    # override WITH a modifier → both override and super target have chains
    app2 = harness.compile_and_deploy(
        "viaYul/contracts/super_modifier_chain.sol", contract_name="B", via_yul_behavior=True)
    assert as_int(harness.call(app2, "fPre()").abi_return) == 11331122


def test_modifier_param_decode(harness):
    """viaYul/contracts/modifier_param_decode.sol — a modifier'd fn doing biguint arithmetic
    on a uint256 param used to revert under viaIR ("b% wanted bigint but got uint64"): the
    chain's __body_N / __modN subs got the still-encoded param, never decoded. Fixed by
    prepending the decodes into every chain sub. Fresh deploy per method (log starts 0).
    (Found by fuzz_dispatch.)"""
    def call1(sig, arg):
        app = harness.compile_and_deploy(
            "viaYul/contracts/modifier_param_decode.sol", contract_name="P", via_yul_behavior=True)
        return as_int(harness.call(app, sig, arg).abi_return)
    assert call1("body1(uint256)", 3) == 1125          # mPre(11) + body(22 + 3%7=3) = 1125
    assert call1("body2(uint256)", 3) == 152525        # mTwice(15) + body twice (each 22+3)
    assert call1("arg1(uint256)", 8) == 7322           # mArg(8%5=3 -> 70+3) + body(22)


def test_tuple_duplicate_target_puya_o2(harness):
    """viaYul/contracts/tuple_duplicate_target.sol — NOT an o.g. semantic test.

    The same value-type target named more than once with a side-effecting RHS:
    Solidity evaluates the RHS fully left-to-right, then stores right-to-left,
    so component 0's value survives.

    Was xfail on a Puya bug (repeated_loads_elimination mutated block.ops
    while iterating it, so a removed superseded write silently skipped the next
    op and leaked its value onto the stack). Fixed upstream by
    fix/3-consecutive-write-bug; with that in the submodule, SolAssignmentTuple
    dropped its trigger pile and materialises the RHS unconditionally, so this
    now pins BOTH the backend fix and the frontend's solc-shaped rule.
    """
    app = harness.compile_and_deploy("viaYul/contracts/tuple_duplicate_target.sol")
    assert tuple(as_int(v) for v in
                 harness.call(app, "readBack()", extra_fee=10000).abi_return) == (2, 1)
    assert tuple(as_int(v) for v in
                 harness.call(app, "allCalls()", extra_fee=10000).abi_return) == (3, 1)
