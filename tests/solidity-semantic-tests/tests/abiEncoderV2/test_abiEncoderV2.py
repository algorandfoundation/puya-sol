"""Tests for the abiEncoderV2 category."""
import pytest
from eth_abi import encode as evm_encode

from framework import as_int, arc4_encode, arc4_selector
from framework.evm import EVM, replay_expectation_lines
from framework import rpad
from framework.revert import Panic, RawRevert


@pytest.mark.needs_promotion("by reference test_uint256() takes 197,943 opcodes and 38 inner calls (54,549 promoted): more than a group supplies")
def test_abi_encode_calldata_slice(harness):
    app = harness.compile_and_deploy("abiEncoderV2/contracts/abi_encode_calldata_slice.sol")
    # test_bytes() ->
    r = harness.call(app, "test_bytes()")
    # (void return — call succeeding is the assertion)
    # test_uint256() ->
    harness.call(app, "test_uint256()")
    # (void return — call succeeding is the assertion)

def test_abi_encode_empty_string_v2(harness):
    app = harness.compile_and_deploy("abiEncoderV2/contracts/abi_encode_empty_string_v2.sol")
    # f() -> 0x40, 0xa0, 0x40, 0x20, 0x0, 0x0
    r = harness.call(app, "f()")
    encoded, packed = r.abi_return
    assert bytes(encoded) == evm_encode(["string"], [""])
    assert bytes(packed) == b""

def test_abi_encode_rational_v2(harness):
    app = harness.compile_and_deploy("abiEncoderV2/contracts/abi_encode_rational_v2.sol")
    expected = evm_encode(["uint8", "int8"], [1, -2])
    assert bytes(harness.call(app, "f()").abi_return) == expected


def test_abi_encode_v2(harness):
    app = harness.compile_and_deploy("abiEncoderV2/contracts/abi_encode_v2.sol")
    # f0() = abi.encode() — empty bytes.
    assert bytes(harness.call(app, "f0()").abi_return) == b""
    # f1() = abi.encode(1, 2).
    assert bytes(harness.call(app, "f1()").abi_return) == evm_encode(
        ["uint8", "uint8"], [1, 2])
    # f2()/f3() = abi.encode(1, "abc", 2).
    expected_f2 = evm_encode(["uint8", "string", "uint8"], [1, "abc", 2])
    assert bytes(harness.call(app, "f2()").abi_return) == expected_f2
    assert bytes(harness.call(app, "f3()").abi_return) == expected_f2
    # f4() = abi.encode(1, "abc", S{a:7, b:[2,3]}, 2); struct S = (uint256, uint256[]).
    expected_f4 = evm_encode(
        ["uint8", "string", "(uint256,uint256[])", "uint8"],
        [1, "abc", (7, [2, 3]), 2])
    assert bytes(harness.call(app, "f4()").abi_return) == expected_f4

def test_abi_encode_v2_in_function_inherited_in_v1_contract(harness):
    app = harness.compile_and_deploy('abiEncoderV2/contracts/abi_encode_v2_in_function_inherited_in_v1_contract.sol')
    assert as_int(harness.call(app, 'test()').abi_return) == 77

def test_abi_encode_v2_in_modifier_used_in_v1_contract(harness):
    app = harness.compile_and_deploy("abiEncoderV2/contracts/abi_encode_v2_in_modifier_used_in_v1_contract.sol")
    # test() -> 5, 10
    r = harness.call(app, "test()")
    assert tuple(as_int(x) for x in r.abi_return) == (5, 10)

def test_abi_encoder_v2_head_overflow_with_static_array_cleanup_bug(harness):
    app = harness.compile_and_deploy("abiEncoderV2/contracts/abi_encoder_v2_head_overflow_with_static_array_cleanup_bug.sol")
    # f takes (bool, (bytes, uint256[3]), bytes32[2]).
    inner = (b"b", [11, 12, 13])
    bytes32_a = b"abcd" + b"\x00" * 28
    bytes32_b = b"\x00" * 32
    harness.call(app, "f(bool,(bytes,uint256[3]),bytes32[2])", True, inner, [bytes32_a, bytes32_b])

def test_bool_out_of_bounds(harness):
    """abiEncoderV2/contracts/bool_out_of_bounds.sol

    The dirty-byte cases (passing 0x000000 / 0xffffff for a bool arg)
    aren't reachable through algosdk's ARC4 bool encoder: the ARC-4 calls
    take the canonical True/False values, the dirty lines run under the EVM ABI.
    """
    app = harness.compile_and_deploy("abiEncoderV2/contracts/bool_out_of_bounds.sol")
    assert harness.call(app, "f(bool)", True).abi_return is True
    assert harness.call(app, "f(bool)", False).abi_return is False
    # Every expectation line with solc's calldata, under the EVM ABI: an ARC-4 argument cannot be dirty,
    # truncated or out of place.
    evm = harness.compile_and_deploy("abiEncoderV2/contracts/bool_out_of_bounds.sol", extra_args=EVM)
    replay_expectation_lines(harness, evm, [
        ("f(bool)", (1,), (1,)),
        ("f(bool)", (0,), (0,)),
        ("f(bool)", (0x000000,), (0,)),
        ("f(bool)", (0xffffff,), None),
    ], extra_fee=100_000, budget_pool=12)

def test_byte_arrays(harness):
    app = harness.compile_and_deploy("abiEncoderV2/contracts/byte_arrays.sol")
    # f(a, b, c) returns (a, len(b), b[3], c).
    for sig in ("f(uint256,bytes,uint256)", "f_external(uint256,bytes,uint256)"):
        r = harness.call(app, sig, 6, b"abcdefg", 9)
        assert as_int(r.abi_return[0]) == 6
        assert as_int(r.abi_return[1]) == 7
        assert bytes(r.abi_return[2]) == b"d"
        assert as_int(r.abi_return[3]) == 9

def test_calldata_array(harness):
    app = harness.compile_and_deploy("abiEncoderV2/contracts/calldata_array.sol")
    # f takes uint256[][1] — a length-1 static array of dynamic uint256 arrays.
    for inner in ([], [42], [421, 422, 423, 424, 425, 426, 427, 428]):
        r = harness.call(app, "f(uint256[][1])", [inner])
        assert r.abi_return is True

def test_calldata_array_dynamic(harness):
    app = harness.compile_and_deploy("abiEncoderV2/contracts/calldata_array_dynamic.sol")
    # f / g = abi.encode(uint256[]).
    expected_u = evm_encode(["uint256[]"], [[23, 42, 87]])
    assert bytes(harness.call(app, "f(uint256[])", [23, 42, 87]).abi_return) == expected_u
    assert bytes(harness.call(app, "g(uint256[])", [23, 42, 87]).abi_return) == expected_u
    expected_u8 = evm_encode(["uint8[]"], [[23, 42, 87]])
    assert bytes(harness.call(app, "h(uint8[])", [23, 42, 87]).abi_return) == expected_u8
    assert bytes(harness.call(app, "i(uint8[])", [23, 42, 87]).abi_return) == expected_u8
    # j / k = abi.encode(bytes).
    assert bytes(harness.call(app, "j(bytes)", bytes.fromhex("123456")).abi_return) == evm_encode(["bytes"], [bytes.fromhex("123456")])
    assert bytes(harness.call(app, "k(bytes)", bytes.fromhex("ab33ff")).abi_return) == evm_encode(["bytes"], [bytes.fromhex("ab33ff")])
    # Every expectation line with solc's calldata, under the EVM ABI: an ARC-4 argument cannot be dirty,
    # truncated or out of place.
    evm = harness.compile_and_deploy("abiEncoderV2/contracts/calldata_array_dynamic.sol", extra_args=EVM)
    replay_expectation_lines(harness, evm, [
        ("f(uint256[])", (32, 3, 23, 42, 87), (32, 160, 32, 3, 23, 42, 87)),
        ("g(uint256[])", (32, 3, 23, 42, 87), (32, 160, 32, 3, 23, 42, 87)),
        ("h(uint8[])", (32, 3, 23, 42, 87), (32, 160, 32, 3, 23, 42, 87)),
        ("i(uint8[])", (32, 3, 23, 42, 87), (32, 160, 32, 3, 23, 42, 87)),
        ("h(uint8[])", (32, 3, 0xFF23, 0x1242, 0xAB87), None),
        ("i(uint8[])", (32, 3, 0xAB23, 0x1242, 0xFF87), None),
        ("j(bytes)", (32, 3, bytes.fromhex("123456")), (32, 96, 32, 3, rpad(bytes.fromhex("123456")))),
        ("k(bytes)", (32, 3, bytes.fromhex("AB33FF")), (32, 96, 32, 3, rpad(bytes.fromhex("AB33FF")))),
    ], extra_fee=100_000, budget_pool=12)

def test_calldata_array_dynamic_index_access(harness):
    app = harness.compile_and_deploy("abiEncoderV2/contracts/calldata_array_dynamic_index_access.sol")
    harness.call(app, "f(uint256[])", [42, 23, 87])
    harness.call(app, "g(uint256[][2],uint256)", [[42, 23, 87], [11, 13, 17, 17]], 0)
    harness.call(app, "g(uint256[][2],uint256)", [[42, 23, 87], [11, 13, 17, 17]], 1)
    harness.call(app, "h(uint8[])", [42, 23, 87])
    harness.call(app, "i(uint8[][2],uint256)", [[42, 23, 87], [11, 13, 17, 17]], 0)
    harness.call(app, "i(uint8[][2],uint256)", [[42, 23, 87], [11, 13, 17, 17]], 1)
    harness.call(app, "j(bytes)", bytes.fromhex("ab11ff"))
    harness.call(app, "k(bytes[2],uint256)", [bytes.fromhex("ab11ff"), bytes.fromhex("ff791432")], 0)
    harness.call(app, "k(bytes[2],uint256)", [bytes.fromhex("ab11ff"), bytes.fromhex("ff791432")], 1)

def test_calldata_array_dynamic_static_dynamic(harness):
    app = harness.compile_and_deploy('abiEncoderV2/contracts/calldata_array_dynamic_static_dynamic.sol')
    r = harness.call(app, 'g()')
    harness.call(app, 'h()')

def test_calldata_array_dynamic_static_in_library(harness):
    app = harness.compile_and_deploy("abiEncoderV2/contracts/calldata_array_dynamic_static_in_library.sol")
    # f returns (uint256[], uint256[1]) — round-trips its args through L.g.
    r = harness.call(app, "f(uint256[],uint256[1])", [0xff], [0xffff])
    assert [as_int(x) for x in r.abi_return[0]] == [0xff]
    assert [as_int(x) for x in r.abi_return[1]] == [0xffff]

def test_calldata_array_dynamic_static_short_decode(harness):
    app = harness.compile_and_deploy("abiEncoderV2/contracts/calldata_array_dynamic_static_short_decode.sol")
    # Valid: arr=[[[],[]]] — one outer with a static-2 of two empty inners.
    harness.call(app, "f(uint256[][2][])", [[[], []]])
    # Every expectation line with solc's calldata, under the EVM ABI: an ARC-4 argument cannot be dirty,
    # truncated or out of place.
    evm = harness.compile_and_deploy(
        "abiEncoderV2/contracts/calldata_array_dynamic_static_short_decode.sol", extra_args=EVM)
    replay_expectation_lines(harness, evm, [
        ("f(uint256[][2][])", (0x20, 0x01, 0x20, 0x40, 0x60, 0x00, 0x00), (23,)),
        ("f(uint256[][2][])", (0x20, 0x01, 0x20, 0x00, 0x00), (23,)),
        ("f(uint256[][2][])", (0x20, 0x01, 0x20, 0x00), None),
    ], extra_fee=100_000, budget_pool=12)

def test_calldata_array_dynamic_static_short_reencode(harness):
    app = harness.compile_and_deploy("abiEncoderV2/contracts/calldata_array_dynamic_static_short_reencode.sol")
    assert as_int(harness.call(app, "g(uint256[][2][])", [[[], []]]).abi_return) == 42
    # Every expectation line with solc's calldata, under the EVM ABI: an ARC-4 argument cannot be dirty,
    # truncated or out of place.
    evm = harness.compile_and_deploy(
        "abiEncoderV2/contracts/calldata_array_dynamic_static_short_reencode.sol", extra_args=EVM)
    replay_expectation_lines(harness, evm, [
        ("g(uint256[][2][])", (0x20, 0x01, 0x20, 0x40, 0x60, 0x00, 0x00), (42,)),
        ("g(uint256[][2][])", (0x20, 0x01, 0x20, 0x00, 0x00), (42,)),
        ("g(uint256[][2][])", (0x20, 0x01, 0x20, 0x00), None),
    ], extra_fee=100_000, budget_pool=12)

def test_calldata_array_function_types(harness):
    app = harness.compile_and_deploy("abiEncoderV2/contracts/calldata_array_function_types.sol")
    # g(bool): false -> 23, 37, 71
    r = harness.call(app, "g(bool)", False)
    assert tuple(as_int(x) for x in r.abi_return) == (23, 37, 71)
    # g(bool): true -> 23, 37, 71
    r = harness.call(app, "g(bool)", True)
    assert tuple(as_int(x) for x in r.abi_return) == (23, 37, 71)

def test_calldata_array_multi_dynamic(harness):
    app = harness.compile_and_deploy("abiEncoderV2/contracts/calldata_array_multi_dynamic.sol")
    arr = [[13, 17, 23], [27, 31, 37, 41]]
    harness.call(app, "f(uint256[][])", arr)
    harness.call(app, "g(uint256[][])", arr)
    harness.call(app, "h(uint8[][])", arr)
    harness.call(app, "i(uint8[][])", arr)
    bytes_arr = [bytes.fromhex("131723"), bytes.fromhex("27313741")]
    harness.call(app, "j(bytes[])", bytes_arr)
    harness.call(app, "k(bytes[])", bytes_arr)

def test_calldata_array_short(harness):
    """abiEncoderV2/contracts/calldata_array_short.sol — EVM-flat calldata
    corruption test. ARC4 enforces the correct shape at encode time, so
    the ARC-4 call checks the empty array and the "stride mismatch" lines
    run under the EVM ABI."""
    app = harness.compile_and_deploy("abiEncoderV2/contracts/calldata_array_short.sol")
    harness.call(app, "f(uint256[])", [])
    # Every expectation line with solc's calldata, under the EVM ABI: an ARC-4 argument cannot be dirty,
    # truncated or out of place.
    evm = harness.compile_and_deploy("abiEncoderV2/contracts/calldata_array_short.sol", extra_args=EVM)
    replay_expectation_lines(harness, evm, [
        ("f(uint256[])", (0x20, 0), ()),
        ("f(uint256[])", (0x20, 1), None),
        ("f(uint256[])", (0x20, 2), None),
    ], extra_fee=100_000, budget_pool=12)

def test_calldata_array_short_no_revert_string(harness):
    """abiEncoderV2/contracts/calldata_array_short_no_revert_string.sol — see above."""
    app = harness.compile_and_deploy("abiEncoderV2/contracts/calldata_array_short_no_revert_string.sol")
    harness.call(app, "f(uint256[])", [])
    # Every expectation line with solc's calldata, under the EVM ABI: an ARC-4 argument cannot be dirty,
    # truncated or out of place.
    evm = harness.compile_and_deploy("abiEncoderV2/contracts/calldata_array_short_no_revert_string.sol", extra_args=EVM)
    replay_expectation_lines(harness, evm, [
        ("f(uint256[])", (0x20, 0), ()),
        ("f(uint256[])", (0x20, 1), None),
        ("f(uint256[])", (0x20, 2), None),
    ], extra_fee=100_000, budget_pool=12)

def test_calldata_array_static(harness):
    app = harness.compile_and_deploy("abiEncoderV2/contracts/calldata_array_static.sol")
    expected_u = evm_encode(["uint256[3]"], [[23, 42, 87]])
    assert bytes(harness.call(app, "f(uint256[3])", [23, 42, 87]).abi_return) == expected_u
    assert bytes(harness.call(app, "g(uint256[3])", [23, 42, 87]).abi_return) == expected_u
    expected_u8 = evm_encode(["uint8[3]"], [[23, 42, 87]])
    assert bytes(harness.call(app, "h(uint8[3])", [23, 42, 87]).abi_return) == expected_u8
    assert bytes(harness.call(app, "i(uint8[3])", [23, 42, 87]).abi_return) == expected_u8
    # Every expectation line with solc's calldata, under the EVM ABI: an ARC-4 argument cannot be dirty,
    # truncated or out of place.
    evm = harness.compile_and_deploy("abiEncoderV2/contracts/calldata_array_static.sol", extra_args=EVM)
    replay_expectation_lines(harness, evm, [
        ("f(uint256[3])", (23, 42, 87), (32, 96, 23, 42, 87)),
        ("g(uint256[3])", (23, 42, 87), (32, 96, 23, 42, 87)),
        ("h(uint8[3])", (23, 42, 87), (32, 96, 23, 42, 87)),
        ("i(uint8[3])", (23, 42, 87), (32, 96, 23, 42, 87)),
        ("h(uint8[3])", (0xFF23, 0x1242, 0xAB87), None),
        ("i(uint8[3])", (0xAB23, 0x1242, 0xFF87), None),
    ], extra_fee=100_000, budget_pool=12)

def test_calldata_array_static_dynamic_static(harness):
    app = harness.compile_and_deploy("abiEncoderV2/contracts/calldata_array_static_dynamic_static.sol")
    # Inside f, msg.data is f's own calldata (ARC-4: routed selector ++ ARC-4 arguments),
    # also when f is reached through this.f().
    for sig, arg, callers in (("f(uint8[1][][1])", [[[42]]], ("g", "h")),
                              ("f2(uint256[2][][2])", [[[0x42, 0x142]], [[0x10042, 0x10142]]], ("i", "j"))):
        calldata = arc4_selector(sig + "byte[]") + arc4_encode(sig[sig.index("(") + 1:-1], arg)
        assert bytes(harness.call(app, sig, arg).abi_return) == calldata
        for name in callers:
            assert bytes(harness.call(app, f"{name}()").abi_return) == calldata

def test_calldata_array_static_index_access(harness):
    app = harness.compile_and_deploy("abiEncoderV2/contracts/calldata_array_static_index_access.sol")
    a3 = [23, 42, 87]
    a3x2 = [[23, 42, 87], [123, 142, 187]]
    harness.call(app, "f(uint256[3])", a3)
    harness.call(app, "g(uint256[3][2],uint256)", a3x2, 0)
    harness.call(app, "g(uint256[3][2],uint256)", a3x2, 1)
    harness.call(app, "h(uint8[3])", a3)
    harness.call(app, "i(uint8[3][2],uint256)", a3x2, 0)
    harness.call(app, "i(uint8[3][2],uint256)", a3x2, 1)

def test_calldata_array_struct_dynamic(harness):
    app = harness.compile_and_deploy("abiEncoderV2/contracts/calldata_array_struct_dynamic.sol")
    # arr = [S{ [17,42,23] }] — one outer with one struct containing a dyn-array.
    arg = [([17, 42, 23],)]
    harness.call(app, "f((uint256[])[])", arg)
    harness.call(app, "g((uint256[])[])", arg)

def test_calldata_array_two_dynamic(harness):
    app = harness.compile_and_deploy("abiEncoderV2/contracts/calldata_array_two_dynamic.sol")
    sig = "f(uint256[],uint256[],bool)"
    sig2 = "g(uint256[],uint256[],bool)"
    a, b = [23, 42, 87], [51, 72]
    harness.call(app, sig, a, b, True)
    harness.call(app, sig, a, b, False)
    harness.call(app, sig2, a, b, True)
    harness.call(app, sig2, a, b, False)

def test_calldata_array_two_static(harness):
    app = harness.compile_and_deploy("abiEncoderV2/contracts/calldata_array_two_static.sol")
    # The function picks one of the two static arrays based on the bool and
    # returns its abi.encode. True → uint256[3] = [23, 42, 87] (3 words),
    # False → uint256[2] = [51, 72] (2 words).
    expected_true = b"".join(v.to_bytes(32, "big") for v in (23, 42, 87))
    expected_false = b"".join(v.to_bytes(32, "big") for v in (51, 72))
    for sig in ("f(uint256[3],uint256[2],bool)", "g(uint256[3],uint256[2],bool)"):
        assert bytes(harness.call(app, sig, [23, 42, 87], [51, 72], True).abi_return) == expected_true
        assert bytes(harness.call(app, sig, [23, 42, 87], [51, 72], False).abi_return) == expected_false

def test_calldata_dynamic_array_to_memory(harness):
    app = harness.compile_and_deploy("abiEncoderV2/contracts/calldata_dynamic_array_to_memory.sol")
    harness.call(app, "f(uint256[][])", [[5, 6], [7, 8]])
    harness.call(app, "g(uint256[][][])", [[[5, 6], [7, 8]]])
    harness.call(app, "h(uint256[2][][])", [[[5, 6], [7, 8]]])
    # Every expectation line with solc's calldata, under the EVM ABI: an ARC-4 argument cannot be dirty,
    # truncated or out of place.
    evm = harness.compile_and_deploy("abiEncoderV2/contracts/calldata_dynamic_array_to_memory.sol", extra_args=EVM)
    replay_expectation_lines(harness, evm, [
        ("f(uint256[][])", (0x20, 2, 0x40, 0xa0, 2, 5, 6, 2, 7, 8), (0x20, 2, 0x40, 0xa0, 2, 5, 6, 2, 7, 8)),
        ("f(uint256[][])", (0x20, 2, 0x40, 0xa0, 2, 5, 6, 2, 7, 8, 9), (0x20, 2, 0x40, 0xa0, 2, 5, 6, 2, 7, 8)),
        ("f(uint256[][])", (0x20, 2, 0x40, 0xa0, 2, 5, 6, 3, 7, 8), None),
        ("g(uint256[][][])", (0x20, 2, 0x40, 0x60, 0, 2, 0x40, 0xa0, 2, 5, 6, 2, 7, 8), (0x20, 2, 0x40, 0x60, 0, 2,
         0x40, 0xa0, 2, 5, 6, 2, 7, 8)),
        ("g(uint256[][][])", (0x20, 2, 0x40, 0x60, 0, 2, 0x40, 0xa0, 2, 5, 6, 2, 7), None),
        ("h(uint256[2][][])", (0x20, 2, 0x40, 0x60, 0, 2, 5, 6, 7, 8), (0x20, 2, 0x40, 0x60, 0, 2, 5, 6, 7, 8)),
        ("h(uint256[2][][])", (0x20, 2, 0x40, 0x60, 0, 2, 5, 6, 7, 8, 9), (0x20, 2, 0x40, 0x60, 0, 2, 5, 6, 7, 8)),
        ("h(uint256[2][][])", (0x20, 2, 0x40, 0x60, 0, 2, 5, 6, 7), None),
    ], extra_fee=100_000, budget_pool=12)

def test_calldata_nested_array_reencode(harness):
    app = harness.compile_and_deploy("abiEncoderV2/contracts/calldata_nested_array_reencode.sol")
    # Canonical inputs under ARC-4; the stride-corruption lines run under the EVM ABI below.
    harness.call(app, "f(uint256[][])", [[]])
    harness.call(app, "g(uint8[][][])", [[[10], [11, 12]], []])
    harness.call(app, "h(uint16[][2][])", [[[10], [11, 12]]])
    harness.call(app, "i(uint16[][][1])", [[[10], [11, 12]]])
    harness.call(app, "j(uint16[2][][])", [[[10, 11]], [[12, 13], [14, 15]]])
    # Every expectation line with solc's calldata, under the EVM ABI: an ARC-4 argument cannot be dirty,
    # truncated or out of place.
    evm = harness.compile_and_deploy("abiEncoderV2/contracts/calldata_nested_array_reencode.sol", extra_args=EVM)
    replay_expectation_lines(harness, evm, [
        ("f(uint256[][])", (0x20, 1, 0x20, 0), (0x20, 0x80, 0x20, 1, 0x20, 0)),
        ("f(uint256[][])", (0x20, 1, 0x20, 1), None),
        ("f(uint256[][])", (0x20, 1, 0x20, 2), None),
        ("f(uint256[][])", (0x20, 1, 0x20, 3), None),
        ("g(uint8[][][])", (0x20, 2, 0x40, 0x0140, 2, 0x40, 0x80, 1, 10, 2, 11, 12, 0), (0x20, 0x01a0, 0x20, 2, 0x40,
         0x0140, 2, 0x40, 0x80, 1, 10, 2, 11, 12, 0)),
        ("g(uint8[][][])", (0x20, 2, 0x40, 0x0140, 2, 0x40, 0x80, 1, 10, 2, 11, 12), None),
        ("g(uint8[][][])", (0x20, 2, 0x40, 0x0140, 2, 0x40, 0x80, 1, 10, 2, 11, 12, 1, 0x20, 0), (0x20, 0x01e0, 0x20,
         2, 0x40, 0x0140, 2, 0x40, 0x80, 1, 10, 2, 11, 12, 1, 0x20, 0)),
        ("g(uint8[][][])", (0x20, 2, 0x40, 0x0140, 2, 0x40, 0x80, 1, 10, 2, 11, 12, 1, 0x20, 0, 1), (0x20, 0x01e0,
         0x20, 2, 0x40, 0x0140, 2, 0x40, 0x80, 1, 10, 2, 11, 12, 1, 0x20, 0)),
        ("h(uint16[][2][])", (0x20, 2, 0x40, 0x0120, 0x40, 0x80, 1, 10, 2, 11, 12, 0x40, 0x60, 0, 1, 13), (0x20,
         0x0200, 0x20, 2, 0x40, 288, 0x40, 0x80, 1, 10, 2, 11, 12, 0x40, 0x60, 0, 1, 13)),
        ("h(uint16[][2][])", (0x20, 2, 0x40, 0x0120, 0x40, 0x80, 1, 10, 2, 11, 12, 0x40, 0x60, 0, 1), None),
        ("i(uint16[][][1])", (0x20, 0x20, 2, 0x40, 0x80, 1, 10, 2, 11, 12), (0x20, 0x0140, 0x20, 0x20, 2, 0x40, 0x80,
         1, 10, 2, 11, 12)),
        ("i(uint16[][][1])", (0x20, 0x20, 2, 0x40, 0x80, 1, 10, 2, 11), None),
        ("j(uint16[2][][])", (0x20, 2, 0x40, 0xa0, 1, 0x0a, 11, 2, 12, 13, 14, 15), (0x20, 0x0180, 0x20, 2, 0x40, 0xa0,
         1, 10, 11, 2, 12, 13, 14, 15)),
        ("j(uint16[2][][])", (0x20, 2, 0x40, 0xa0, 1, 0x0a, 11, 2, 12, 13, 14), None),
    ], extra_fee=100_000, budget_pool=12)

def test_calldata_nested_array_static_reencode(harness):
    app = harness.compile_and_deploy("abiEncoderV2/contracts/calldata_nested_array_static_reencode.sol")
    # Each overload has the same name `f` differentiated by signature.
    harness.call(app, "f(uint256[3][])", [[1, 2, 3]])
    harness.call(app, "f(uint256[][3])", [[1], [2], [3]])
    harness.call(app, "f(uint256[2][2])", [[1, 2], [3, 4]])
    # Every expectation line with solc's calldata, under the EVM ABI: an ARC-4 argument cannot be dirty,
    # truncated or out of place.
    evm = harness.compile_and_deploy("abiEncoderV2/contracts/calldata_nested_array_static_reencode.sol", extra_args=EVM)
    replay_expectation_lines(harness, evm, [
        ("f(uint256[3][])", (0x20, 1, 0x01), None),
        ("f(uint256[3][])", (0x20, 1, 0x01, 0x02), None),
        ("f(uint256[3][])", (0x20, 1, 0x01, 0x02, 0x03), ()),
        ("f(uint256[][3])", (0x20, 0x60, 0x60, 0x60, 3, 0x01), None),
        ("f(uint256[][3])", (0x20, 0x60, 0x60, 0x60, 3, 0x01, 0x02), None),
        ("f(uint256[][3])", (0x20, 0x60, 0x60, 0x60, 3, 0x01, 0x02, 0x03), ()),
        ("f(uint256[2][2])", (0x01,), None),
        ("f(uint256[2][2])", (0x01, 0x02), None),
        ("f(uint256[2][2])", (0x01, 0x02, 0x03), None),
        ("f(uint256[2][2])", (0x01, 0x02, 0x03, 0x04), ()),
        ("f(uint256[2][2])", (0x01, 0x02, 0x03, 0x04, 0x05), ()),
    ], extra_fee=100_000, budget_pool=12)

def test_calldata_overlapped_dynamic_arrays(harness):
    """abiEncoderV2/contracts/calldata_overlapped_dynamic_arrays.sol —
    Tests EVM calldata overlap where a dyn array offset and a static array
    point at overlapping memory. On AVM ARC4 the args are serialized
    independently — no overlap is possible — so the ARC-4 calls check the
    canonical paths and the overlapping lines run under the EVM ABI."""
    app = harness.compile_and_deploy("abiEncoderV2/contracts/calldata_overlapped_dynamic_arrays.sol")
    arr, fixed = [5, 6], [1, 2]
    harness.call(app, "f_memory(uint256[],uint256[2])", arr, fixed)
    harness.call(app, "f_encode(uint256[],uint256[2])", arr, fixed)
    harness.call(app, "f_which(uint256[],uint256[2],uint256)", arr, fixed, 1)
    harness.call(app, "f_storage(uint256[],uint256[2])", arr, fixed)
    # Every expectation line with solc's calldata, under the EVM ABI: an ARC-4 argument cannot be dirty,
    # truncated or out of place.
    evm = harness.compile_and_deploy("abiEncoderV2/contracts/calldata_overlapped_dynamic_arrays.sol", extra_args=EVM)
    replay_expectation_lines(harness, evm, [
        ("f_memory(uint256[],uint256[2])", (0x20, 1, 2), (0x60, 0x01, 0x02, 1, 2)),
        ("f_memory(uint256[],uint256[2])", (0x40, 1, 2, 5, 6), (0x60, 1, 2, 2, 5, 6)),
        ("f_memory(uint256[],uint256[2])", (0x40, 1, 2, 5), None),
        ("f_encode(uint256[],uint256[2])", (0x20, 1, 2), (0x20, 0xa0, 0x60, 1, 2, 1, 2)),
        ("f_encode(uint256[],uint256[2])", (0x40, 1, 2, 5, 6), (0x20, 0xc0, 0x60, 1, 2, 2, 5, 6)),
        ("f_encode(uint256[],uint256[2])", (0x40, 1, 2, 5), None),
        ("f_which(uint256[],uint256[2],uint256)", (0x40, 1, 2, 1, 5), (0x20, 0x40, 5, 2)),
        ("f_which(uint256[],uint256[2],uint256)", (0x40, 1, 2, 1, 5, 6), (0x20, 0x40, 5, 2)),
        ("f_which(uint256[],uint256[2],uint256)", (0x40, 1, 2, 1), None),
        ("f_storage(uint256[],uint256[2])", (0x20, 1, 2), (0x20, 0x60, 0x20, 1, 2)),
        ("f_storage(uint256[],uint256[2])", (0x40, 1, 2, 5, 6), (0x20, 0x80, 0x20, 2, 5, 6)),
        ("f_storage(uint256[],uint256[2])", (0x40, 1, 2, 5), None),
    ], extra_fee=100_000, budget_pool=12)

def test_calldata_overlapped_nested_dynamic_arrays(harness):
    """abiEncoderV2/contracts/calldata_overlapped_nested_dynamic_arrays.sol —
    EVM nested-overlap test; not reachable through ARC4, whose calls check the
    canonical paths. The overlapping lines run under the EVM ABI."""
    app = harness.compile_and_deploy("abiEncoderV2/contracts/calldata_overlapped_nested_dynamic_arrays.sol")
    arr = [[1, 2], [1, 2]]
    harness.call(app, "f_memory(uint256[][])", arr)
    harness.call(app, "f_encode(uint256[][])", arr)
    harness.call(app, "f_which(uint256[][],uint256)", arr, 0)
    harness.call(app, "f_which(uint256[][],uint256)", arr, 1)
    # Every expectation line with solc's calldata, under the EVM ABI: an ARC-4 argument cannot be dirty,
    # truncated or out of place.
    evm = harness.compile_and_deploy(
        "abiEncoderV2/contracts/calldata_overlapped_nested_dynamic_arrays.sol", extra_args=EVM)
    replay_expectation_lines(harness, evm, [
        ("f_memory(uint256[][])", (0x20, 2, 0x40, 0x40, 2, 1, 2), (0x20, 2, 0x40, 0xa0, 2, 1, 2, 2, 1, 2)),
        ("f_memory(uint256[][])", (0x20, 2, 0x40, 0x60, 2, 1, 2), (0x20, 2, 0x40, 0xa0, 2, 1, 2, 1, 2)),
        ("f_memory(uint256[][])", (0x20, 2, 0, 0x60, 2, 1, 2), (0x20, 2, 0x40, 0x60, 0, 1, 2)),
        ("f_memory(uint256[][])", (0x20, 2, 0, 0x60, 2, 2, 2), None),
        ("f_encode(uint256[][])", (0x20, 2, 0x40, 0x40, 2, 1, 2), (0x20, 0x0140, 0x20, 2, 0x40, 0xa0, 2, 1, 2, 2, 1,
         2)),
        ("f_encode(uint256[][])", (0x20, 2, 0x40, 0x60, 2, 1, 2), (0x20, 0x0120, 0x20, 2, 0x40, 0xa0, 2, 1, 2, 1, 2)),
        ("f_encode(uint256[][])", (0x20, 2, 0, 0x60, 2, 1, 2), (0x20, 0xe0, 0x20, 2, 0x40, 0x60, 0, 1, 2)),
        ("f_encode(uint256[][])", (0x20, 2, 0, 0x60, 2, 2, 2), None),
        ("f_which(uint256[][],uint256)", (0x40, 0, 2, 0x40, 0x40, 2, 1, 2), (0x20, 2, 1, 2)),
        ("f_which(uint256[][],uint256)", (0x40, 1, 2, 0x40, 0x40, 2, 1, 2), (0x20, 2, 1, 2)),
        ("f_which(uint256[][],uint256)", (0x40, 0, 2, 0x40, 0x60, 2, 1, 2), (0x20, 2, 1, 2)),
        ("f_which(uint256[][],uint256)", (0x40, 1, 2, 0x40, 0x60, 2, 1, 2), (0x20, 1, 2)),
        ("f_which(uint256[][],uint256)", (0x40, 0, 2, 0, 0x60, 2, 1, 2), (0x20, 0)),
        ("f_which(uint256[][],uint256)", (0x40, 1, 2, 0, 0x60, 2, 1, 2), (0x20, 1, 2)),
        ("f_which(uint256[][],uint256)", (0x40, 1, 2, 0, 0x60, 2, 2, 2), None),
    ], extra_fee=100_000, budget_pool=12)

def test_calldata_struct_array_reencode(harness):
    app = harness.compile_and_deploy("abiEncoderV2/contracts/calldata_struct_array_reencode.sol")
    # Struct S = (uint256[]) — pass as 1-tuple containing dyn array.
    harness.call(app, "f((uint256[]))", ([],))
    # g takes static-2 of S.
    harness.call(app, "g((uint256[])[2])", [([1, 2],), ([3],)])
    # h takes [][] of S.
    harness.call(app, "h((uint256[])[][])", [[([1, 2],), ([3],)], [([1],)]])
    # i takes [2][] of S (dyn outer of static-2).
    harness.call(app, "i((uint256[])[2][])", [[([1, 2],), ([3],)]])
    # j takes (uint256)[] — array of 1-uint structs.
    harness.call(app, "j((uint256)[])", [(1,), (2,)])
    # k takes static-2 of (uint256).
    harness.call(app, "k((uint256)[2])", [(1,), (2,)])
    # l takes [][] of (uint256).
    harness.call(app, "l((uint256)[][])", [[(5,), (6,)], [(7,), (8,), (9,)]])
    # Every expectation line with solc's calldata, under the EVM ABI: an ARC-4 argument cannot be dirty,
    # truncated or out of place.
    evm = harness.compile_and_deploy("abiEncoderV2/contracts/calldata_struct_array_reencode.sol", extra_args=EVM)
    replay_expectation_lines(harness, evm, [
        ("f((uint256[]))", (0x20, 0x20, 0), (0x20, 0x60, 0x20, 0x20, 0)),
        ("f((uint256[]))", (0x20, 0x20, 1), None),
        ("f((uint256[]))", (0x20, 0x20, 2), None),
        ("f((uint256[]))", (0x20, 0x20, 3), None),
        ("g((uint256[])[2])", (0x20, 0x40, 0xc0, 0x20, 2, 1, 2, 0x20, 1, 3), (0x20, 0x0140, 0x20, 0x40, 0xc0, 0x20, 2,
         1, 2, 0x20, 1, 3)),
        ("g((uint256[])[2])", (0x20, 0x40, 0xc0, 0x20, 2, 1, 2, 0x20, 1), None),
        ("h((uint256[])[][])", (0x20, 0x02, 0x40, 0x0180, 2, 0x40, 0xc0, 0x20, 2, 1, 2, 0x20, 1, 3, 1, 0x20, 0x20, 1,
         1), (0x20, 0x0260, 0x20, 2, 0x40, 0x0180, 2, 0x40, 0xc0, 0x20, 2, 1, 2, 0x20, 1, 3, 1, 0x20, 0x20, 1, 1)),
        ("h((uint256[])[][])", (0x20, 0x02, 0x40, 0x0180, 2, 0x40, 0xc0, 0x20, 2, 1, 2, 0x20, 1, 3, 1, 0x20, 0x20, 1),
         None),
        ("i((uint256[])[2][])", (0x20, 1, 0x20, 0x40, 0xc0, 0x20, 2, 1, 2, 0x20, 1, 3), (0x20, 0x0180, 0x20, 1, 0x20,
         0x40, 0xc0, 0x20, 2, 1, 2, 0x20, 1, 3)),
        ("i((uint256[])[2][])", (0x20, 1, 0x20, 0x40, 0xc0, 0x20, 2, 1, 2, 0x20, 1), None),
        ("j((uint256)[])", (0x20, 2, 1, 2), (0x20, 0x80, 0x20, 2, 1, 2)),
        ("j((uint256)[])", (0x20, 2, 1), None),
        ("k((uint256)[2])", (1, 2), (0x20, 0x40, 1, 2)),
        ("k((uint256)[2])", (1,), None),
        ("l((uint256)[][])", (0x20, 2, 0x40, 0xa0, 2, 5, 6, 3, 7, 8, 9), (0x20, 0x0160, 0x20, 2, 0x40, 0xa0, 2, 5, 6,
         3, 7, 8, 9)),
        ("l((uint256)[][])", (0x20, 2, 0x40, 0xa0, 2, 5, 6, 3, 7, 8, 9, 10), (0x20, 0x0160, 0x20, 2, 0x40, 0xa0, 2, 5,
         6, 3, 7, 8, 9)),
        ("l((uint256)[][])", (0x20, 2, 0x40, 0xa0, 2, 5, 6, 3, 7, 8), None),
    ], extra_fee=100_000, budget_pool=12)

def test_calldata_struct_dynamic(harness):
    app = harness.compile_and_deploy("abiEncoderV2/contracts/calldata_struct_dynamic.sol")
    # Struct S = (uint256[] arr) — pass as tuple containing the dyn array.
    s = ([42, 23, 17],)
    harness.call(app, "f((uint256[]))", s)
    harness.call(app, "g((uint256[]))", s)

def test_calldata_struct_member_offset(harness):
    app = harness.compile_and_deploy("abiEncoderV2/contracts/calldata_struct_member_offset.sol")
    # f() -> 11, 11
    r = harness.call(app, "f()")
    assert tuple(as_int(x) for x in r.abi_return) == (11, 11)

def test_calldata_struct_simple(harness):
    app = harness.compile_and_deploy("abiEncoderV2/contracts/calldata_struct_simple.sol")
    # f / g return abi.encode of a struct {uint a} = one 32-byte word.
    expected = (3).to_bytes(32, "big")
    assert bytes(harness.call(app, "f((uint256))", (3,)).abi_return) == expected
    assert bytes(harness.call(app, "g((uint256))", (3,)).abi_return) == expected

def test_calldata_three_dimensional_dynamic_array_index_access(harness):
    app = harness.compile_and_deploy("abiEncoderV2/contracts/calldata_three_dimensional_dynamic_array_index_access.sol")
    arr2d = [[7], [8]]
    harness.call(app, "f(uint256[][],uint256,uint256)", arr2d, 0, 0)
    harness.call(app, "f(uint256[][],uint256,uint256)", arr2d, 1, 0)
    arr3d_canonical = [[[4], [5, 6]]]
    harness.call(app, "g(uint256[][][],uint256,uint256,uint256)", arr3d_canonical, 0, 0, 0)
    arr_h = [[[5, 6], [7, 8, 9]]]
    harness.call(app, "h(uint256[][][1],uint256)", arr_h, 1)
    # Every expectation line with solc's calldata, under the EVM ABI: an ARC-4 argument cannot be dirty,
    # truncated or out of place.
    evm = harness.compile_and_deploy(
        "abiEncoderV2/contracts/calldata_three_dimensional_dynamic_array_index_access.sol", extra_args=EVM)
    replay_expectation_lines(harness, evm, [
        ("f(uint256[][],uint256,uint256)", (0x60, 0, 0, 2, 0x40, 0x80, 1, 7, 1, 8), (0x20, 0x20, 7)),
        ("f(uint256[][],uint256,uint256)", (0x60, 1, 0, 2, 0x40, 0x80, 1, 7, 1, 8), (0x20, 0x20, 8)),
        ("g(uint256[][][],uint256,uint256,uint256)", (0x80, 0, 0, 0, 2, 0x40, 0xc0, 1, 0x20, 1, 4, 2, 0x40, 0xa0, 2, 5,
         6, 1, 7), (0x20, 0x20, 4)),
        ("g(uint256[][][],uint256,uint256,uint256)", (0x80, 1, 0, 1, 2, 0x40, 0xc0, 1, 0x20, 1, 4, 2, 0x40, 0xa0, 2, 5,
         6, 1, 7), (0x20, 0x20, 6)),
        ("g(uint256[][][],uint256,uint256,uint256)", (0x80, 1, 0, 2, 2, 0x40, 0xc0, 1, 0x20, 1, 4, 2, 0x40, 0xa0, 2, 5,
         6, 1, 7), None),
        ("g(uint256[][][],uint256,uint256,uint256)", (0x80, 2, 0, 1, 2, 0x40, 0xc0, 1, 0x20, 1, 4, 2, 0x40, 0xa0, 2, 5,
         6, 1, 7), None),
        ("h(uint256[][][1],uint256)", (0x40, 1, 0x20, 2, 0x40, 0xA0, 2, 5, 6, 3, 7, 8, 9), (0x20, 0xa0, 0x20, 3, 7, 8,
         9)),
        ("h(uint256[][][1],uint256)", (0x40, 2, 0x20, 2, 0x40, 0xA0, 2, 5, 6, 3, 7, 8, 9), None),
        ("k((uint256[])[][],uint256,uint256)", (0x60, 0, 0, 2, 0x40, 0xe0, 1, 0x20, 0x20, 1, 6, 2, 0x40, 0xa0, 0x20, 1,
         7, 0x20, 2, 8, 9), (0x20, 0x60, 0x20, 1, 6)),
        ("k((uint256[])[][],uint256,uint256)", (0x60, 0, 1, 2, 0x40, 0xe0, 1, 0x20, 0x20, 1, 6, 2, 0x40, 0xa0, 0x20, 1,
         7, 0x20, 2, 8, 9), None),
        ("l((uint256[])[2][2],uint256,uint256)", (0x60, 1, 1, 0x40, 0x0140, 0x40, 0xa0, 0x20, 1, 5, 0x20, 1, 6, 0x40,
         0xa0, 0x20, 1, 7, 0x20, 2, 8, 9), (0x20, 0x80, 0x20, 2, 8, 9)),
        ("l((uint256[])[2][2],uint256,uint256)", (0x60, 1, 2, 0x40, 0x0140, 0x40, 0xa0, 0x20, 1, 5, 0x20, 1, 6, 0x40,
         0xa0, 0x20, 1, 7, 0x20, 2, 8, 9), None),
    ], extra_fee=100_000, budget_pool=12)

def test_calldata_with_garbage(harness):
    """abiEncoderV2/contracts/calldata_with_garbage.sol — exercises trailing
    garbage calldata bytes. With ARC4 args are serialized cleanly, so the
    "garbage" cases aren't reachable; just verify the canonical paths."""
    app = harness.compile_and_deploy("abiEncoderV2/contracts/calldata_with_garbage.sol")
    harness.call(app, "f_memory(uint256[])", [])
    harness.call(app, "f_memory(uint256[])", [7])
    harness.call(app, "f_encode(uint256[])", [7])
    harness.call(app, "f_storage(uint256[])", [7])
    assert as_int(harness.call(app, "f_index(uint256[],uint256)", [7, 8], 0).abi_return) == 7
    assert as_int(harness.call(app, "f_index(uint256[],uint256)", [7, 8], 1).abi_return) == 8
    assert harness.call(app, "f_index(uint256[],uint256)", [7, 8], 2, expect_revert=Panic(0x32)).reverted
    harness.call(app, "g_memory(uint256[],uint256[2])", [], [1, 2])
    harness.call(app, "g_memory(uint256[],uint256[2])", [7], [1, 2])
    harness.call(app, "g_encode(uint256[],uint256[2])", [], [1, 2])
    harness.call(app, "g_storage(uint256[],uint256[2])", [7], [1, 2])
    r = harness.call(app, "g_index(uint256[],uint256[2],uint256)", [7, 8], [1, 2], 0)
    assert tuple(as_int(x) for x in r.abi_return) == (7, 1)
    r = harness.call(app, "g_index(uint256[],uint256[2],uint256)", [7, 8], [1, 2], 1)
    assert tuple(as_int(x) for x in r.abi_return) == (8, 1)

def test_dynamic_arrays(harness):
    app = harness.compile_and_deploy("abiEncoderV2/contracts/dynamic_arrays.sol")
    # f(a, b[], c) returns (len(b), b[a], c). With a=6, b=[11..17], c=9.
    r = harness.call(app, "f(uint256,uint16[],uint256)", 6, [11, 12, 13, 14, 15, 16, 17], 9)
    assert tuple(as_int(x) for x in r.abi_return) == (7, 17, 9)

def test_dynamic_nested_arrays(harness):
    app = harness.compile_and_deploy("abiEncoderV2/contracts/dynamic_nested_arrays.sol")
    # f takes (uint256, uint16[][], uint256[2][][3], uint256). Pass a minimal valid shape.
    arg_b = [[85, 86], [101, 102, 103, 104]]
    arg_c = [[[0, 117]], [[0, 0], [0, 133], [0, 0]], [[0, 0]]]
    harness.call(app, "f(uint256,uint16[][],uint256[2][][3],uint256)", 12, arg_b, arg_c, 13)
    # Every expectation line with solc's calldata, under the EVM ABI: an ARC-4 argument cannot be dirty,
    # truncated or out of place.
    evm = harness.compile_and_deploy("abiEncoderV2/contracts/dynamic_nested_arrays.sol", extra_args=EVM)
    replay_expectation_lines(harness, evm, [
        ("test()", (), (12, 3, 4, 0x66, 5, 0x85, 13)),
        ("f(uint256,uint16[][],uint256[2][][3],uint256)", (12, 0x80, 0x220, 13, 3, 0x60, 0xC0, 0x160, 2, 85, 86, 4,
         101, 102, 103, 104, 0, 0x60, 0xC0, 0x220, 1, 0, 117, 5, 0, 0, 0, 133, 0, 0, 0, 0, 0, 0, 0), (12, 3, 4, 0x66,
         5, 0x85, 13)),
    ], extra_fee=100_000, budget_pool=12)

def test_enums(harness):
    app = harness.compile_and_deploy("abiEncoderV2/contracts/enums.sol")
    # In-range enum values round-trip; values outside the enum range cause
    # the contract to revert. (256-bit dirty-byte cases aren't reachable
    # via the ARC4 client.)
    for v in (0, 1):
        assert as_int(harness.call(app, "f(uint8)", v).abi_return) == v
    assert harness.call(app, "f(uint8)", 2, expect_revert=RawRevert(b"")).reverted

def test_memory_dynamic_array_and_calldata_bytes(harness):
    app = harness.compile_and_deploy("abiEncoderV2/contracts/memory_dynamic_array_and_calldata_bytes.sol")

    def encoded(a: list[int], b: bytes) -> bytes:
        return evm_encode(["uint256[]", "bytes"], [a, b])

    assert bytes(harness.call(app, "f(uint256[],bytes)", [0xff], b"123456").abi_return) == encoded([0xff], b"123456")
    assert bytes(harness.call(app, "g(uint256[],bytes)", [0xffff], b"12345678").abi_return) == encoded([0xffff], b"12345678")

def test_memory_dynamic_array_and_calldata_static_array(harness):
    """abiEncoderV2/contracts/memory_dynamic_array_and_calldata_static_array.sol

    f/g return abi.encode(a, b) where a is uint256[] (dynamic, has head)
    and b is uint256[1] (static, inlined). EVM layout:
      [head_a=0x40][b[0]][length_a=1][a[0]]
    """
    app = harness.compile_and_deploy("abiEncoderV2/contracts/memory_dynamic_array_and_calldata_static_array.sol")
    expected = evm_encode(["uint256[]", "uint256[1]"], [[0xff], [0xffff]])
    assert bytes(harness.call(app, "f(uint256[],uint256[1])", [0xff], [0xffff]).abi_return) == expected
    assert bytes(harness.call(app, "g(uint256[],uint256[1])", [0xff], [0xffff]).abi_return) == expected
    # h returns (a, b) — algosdk decodes as tuple ([0xff], [0xffff]).
    r = harness.call(app, "h(uint256[],uint256[1])", [0xff], [0xffff])
    a, b = r.abi_return
    assert [as_int(x) for x in a] == [0xff]
    assert [as_int(x) for x in b] == [0xffff]

def test_memory_params_in_external_function(harness):
    app = harness.compile_and_deploy("abiEncoderV2/contracts/memory_params_in_external_function.sol")
    # g() -> 3, 0x6200000000000000000000000000000000000000000000000000000000000000, 3, 0x6600000000000000000000000000000000000000000000000000000000000000, 4, 7
    r = harness.call(app, "g()")
    a_len, a1, b_len, b2, c_len, c3 = r.abi_return
    assert (as_int(a_len), bytes(a1), as_int(b_len), bytes(b2), as_int(c_len), as_int(c3)) == (
        3, b"b", 3, b"f", 4, 7)

def test_storage_array_encoding(harness):
    app = harness.compile_and_deploy("abiEncoderV2/contracts/storage_array_encoding.sol")
    # h: uint256[2][] → abi.encode = (offset=32, length=3, elements packed).
    s_h = [[123, 124], [223, 224], [323, 324]]
    expected_h = evm_encode(["uint256[2][]"], [s_h])
    assert bytes(harness.call(app, "h(uint256[2][])", s_h).abi_return) == expected_h
    # Every expectation line with solc's calldata, under the EVM ABI: an ARC-4 argument cannot be dirty,
    # truncated or out of place.
    evm = harness.compile_and_deploy("abiEncoderV2/contracts/storage_array_encoding.sol", extra_args=EVM)
    replay_expectation_lines(harness, evm, [
        ("h(uint256[2][])", (0x20, 3, 123, 124, 223, 224, 323, 324), (32, 256, 0x20, 3, 123, 124, 223, 224, 323, 324)),
        ("i(uint256[2][2])", (123, 124, 223, 224), (32, 128, 123, 124, 223, 224)),
    ], extra_fee=100_000, budget_pool=12)
