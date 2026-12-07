"""Tests for the getters category."""

from framework import as_int, as_signed_int
from framework.revert import Panic


def test_array_mapping_struct(harness):
    app = harness.compile_and_deploy('getters/contracts/array_mapping_struct.sol')
    r = harness.call(app, 'm(uint256,uint256)', 0, 0)
    assert tuple(as_int(x) for x in r.abi_return) == (0x00, 0x00,)
    r = harness.call(app, 'm(uint256,uint256)', 1, 0)
    assert tuple(as_int(x) for x in r.abi_return) == (1, 2,)
    r = harness.call(app, 'm(uint256,uint256)', 1, 1)
    assert tuple(as_int(x) for x in r.abi_return) == (3, 4,)
    r = harness.call(app, 'm(uint256,uint256)', 1, 2)
    assert tuple(as_int(x) for x in r.abi_return) == (0x00, 0x00,)
    r = harness.call(app, 'n(uint256,uint256)', 0, 0)
    assert tuple(as_int(x) for x in r.abi_return) == (0x00, 0x00,)
    r = harness.call(app, 'n(uint256,uint256)', 1, 0)
    assert tuple(as_int(x) for x in r.abi_return) == (7, 8,)
    r = harness.call(app, 'n(uint256,uint256)', 1, 1)
    assert tuple(as_int(x) for x in r.abi_return) == (9, 0x0a,)
    r = harness.call(app, 'n(uint256,uint256)', 1, 2)
    assert tuple(as_int(x) for x in r.abi_return) == (0x00, 0x00,)

def test_arrays(harness):
    """getters/contracts/arrays.sol — `uint8[][2] public a; a[1].push(N)`
    auto-getter. The 2D state-array `arr[i].push()` codegen now unwraps
    inner StateGet inside the IndexExpression chain so puya accepts the
    write target.
    """
    app = harness.compile_and_deploy("getters/contracts/arrays.sol")
    # a(uint, uint): 0, 0 -> out of bounds (a[0] is empty)
    assert harness.call(app, "a(uint256,uint256)", 0, 0, expect_revert=Panic(0x32)).reverted
    # a(uint, uint): 1, 0 -> 3
    assert as_int(harness.call(app, "a(uint256,uint256)", 1, 0).abi_return) == 3
    # a(uint, uint): 1, 1 -> 4
    assert as_int(harness.call(app, "a(uint256,uint256)", 1, 1).abi_return) == 4
    # a(uint, uint): 2, 0 -> out of bounds (static array has only 2 elements)
    assert harness.call(app, "a(uint256,uint256)", 2, 0, expect_revert=Panic(0x32)).reverted

def test_bytes(harness):
    app = harness.compile_and_deploy("getters/contracts/bytes.sol")
    # Public bytes state-var getter returns the raw bytes value.
    assert bytes(harness.call(app, "b()").abi_return) == b"abc"

def test_mapping(harness):
    app = harness.compile_and_deploy("getters/contracts/mapping.sol")
    # x(uint256,uint256): 1, 2 -> 3
    assert as_int(harness.call(app, "x(uint256,uint256)", 1, 2).abi_return) == 3
    # x(uint256,uint256): 0, 0 -> 0
    assert as_int(harness.call(app, "x(uint256,uint256)", 0, 0).abi_return) == 0

def test_mapping_array_struct(harness):
    app = harness.compile_and_deploy("getters/contracts/mapping_array_struct.sol")
    # m(uint256,uint256): 0, 0 -> FAILURE
    harness.call(app, "m(uint256,uint256)", 0, 0, expect_revert=Panic(0x32))
    # m(uint256,uint256): 1, 0 -> 1, 2
    r = harness.call(app, "m(uint256,uint256)", 1, 0)
    assert tuple(as_int(x) for x in r.abi_return) == (1, 2)
    # m(uint256,uint256): 1, 1 -> 3, 4
    r = harness.call(app, "m(uint256,uint256)", 1, 1)
    assert tuple(as_int(x) for x in r.abi_return) == (3, 4)
    # m(uint256,uint256): 1, 2 -> FAILURE
    harness.call(app, "m(uint256,uint256)", 1, 2, expect_revert=Panic(0x32))
    # n(uint256,uint256): 0, 0 -> 0x00, 0x00
    r = harness.call(app, "n(uint256,uint256)", 0, 0)
    assert tuple(as_int(x) for x in r.abi_return) == (0, 0)
    # n(uint256,uint256): 1, 0 -> 7, 8
    r = harness.call(app, "n(uint256,uint256)", 1, 0)
    assert tuple(as_int(x) for x in r.abi_return) == (7, 8)
    # n(uint256,uint256): 1, 1 -> 9, 0x0a
    r = harness.call(app, "n(uint256,uint256)", 1, 1)
    assert tuple(as_int(x) for x in r.abi_return) == (9, 10)
    # n(uint256,uint256): 1, 2 -> 0x00, 0x00
    r = harness.call(app, "n(uint256,uint256)", 1, 2)
    assert tuple(as_int(x) for x in r.abi_return) == (0, 0)

def test_mapping_of_string(harness):
    app = harness.compile_and_deploy("getters/contracts/mapping_of_string.sol")
    # Public mapping getter `x(key, index)` returns x[key][index].
    assert as_int(harness.call(app, "x(string,uint256)", "abc", 0).abi_return) == 1
    assert as_int(harness.call(app, "x(string,uint256)", "abc", 1).abi_return) == 2
    assert as_int(harness.call(app, "x(string,uint256)", "abc", 2).abi_return) == 3
    assert as_int(harness.call(app, "x(string,uint256)", "def", 0).abi_return) == 0
    assert as_int(harness.call(app, "x(string,uint256)", "def", 1).abi_return) == 9
    assert as_int(harness.call(app, "x(string,uint256)", "def", 2).abi_return) == 0


def test_mapping_to_struct(harness):
    app = harness.compile_and_deploy("getters/contracts/mapping_to_struct.sol")
    # x(uint256,uint256): 1, 2 -> 3, 4, 5, 6
    r = harness.call(app, "x(uint256,uint256)", 1, 2)
    assert tuple(as_int(x) for x in r.abi_return) == (3, 4, 5, 6)
    # x(uint256,uint256): 0, 0 -> 0x00, 0x00, 0x00, 0x00
    r = harness.call(app, "x(uint256,uint256)", 0, 0)
    assert tuple(as_int(x) for x in r.abi_return) == (0, 0, 0, 0)

def test_mapping_with_names(harness):
    app = harness.compile_and_deploy("getters/contracts/mapping_with_names.sol")
    # x(uint256,uint256): 1, 2 -> 3
    assert as_int(harness.call(app, "x(uint256,uint256)", 1, 2).abi_return) == 3
    # x(uint256,uint256): 0, 0 -> 0
    assert as_int(harness.call(app, "x(uint256,uint256)", 0, 0).abi_return) == 0

def test_string_and_bytes(harness):
    app = harness.compile_and_deploy("getters/contracts/string_and_bytes.sol")
    # Public string/bytes state-var getters. algosdk decodes string as str
    # and bytes as list[int].
    assert harness.call(app, "a()").abi_return == "hello world"
    assert harness.call(app, "b()").abi_return == "ABCD"
    assert bytes(harness.call(app, "c()").abi_return) == b"\xff\x07\x7f\xff"
    assert harness.call(app, "d()").abi_return == "abcd"

def test_struct_with_bytes(harness):
    app = harness.compile_and_deploy("getters/contracts/struct_with_bytes.sol")
    # Public struct getter for S{a, b, ... } returns the value-type fields
    # (a, b) — the mapping/array fields don't appear in the auto-generated getter.
    r = harness.call(app, "s()")
    assert as_int(r.abi_return[0]) == 7
    assert bytes(r.abi_return[1]) == b"abc"


def test_struct_with_bytes_simple(harness):
    app = harness.compile_and_deploy("getters/contracts/struct_with_bytes_simple.sol")
    r = harness.call(app, "s()")
    assert as_int(r.abi_return[0]) == 7
    assert bytes(r.abi_return[1]) == b"abc"

def test_transient_value_types(harness):
    app = harness.compile_and_deploy("getters/contracts/transient_value_types.sol")
    # x() -> 0
    assert as_int(harness.call(app, "x()").abi_return) == 0
    # f() -> -1
    r = harness.call(app, "f()")
    assert as_int(r.abi_return) in (-1, 115792089237316195423570985008687907853269984665640564039457584007913129639935)
    # x() -> 0
    assert as_int(harness.call(app, "x()").abi_return) == 0

def test_transient_value_types_multi_frame_call(harness):
    """getters/contracts/transient_value_types_multi_frame_call.sol

    Signed int8 returns surface as uint256-encoded two's complement
    (our ABI surfacing uses ARC4UIntN(256)); algokit decodes that as a
    biguint. Use `as_signed_int` to reinterpret the top bit as the
    sign.
    """
    app = harness.compile_and_deploy('getters/contracts/transient_value_types_multi_frame_call.sol')
    assert as_int(harness.call(app, 'x()').abi_return) == 0
    r = harness.call(app, 'f()')
    assert as_signed_int(r.abi_return) == -2
    r = harness.call(app, 'h()')
    assert as_signed_int(r.abi_return) == -1
    assert as_int(harness.call(app, 'x()').abi_return) == 0

def test_value_types(harness):
    """getters/contracts/value_types.sol (EVM profile: `i` is an address packed beside `h`)"""
    from framework.evm import EVM, evm_call
    app = harness.compile_and_deploy("getters/contracts/value_types.sol", extra_args=EVM)
    assert evm_call(harness, app, "a()") == (3,)
    assert evm_call(harness, app, "b()") == (4,)
    assert evm_call(harness, app, "c()") == (5,)
    assert evm_call(harness, app, "d()") == (6,)
    # Fixed-byte getters: bytes1 / bytes20 / bytes32 return their raw bytes.
    assert evm_call(harness, app, "e()", returns=["bytes1"]) == (b"\x7f",)
    assert evm_call(harness, app, "f()", returns=["bytes20"]) == (bytes.fromhex("6465616462656566313564656164000000000010"),)
    assert evm_call(harness, app, "g()", returns=["bytes32"]) == (
        bytes.fromhex("6465616462656566313564656164000000000000000000000000000000000010"),)
    assert evm_call(harness, app, "h()", returns=["bool"]) == (True,)
    assert int(evm_call(harness, app, "i()", returns=["address"])[0], 16) == 0x5555555555555555555555555555555555555555
