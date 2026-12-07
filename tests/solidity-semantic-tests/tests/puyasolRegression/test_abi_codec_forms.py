"""The ABI encoder and decoder over every kind of value: abi.encode, encodePacked and the selector forms, abi.decode
of inputs solc accepts and rejects, typed reads of memory at 4,096-byte boundaries, implicit element widening
between arrays, and calldata parameters validated where they are read.
Expectations: solc 0.8.38 on an EVM, its optimizer on."""
import pytest

from framework.dual import compile_app
from framework.evm import evm_call, replay_expectation_lines, words

REVERTS = None  # in place of results: the call reverts
BYTES = ("bytes",)
BYTES32 = ("bytes32",)
UINT16_INT8_BYTES = ("uint16", "int8", "bytes")
UINT256_ARRAY = ("uint256[]",)
UINT8 = ("uint8",)

ABI_ENCODE_FORMS = (  # signature, arguments, result types, results
    ("e1(uint8[][])", ([[1, 2, 3], [], [255]],), BYTES, (words(32, 3, 96, 224, 256, 3, 1, 2, 3, 0, 1, 255),)),
    ("e1(uint8[][])", ([],), BYTES, (words(32, 0),)),
    ("e2(bool[],int16[],bytes[],string[])", ([True, False, True], [-1, 32767, -32768], [b"", bytes.fromhex("01"),
     words(0xeeeeeeeeeeeeeeeeeeeeeeeeeeeeeeeeeeeeeeeeeeeeeeeeeeeeeeeeeeeeeeee)], ["", "abc"]), BYTES, (words(128, 256,
     384, 672, 3, 1, 0, 1, 3, 2**256 - 1, 32767, 0xffffffffffffffffffffffffffffffffffffffffffffffffffffffffffff8000, 3,
     96, 128, 192, 0, 1, 2**248, 32, 0xeeeeeeeeeeeeeeeeeeeeeeeeeeeeeeeeeeeeeeeeeeeeeeeeeeeeeeeeeeeeeeee, 2, 64, 96, 0,
     3, "abc"),)),
    ("e3((uint8,bytes,int32[],(bool,string),uint8))", ((255, bytes.fromhex("0102030405"), [-1, 0, 2147483647,
     -2147483648], (True, "h\xe9llo"), 2),), BYTES, (words(32, 255, 160, 224, 384, 2, 5,
     0x102030405000000000000000000000000000000000000000000000000000000, 4, 2**256 - 1, 0, 2147483647,
     0xffffffffffffffffffffffffffffffffffffffffffffffffffffffff80000000, 1, 64, 6,
     0x68c3a96c6c6f0000000000000000000000000000000000000000000000000000),)),
    ("e3((uint8,bytes,int32[],(bool,string),uint8))", ((0, b"", [], (False, ""), 0),), BYTES, (words(32, 0, 160, 192,
     224, 0, 0, 0, 0, 64, 0),)),
    ("e5(string[2],uint8[][2])", (["", "qqqqqqqqqqqqqqqqqqqqqqqqqqqqqqqqq"], [[1], [2, 3]]), BYTES, (words(64, 256, 64,
     96, 0, 33, "qqqqqqqqqqqqqqqqqqqqqqqqqqqqqqqq", 0x7100000000000000000000000000000000000000000000000000000000000000,
     64, 128, 1, 1, 2, 2, 3),)),
    ("e6(uint8,uint128,(int8,uint16,bytes3,address),(int8,uint16,bytes3,address)[])", (2, 2**128 - 1, (-128, 65535,
     bytes.fromhex("a1b2c3"), "0xffffffffffffffffffffffffffffffffffffffff"), [(127, 0, bytes.fromhex("000000"),
     "0x00000000000000000000000000000000000000a1"), (-128, 65535, bytes.fromhex("a1b2c3"),
     "0xffffffffffffffffffffffffffffffffffffffff")]), BYTES, (words(2, 2**128 - 1, 2**256 - 128, 65535,
     0xa1b2c30000000000000000000000000000000000000000000000000000000000, 2**160 - 1, 224, 2, 127, 0, 0, 161,
     2**256 - 128, 65535, 0xa1b2c30000000000000000000000000000000000000000000000000000000000, 2**160 - 1),)),
    ("e7(int256,int8,bytes4[],address[])", (-2**255, -1, [bytes.fromhex("deadbeef"), bytes.fromhex("00000001")],
     ["0x00000000000000000000000000000000000000a1", "0xffffffffffffffffffffffffffffffffffffffff"]), BYTES,
     (words(2**255, 2**256 - 1, 128, 224, 2, 0xdeadbeef00000000000000000000000000000000000000000000000000000000, 2**224,
     2, 161, 2**160 - 1),)),
    ("c1(uint8[][])", ([[1, 2, 3], [], [255]],), BYTES, (words(32, 3, 96, 224, 256, 3, 1, 2, 3, 0, 1, 255),)),
    ("c3((uint8,bytes,int32[],(bool,string),uint8))", ((255, bytes.fromhex("0102030405"), [-1, 0, 2147483647,
     -2147483648], (True, "h\xe9llo"), 2),), BYTES, (words(32, 255, 160, 224, 384, 2, 5,
     0x102030405000000000000000000000000000000000000000000000000000000, 4, 2**256 - 1, 0, 2147483647,
     0xffffffffffffffffffffffffffffffffffffffffffffffffffffffff80000000, 1, 64, 6,
     0x68c3a96c6c6f0000000000000000000000000000000000000000000000000000),)),
    ("c3((uint8,bytes,int32[],(bool,string),uint8))", ((7,
     bytes.fromhex("ababababababababababababababababababababababababababababababababab"), [5], (True,
     "xxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxx"), 1),), BYTES, (words(32, 7, 160, 256, 320, 1, 33,
     0xabababababababababababababababababababababababababababababababab,
     0xab00000000000000000000000000000000000000000000000000000000000000, 1, 5, 1, 64, 40,
     "xxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxx", "xxxxxxxx"),)),
    ("c5(string[2],uint8[][2])", (["", "qqqqqqqqqqqqqqqqqqqqqqqqqqqqqqqqq"], [[1], [2, 3]]), BYTES, (words(64, 256, 64,
     96, 0, 33, "qqqqqqqqqqqqqqqqqqqqqqqqqqqqqqqq", 0x7100000000000000000000000000000000000000000000000000000000000000,
     64, 128, 1, 1, 2, 2, 3),)),
    ("c6(uint8,uint128,(int8,uint16,bytes3,address),(int8,uint16,bytes3,address)[])", (1, 12345, (-128, 65535,
     bytes.fromhex("a1b2c3"), "0xffffffffffffffffffffffffffffffffffffffff"), [(127, 0, bytes.fromhex("000000"),
     "0x00000000000000000000000000000000000000a1"), (-128, 65535, bytes.fromhex("a1b2c3"),
     "0xffffffffffffffffffffffffffffffffffffffff")]), BYTES, (words(1, 12345, 2**256 - 128, 65535,
     0xa1b2c30000000000000000000000000000000000000000000000000000000000, 2**160 - 1, 224, 2, 127, 0, 0, 161,
     2**256 - 128, 65535, 0xa1b2c30000000000000000000000000000000000000000000000000000000000, 2**160 - 1),)),
    ("p1(uint8[],int16[3],bool[],bytes3,int24,address,string,bytes)", ([1, 255], [-1, 2, -32768], [True, False],
     bytes.fromhex("0a0b0c"), -5, "0xffffffffffffffffffffffffffffffffffffffff", "str", bytes.fromhex("feed")), BYTES,
     (bytes.fromhex("0000000000000000000000000000000000000000000000000000000000000001"
     "00000000000000000000000000000000000000000000000000000000000000ff"
     "ffffffffffffffffffffffffffffffffffffffffffffffffffffffffffffffff"
     "0000000000000000000000000000000000000000000000000000000000000002"
     "ffffffffffffffffffffffffffffffffffffffffffffffffffffffffffff8000"
     "0000000000000000000000000000000000000000000000000000000000000001"
     "0000000000000000000000000000000000000000000000000000000000000000"
     "0a0b0cfffffbffffffffffffffffffffffffffffffffffffffff737472feed"),)),
    ("p1(uint8[],int16[3],bool[],bytes3,int24,address,string,bytes)", ([], [0, 0, 0], [], bytes.fromhex("000000"),
     8388607, "0x00000000000000000000000000000000000000a1", "", b""), BYTES,
     (bytes.fromhex("0000000000000000000000000000000000000000000000000000000000000000"
     "0000000000000000000000000000000000000000000000000000000000000000"
     "0000000000000000000000000000000000000000000000000000000000000000"
     "0000007fffff00000000000000000000000000000000000000a1"),)),
    ("p2(uint8[],int16[3],bool[],bytes3[],address[])", ([1, 255], [-1, 2, -32768], [True, False],
     [bytes.fromhex("0a0b0c"), bytes.fromhex("010203")], ["0x00000000000000000000000000000000000000a1",
     "0xffffffffffffffffffffffffffffffffffffffff"]), BYTES, (words(1, 255, 2**256 - 1, 2,
     0xffffffffffffffffffffffffffffffffffffffffffffffffffffffffffff8000, 1, 0,
     0xa0b0c0000000000000000000000000000000000000000000000000000000000,
     0x102030000000000000000000000000000000000000000000000000000000000, 161, 2**160 - 1),)),
    ("p3(uint8,uint128,int8,bool,bytes1)", (2, 2**127, -128, True, bytes.fromhex("7f")), BYTES,
     (bytes.fromhex("028000000000000000000000000000000080017f6c69740102"),)),
    ("s1(uint8,string,(uint8,bytes,int32[],(bool,string),uint8))", (9, "sel", (255, bytes.fromhex("0102030405"), [-1, 0,
     2147483647, -2147483648], (True, "h\xe9llo"), 2)), BYTES,
     (bytes.fromhex("deadbeef00000000000000000000000000000000000000000000000000000000"
     "0000000900000000000000000000000000000000000000000000000000000000"
     "0000006000000000000000000000000000000000000000000000000000000000"
     "000000a000000000000000000000000000000000000000000000000000000000"
     "0000000373656c00000000000000000000000000000000000000000000000000"
     "0000000000000000000000000000000000000000000000000000000000000000"
     "000000ff00000000000000000000000000000000000000000000000000000000"
     "000000a000000000000000000000000000000000000000000000000000000000"
     "000000e000000000000000000000000000000000000000000000000000000000"
     "0000018000000000000000000000000000000000000000000000000000000000"
     "0000000200000000000000000000000000000000000000000000000000000000"
     "0000000501020304050000000000000000000000000000000000000000000000"
     "0000000000000000000000000000000000000000000000000000000000000000"
     "00000004ffffffffffffffffffffffffffffffffffffffffffffffffffffffff"
     "ffffffff00000000000000000000000000000000000000000000000000000000"
     "0000000000000000000000000000000000000000000000000000000000000000"
     "7fffffffffffffffffffffffffffffffffffffffffffffffffffffffffffffff"
     "8000000000000000000000000000000000000000000000000000000000000000"
     "0000000100000000000000000000000000000000000000000000000000000000"
     "0000004000000000000000000000000000000000000000000000000000000000"
     "0000000668c3a96c6c6f00000000000000000000000000000000000000000000" "00000000"),)),
    ("s2(uint8,string)", (200, "hello world"), BYTES,
     (bytes.fromhex("ac4e792300000000000000000000000000000000000000000000000000000000"
     "000000c800000000000000000000000000000000000000000000000000000000"
     "0000004000000000000000000000000000000000000000000000000000000000"
     "0000000b68656c6c6f20776f726c640000000000000000000000000000000000" "00000000"),)),
    ("s3(string,uint256)", ("transfer(address,uint256)", 77), BYTES,
     (bytes.fromhex("a9059cbb000000000000000000000000000000000000000000000000000000000000004d"),)),
    ("s4(uint16,bytes,(bool,string))", (65535, bytes.fromhex("00ff"), (True, "tt")), BYTES,
     (bytes.fromhex("f8cc9c3400000000000000000000000000000000000000000000000000000000"
     "0000ffff00000000000000000000000000000000000000000000000000000000"
     "0000006000000000000000000000000000000000000000000000000000000000"
     "000000a000000000000000000000000000000000000000000000000000000000"
     "0000000200ff0000000000000000000000000000000000000000000000000000"
     "0000000000000000000000000000000000000000000000000000000000000000"
     "0000000100000000000000000000000000000000000000000000000000000000"
     "0000004000000000000000000000000000000000000000000000000000000000"
     "0000000274740000000000000000000000000000000000000000000000000000" "00000000"),)),
    ("h1(uint8,int8,bytes3,bool,address)", (1, -2, bytes.fromhex("030405"), True,
     "0xffffffffffffffffffffffffffffffffffffffff"), BYTES32,
     (words(0xcd98f6c24b0d299b3fee0c692656118a3765b0efe3b2e685b6b6d03896ca2a9),)),
    ("h2((uint8,bytes,int32[],(bool,string),uint8))", ((7,
     bytes.fromhex("ababababababababababababababababababababababababababababababababab"), [5], (True,
     "xxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxx"), 1),), BYTES32,
     (words(0x3835531c726d1b808de92332917b47eaf3b9660628e13adf88cbe947db47360f),)),
    ("h3((int8,uint16,bytes3,address),int64[2])", ((-128, 65535, bytes.fromhex("a1b2c3"),
     "0xffffffffffffffffffffffffffffffffffffffff"), [-2**63, 2**63 - 1]), ("bytes32", "bytes32"),
     (words(0x6e73a5b52349788f828f30c9c244bbb82750695149e77937e2754dfc9673f10c),
     words(0xf151ad82b312d4fca2618a1f8eda48a095e3f02edf0838a5d5dcddbb9e7a90d7))),
)

ABI_DECODE_INPUTS = (  # signature, calldata, returned (None: reverts)
    ("d1(bytes)", (32, 288, 7, 96, 160, 5, "hello", 3, 2**256 - 1, 5,
     0xffffffffffffffffffffffffffffffffffffffffffffffffffffffffffff8000), (32, 288, 7, 96, 160, 5, "hello", 3,
     2**256 - 1, 5, 0xffffffffffffffffffffffffffffffffffffffffffffffffffffffffffff8000)),  # valid
    ("d1(bytes)", (32, 328, 7, 96, 160, 5, "hello", 3, 2**256 - 1, 5,
     0xffffffffffffffffffffffffffffffffffffffffffffffffffffffffffff8000,
     0x9999999999999999999999999999999999999999999999999999999999999999,
     0x9999999999999999000000000000000000000000000000000000000000000000), (32, 288, 7, 96, 160, 5, "hello", 3,
     2**256 - 1, 5, 0xffffffffffffffffffffffffffffffffffffffffffffffffffffffffffff8000)),  # trailing junk
    ("d1(bytes)", (32, 287, 7, 96, 160, 5, "hello", 3, 2**256 - 1, 5,
     0xffffffffffffffffffffffffffffffffffffffffffffffffffffffffffff8000), None),  # last padding byte missing
    ("d1(bytes)", (32, 256, 7, 96, 160, 5, "hello", 3, 2**256 - 1, 5), None),  # last array element missing
    ("d1(bytes)", (32, 288, 256, 96, 160, 5, "hello", 3, 2**256 - 1, 5,
     0xffffffffffffffffffffffffffffffffffffffffffffffffffffffffffff8000), None),  # uint8 = 256
    ("d1(bytes)", (32, 288, 7, 288, 160, 5, "hello", 3, 2**256 - 1, 5,
     0xffffffffffffffffffffffffffffffffffffffffffffffffffffffffffff8000), None),  # bytes offset = len
    # bytes offset = len-32 (reads last word as length)
    ("d1(bytes)", (32, 288, 7, 256, 160, 5, "hello", 3, 2**256 - 1, 5,
     0xffffffffffffffffffffffffffffffffffffffffffffffffffffffffffff8000), None),
    ("d1(bytes)", (32, 288, 7, 2**64, 160, 5, "hello", 3, 2**256 - 1, 5,
     0xffffffffffffffffffffffffffffffffffffffffffffffffffffffffffff8000), None),  # bytes offset = 2^64
    ("d1(bytes)", (32, 288, 7, 2**256 - 32, 160, 5, "hello", 3, 2**256 - 1, 5,
     0xffffffffffffffffffffffffffffffffffffffffffffffffffffffffffff8000), None),  # bytes offset = -32
    ("d1(bytes)", (32, 288, 7, 160, 160, 5, "hello", 3, 2**256 - 1, 5,
     0xffffffffffffffffffffffffffffffffffffffffffffffffffffffffffff8000), (32, 288, 7, 96, 160, 3,
     0xffffff0000000000000000000000000000000000000000000000000000000000, 3, 2**256 - 1, 5,
     0xffffffffffffffffffffffffffffffffffffffffffffffffffffffffffff8000)),  # bytes and int16[] share one tail
    ("d1(bytes)", (32, 288, 7, 96, 0, 5, "hello", 3, 2**256 - 1, 5,
     0xffffffffffffffffffffffffffffffffffffffffffffffffffffffffffff8000), None),  # int16[] offset 0 (points at head)
    ("d1(bytes)", (32, 288, 7, 96, 160, 5, "hello", 2**64, 2**256 - 1, 5,
     0xffffffffffffffffffffffffffffffffffffffffffffffffffffffffffff8000), None),  # array length 2^64
    ("d1(bytes)", (32, 288, 7, 96, 160, 5, "hello", 2**63, 2**256 - 1, 5,
     0xffffffffffffffffffffffffffffffffffffffffffffffffffffffffffff8000), None),  # array length 2^63
    ("d1(bytes)", (32, 288, 7, 96, 160, 5, "hello", 4, 2**256 - 1, 5,
     0xffffffffffffffffffffffffffffffffffffffffffffffffffffffffffff8000), None),  # array length one more than data
    ("d1(bytes)", (32, 288, 7, 96, 160, 5, "hello", 3, 32768, 5,
     0xffffffffffffffffffffffffffffffffffffffffffffffffffffffffffff8000), None),  # int16 element 32768 (dirty)
    ("d1(bytes)", (32, 288, 7, 96, 160, 5, "hello", 3,
     0xffffffffffffffffffffffffffffffffffffffffffffffffffffffffffff7fff, 5,
     0xffffffffffffffffffffffffffffffffffffffffffffffffffffffffffff8000), None),  # int16 element -32769
    ("d1(bytes)", (32, 288, 7, 96, 160, 288, "hello", 3, 2**256 - 1, 5,
     0xffffffffffffffffffffffffffffffffffffffffffffffffffffffffffff8000), None),  # bytes length past end
    ("d1(bytes)", (32, 0), None),  # empty data
    ("d2(bytes)", (32, 544, 32, 255, 160, 224, 384, 2, 5,
     0x102030405000000000000000000000000000000000000000000000000000000, 4, 2**256 - 1, 0, 2147483647,
     0xffffffffffffffffffffffffffffffffffffffffffffffffffffffff80000000, 1, 64, 6,
     0x68c3a96c6c6f0000000000000000000000000000000000000000000000000000), (32, 544, 32, 255, 160, 224, 384, 2, 5,
     0x102030405000000000000000000000000000000000000000000000000000000, 4, 2**256 - 1, 0, 2147483647,
     0xffffffffffffffffffffffffffffffffffffffffffffffffffffffff80000000, 1, 64, 6,
     0x68c3a96c6c6f0000000000000000000000000000000000000000000000000000)),  # valid
    ("d2(bytes)", (32, 352, 32, 0, 160, 192, 224, 0, 0, 0, 0, 64, 0), (32, 352, 32, 0, 160, 192, 224, 0, 0, 0, 0, 64,
     0)),  # valid empty members
    ("d2(bytes)", (32, 544, 32, 255, 160, 224, 384, 3, 5,
     0x102030405000000000000000000000000000000000000000000000000000000, 4, 2**256 - 1, 0, 2147483647,
     0xffffffffffffffffffffffffffffffffffffffffffffffffffffffff80000000, 1, 64, 6,
     0x68c3a96c6c6f0000000000000000000000000000000000000000000000000000), None),  # enum 3
    ("d2(bytes)", (32, 544, 32, 255, 224, 224, 384, 2, 5,
     0x102030405000000000000000000000000000000000000000000000000000000, 4, 2**256 - 1, 0, 2147483647,
     0xffffffffffffffffffffffffffffffffffffffffffffffffffffffff80000000, 1, 64, 6,
     0x68c3a96c6c6f0000000000000000000000000000000000000000000000000000), (32, 544, 32, 255, 160, 224, 384, 2, 4,
     0xffffffff00000000000000000000000000000000000000000000000000000000, 4, 2**256 - 1, 0, 2147483647,
     0xffffffffffffffffffffffffffffffffffffffffffffffffffffffff80000000, 1, 64, 6,
     0x68c3a96c6c6f0000000000000000000000000000000000000000000000000000)),  # bytes offset = int32[] offset
    ("d2(bytes)", (32, 200, 32, 255, 160, 224, 384, 2, 0), None),  # truncated
    ("d3(bytes)", (32, 1312, 64, 992, 2, 64, 576, 255, 160, 224, 384, 2, 5,
     0x102030405000000000000000000000000000000000000000000000000000000, 4, 2**256 - 1, 0, 2147483647,
     0xffffffffffffffffffffffffffffffffffffffffffffffffffffffff80000000, 1, 64, 6,
     0x68c3a96c6c6f0000000000000000000000000000000000000000000000000000, 0, 160, 192, 224, 0, 0, 0, 0, 64, 0, 64, 192,
     1, 64, 1, 0x6100000000000000000000000000000000000000000000000000000000000000, 0, 64, 2,
     0x6262000000000000000000000000000000000000000000000000000000000000), (2, 96, 0, 2,
     0x6262000000000000000000000000000000000000000000000000000000000000)),  # valid
    ("d3(bytes)", (32, 416, 64, 96, 0, 64, 192, 1, 64, 1,
     0x6100000000000000000000000000000000000000000000000000000000000000, 0, 64, 2,
     0x6262000000000000000000000000000000000000000000000000000000000000), (0, 96, 99, 2,
     0x6262000000000000000000000000000000000000000000000000000000000000)),  # valid empty
    ("d4(bytes)", (32, 384, 256, 0xdeadbeef00000000000000000000000000000000000000000000000000000000, 2**160 - 1, 2,
     2**256 - 128, 65535, 0xa1b2c30000000000000000000000000000000000000000000000000000000000, 2**160 - 1, 3, 1, 0, 1),
     (32, 384, 256, 0xdeadbeef00000000000000000000000000000000000000000000000000000000, 2**160 - 1, 2, 2**256 - 128,
     65535, 0xa1b2c30000000000000000000000000000000000000000000000000000000000, 2**160 - 1, 3, 1, 0, 1)),  # valid
    ("d4(bytes)", (32, 384, 256, 0xdeadbeef00000000000000000000000000000000000000000000000000000000, 2**160, 2,
     2**256 - 128, 65535, 0xa1b2c30000000000000000000000000000000000000000000000000000000000, 2**160 - 1, 3, 1, 0, 1),
     None),  # address with bit 160 set
    ("d4(bytes)", (32, 384, 256, 0xdeadbeef01000000000000000000000000000000000000000000000000000000, 2**160 - 1, 2,
     2**256 - 128, 65535, 0xa1b2c30000000000000000000000000000000000000000000000000000000000, 2**160 - 1, 3, 1, 0, 1),
     None),  # bytes4 dirty low byte
    ("d4(bytes)", (32, 384, 256, 0xdeadbeef00000000000000000000000000000000000000000000000000000000, 2**160 - 1, 3,
     2**256 - 128, 65535, 0xa1b2c30000000000000000000000000000000000000000000000000000000000, 2**160 - 1, 3, 1, 0, 1),
     None),  # enum 3
    ("d4(bytes)", (32, 384, 256, 0xdeadbeef00000000000000000000000000000000000000000000000000000000, 2**160 - 1,
     2**64 + 1, 2**256 - 128, 65535, 0xa1b2c30000000000000000000000000000000000000000000000000000000000, 2**160 - 1, 3,
     1, 0, 1), None),  # enum 2^64+1
    # P.a int8 = 128
    ("d4(bytes)", (32, 384, 256, 0xdeadbeef00000000000000000000000000000000000000000000000000000000, 2**160 - 1, 2, 128,
     65535, 0xa1b2c30000000000000000000000000000000000000000000000000000000000, 2**160 - 1, 3, 1, 0, 1), None),
    ("d4(bytes)", (32, 384, 256, 0xdeadbeef00000000000000000000000000000000000000000000000000000000, 2**160 - 1, 2,
     2**256 - 128, 65536, 0xa1b2c30000000000000000000000000000000000000000000000000000000000, 2**160 - 1, 3, 1, 0, 1),
     None),  # P.b uint16 = 65536
    ("d4(bytes)", (32, 384, 256, 0xdeadbeef00000000000000000000000000000000000000000000000000000000, 2**160 - 1, 2,
     2**256 - 128, 65535, 0xa1b2c30000000000000000000000000000000000000000000000000000000000, 2**160 - 1, 3, 2, 0, 1),
     None),  # bool element 2
    # valid
    ("d5(bytes)", (32, 736, 64, 384, 3, 96, 128, 192, 0, 3, "abc", 33, "qqqqqqqqqqqqqqqqqqqqqqqqqqqqqqqq",
     0x7100000000000000000000000000000000000000000000000000000000000000, 3, 96, 224, 256, 3, 1, 2, 3, 0, 1, 255), (32,
     736, 64, 384, 3, 96, 128, 192, 0, 3, "abc", 33, "qqqqqqqqqqqqqqqqqqqqqqqqqqqqqqqq",
     0x7100000000000000000000000000000000000000000000000000000000000000, 3, 96, 224, 256, 3, 1, 2, 3, 0, 1, 255)),
    # inner string offset 2^64-1
    ("d5(bytes)", (32, 320, 64, 192, 1, 2**64 - 1, 1,
     0x7800000000000000000000000000000000000000000000000000000000000000, 1, 32, 1, 1), None),
    ("d6(bytes)", (32, 96, 1, 2, 2**255), (2**255 + 3,)),  # valid
    ("d6(bytes)", (32, 95, 1, 2, 2**255), None),  # 95 bytes
    ("d6(bytes)", (32, 97, 1, 2, 2**255, 2**248), (2**255 + 3,)),  # 97 bytes
    ("d7(bytes)", (32, 96, 2**256 - 128, 0x102030000000000000000000000000000000000000000000000000000000000, 1),
     (2**256 - 128, 0x102030000000000000000000000000000000000000000000000000000000000, 1)),  # valid
    # int8 128
    ("d7(bytes)", (32, 96, 128, 0x102030000000000000000000000000000000000000000000000000000000000, 1), None),
    # int8 = int256 min
    ("d7(bytes)", (32, 96, 2**255, 0x102030000000000000000000000000000000000000000000000000000000000, 1), None),
    # bytes3 dirty
    ("d7(bytes)", (32, 96, 2**256 - 128, 0x102030000000000000000000000000000000000000000000000000000000001, 1), None),
    # bool 2
    ("d7(bytes)", (32, 96, 2**256 - 128, 0x102030000000000000000000000000000000000000000000000000000000000, 2), None),
    ("d7(bytes)", (32, 96, 2**256 - 128, 0x102030000000000000000000000000000000000000000000000000000000000, 2**255),
     None),  # bool high bit
    # 95 bytes
    ("d7(bytes)", (32, 95, 2**256 - 128, 0x102030000000000000000000000000000000000000000000000000000000000, 0), None),
    ("d8(bytes)", (32, 224, 64, 160, 33, 0x101010101010101010101010101010101010101010101010101010101010101, 2**248, 1,
     0x7300000000000000000000000000000000000000000000000000000000000000), (32, 224, 64, 160, 33,
     0x101010101010101010101010101010101010101010101010101010101010101, 2**248, 1,
     0x7300000000000000000000000000000000000000000000000000000000000000)),  # valid
    ("d8(bytes)", (32, 193, 64, 160, 33, 0x101010101010101010101010101010101010101010101010101010101010101, 2**248, 1,
     0x7300000000000000000000000000000000000000000000000000000000000000), (32, 224, 64, 160, 33,
     0x101010101010101010101010101010101010101010101010101010101010101, 2**248, 1,
     0x7300000000000000000000000000000000000000000000000000000000000000)),  # string without padding
    ("d8(bytes)", (32, 192, 64, 160, 33, 0x101010101010101010101010101010101010101010101010101010101010101, 2**248, 1),
     None),  # string data missing
    ("d9(bytes)", (32, 160, 32, 3, 1, 2, 3), (3,)),  # valid
    ("d9(bytes)", (32, 160, 32, 2**64, 1, 2, 3), None),  # length 2^64
    ("d9(bytes)", (32, 160, 32, 2**59, 1, 2, 3), None),  # length 2^59
    ("d9(bytes)", (32, 160, 32, 0, 1, 2, 3), (0,)),  # length 0 with data
    ("d9(bytes)", (32, 64, 32, 0), (0,)),  # empty
    ("d9(bytes)", (32, 32, 0), (0,)),  # offset 0 pointing at itself as length 0
    ("d9(bytes)", (32, 32, 32), None),  # offset past end
    ("d10(bytes)", (32, 512, 64, 352, 2, 2**256 - 128, 65535,
     0xa1b2c30000000000000000000000000000000000000000000000000000000000, 2**160 - 1, 127, 0, 0, 161, 2,
     0xffffffffffffffffffffffffffffffffffffffffffffffff8000000000000000, 2**63 - 1, 0, 2**256 - 1), (32, 512, 64, 352,
     2, 2**256 - 128, 65535, 0xa1b2c30000000000000000000000000000000000000000000000000000000000, 2**160 - 1, 127, 0, 0,
     161, 2, 0xffffffffffffffffffffffffffffffffffffffffffffffff8000000000000000, 2**63 - 1, 0, 2**256 - 1)),  # valid
    # int64 element 2^63
    ("d10(bytes)", (32, 320, 64, 224, 1, 2**256 - 128, 65535,
     0xa1b2c30000000000000000000000000000000000000000000000000000000000, 2**160 - 1, 1, 2**63, 2), None),
)

TYPED_MEMORY_READS_AT_PAGE_ENDS = (  # signature, arguments, result types, results
    ("dirty()", (), ("uint8", "int8", "bool", "bytes3", "address", "uint256"), (255, -128, True,
     bytes.fromhex("ffffff"), "0xffffffffffffffffffffffffffffffffffffffff", 256)),
    ("dirtyEnum(uint256)", (2,), UINT8, (2,)),
    ("dirtyEnum(uint256)", (3,), UINT8, REVERTS),
    ("dirtyEnum(uint256)", (2**64 + 2,), UINT8, REVERTS),
    ("dirtyEnum(uint256)", (2**255,), UINT8, REVERTS),
    ("seam(uint256,uint256,uint256,uint256)", (0, 130, 122,
     0x102030405060708090a0b0c0d0e0f101112131415161718191a1b1c1d1e1f20), ("uint256", "uint256", "uint256", "bytes32"),
     (0, 0x102030405060708090a0b0c0d0e0f101112131415161718191a1b1c1d1e1f20,
     0xfefdfcfbfaf9f8f7f6f5f4f3f2f1f0efeeedecebeae9e8e7e6e5e4e3e2e1e0df,
     words(0xf43bf5b69258a9bca02351ad3bc0cdc0385a7b53d9d9bd6d362ab597f46360b0))),
    ("seam(uint256,uint256,uint256,uint256)", (5, 130, 122,
     0x102030405060708090a0b0c0d0e0f101112131415161718191a1b1c1d1e1f20), ("uint256", "uint256", "uint256", "bytes32"),
     (0, 0x102030405060708090a0b0c0d0e0f101112131415161718191a1b1c1d1e1f20,
     0xfefdfcfbfaf9f8f7f6f5f4f3f2f1f0efeeedecebeae9e8e7e6e5e4e3e2e1e0df,
     words(0xf43bf5b69258a9bca02351ad3bc0cdc0385a7b53d9d9bd6d362ab597f46360b0))),
    ("seam(uint256,uint256,uint256,uint256)", (1, 130, 122,
     0x102030405060708090a0b0c0d0e0f101112131415161718191a1b1c1d1e1f20), ("uint256", "uint256", "uint256", "bytes32"),
     (0, 0x102030405060708090a0b0c0d0e0f101112131415161718191a1b1c1d1e1f20,
     0xfefdfcfbfaf9f8f7f6f5f4f3f2f1f0efeeedecebeae9e8e7e6e5e4e3e2e1e0df,
     words(0xf43bf5b69258a9bca02351ad3bc0cdc0385a7b53d9d9bd6d362ab597f46360b0))),
    ("seam(uint256,uint256,uint256,uint256)", (31, 130, 121,
     0x102030405060708090a0b0c0d0e0f101112131415161718191a1b1c1d1e1f20), ("uint256", "uint256", "uint256", "bytes32"),
     (0, 0x102030405060708090a0b0c0d0e0f101112131415161718191a1b1c1d1e1f20,
     0xfefdfcfbfaf9f8f7f6f5f4f3f2f1f0efeeedecebeae9e8e7e6e5e4e3e2e1e0df,
     words(0xf43bf5b69258a9bca02351ad3bc0cdc0385a7b53d9d9bd6d362ab597f46360b0))),
    ("seam(uint256,uint256,uint256,uint256)", (5, 260, 250,
     0x102030405060708090a0b0c0d0e0f101112131415161718191a1b1c1d1e1f20), ("uint256", "uint256", "uint256", "bytes32"),
     (0, 0x102030405060708090a0b0c0d0e0f101112131415161718191a1b1c1d1e1f20,
     0xfefdfcfbfaf9f8f7f6f5f4f3f2f1f0efeeedecebeae9e8e7e6e5e4e3e2e1e0df,
     words(0xf43bf5b69258a9bca02351ad3bc0cdc0385a7b53d9d9bd6d362ab597f46360b0))),
    ("seam(uint256,uint256,uint256,uint256)", (5, 130, 129,
     0x102030405060708090a0b0c0d0e0f101112131415161718191a1b1c1d1e1f20), ("uint256", "uint256", "uint256", "bytes32"),
     REVERTS),
    ("seamBytes(uint256,uint256,uint256)", (0, 4000, 3930), ("bytes1", "bytes1", "uint256", "bytes32"),
     (bytes.fromhex("aa"), bytes.fromhex("bb"), 4000,
     words(0x4501024ddf24f990483814e35a5062521db4a187880504304869485260b70488))),
    ("seamBytes(uint256,uint256,uint256)", (5, 4000, 3930), ("bytes1", "bytes1", "uint256", "bytes32"),
     (bytes.fromhex("aa"), bytes.fromhex("bb"), 4000,
     words(0x4501024ddf24f990483814e35a5062521db4a187880504304869485260b70488))),
    ("seamBytes(uint256,uint256,uint256)", (7, 4096, 3928), ("bytes1", "bytes1", "uint256", "bytes32"),
     (bytes.fromhex("aa"), bytes.fromhex("bb"), 4096,
     words(0xd3706c496123937c259318a118d0d6c87d5f8a13905ce912a18124f9025f9f10))),
    ("seamBytes(uint256,uint256,uint256)", (0, 4096, 3935), ("bytes1", "bytes1", "uint256", "bytes32"),
     (bytes.fromhex("aa"), bytes.fromhex("bb"), 4096,
     words(0xda7a605e44d908b80e021dd6dc8551e936dd3e08171ce0f0bb662d2290b791ee))),
    ("seamBytes(uint256,uint256,uint256)", (0, 4096, 4095), ("bytes1", "bytes1", "uint256", "bytes32"), REVERTS),
    ("structs(uint8,string)", (200, "hello"), BYTES, (words(32, 288, 352, 7, 2**256 - 1, 0, 0, 0, 2**256 - 128, 480, 5,
     "hello", 3, 0, 200, 0, 2, 64, 96, 0, 5, "hello"),)),
    ("structs(uint8,string)", (0, ""), BYTES, (words(32, 288, 320, 7, 2**256 - 1, 0, 0, 0, 2**256 - 128, 448, 0, 3, 0,
     0, 0, 2, 64, 96, 0, 0),)),
    ("empties()", (), BYTES, (words(160, 192, 224, 256, 0, 0, 0, 0, 0),)),
    ("defaults()", (), BYTES, (words(128, 0, 0, 0, 288, 320, 0, 0, 0, 0, 0, 0, 352, 0, 0, 0),)),
    ("structSeam(uint256,uint256)", (0, 10), UINT16_INT8_BYTES, (513, -3, words(32, 2, 0, 0, 513, 2**256 - 3))),
    ("structSeam(uint256,uint256)", (9, 119), UINT16_INT8_BYTES, (513, -3, words(32, 2, 0, 0, 513, 2**256 - 3))),
    ("structSeam(uint256,uint256)", (9, 120), UINT16_INT8_BYTES, (513, -3, words(32, 2, 0, 0, 513, 2**256 - 3))),
    ("structSeam(uint256,uint256)", (9, 121), UINT16_INT8_BYTES, (513, -3, words(32, 2, 0, 0, 513, 2**256 - 3))),
    ("structSeam(uint256,uint256)", (9, 122), UINT16_INT8_BYTES, (513, -3, words(32, 2, 0, 0, 513, 2**256 - 3))),
)

ARRAY_WIDENING_AND_SLICE_ENCODINGS_CALLS = (  # signature, arguments, result types, results
    ("w1(uint8[])", ([1, 255, 0],), UINT256_ARRAY, ((1, 255, 0),)),
    ("w1(uint8[])", ([],), UINT256_ARRAY, ((),)),
    ("w2(int8[2])", ([-1, -128],), ("int256[3]",), ((-1, -128, 0),)),
    ("w3(bool[2])", ([True, False],), ("bool[4]",), ((True, False, False, False),)),
    ("w4(bytes4[2])", ([bytes.fromhex("a1b2c3d4"), bytes.fromhex("00000001")],), ("bytes8[3]",),
     ((bytes.fromhex("a1b2c3d400000000"), bytes.fromhex("0000000100000000"), bytes(8)),)),
    ("w5(uint8[3])", ([1, 2, 255],), ("uint64[]",), ((1, 2, 255),)),
    ("w6(int8[])", ([-1, 127, -128, 0],), ("int32[]",), ((-1, 127, -128, 0),)),
    ("w7(uint16[3])", ([65535, 1, 0],), ("uint256[5]",), ((65535, 1, 0, 0, 0),)),
    ("w8(uint8[])", ([9],), UINT256_ARRAY, ((9,),)),
    ("w1(uint8[])", ([7],), UINT256_ARRAY, ((7,),)),
    ("s1(bytes)", (bytes.fromhex("000102030405060708"),), BYTES, (words(96, 160, 224, 4,
     0x102030400000000000000000000000000000000000000000000000000000000, 2, 2**240, 6,
     0x304050607080000000000000000000000000000000000000000000000000000),)),
    ("s2(bytes)", (bytes.fromhex("000102030405060708"),), BYTES, (bytes.fromhex("02030405060708000700"),)),
    ("s3(uint8,int8,bytes,uint64[])", (255, -128, bytes.fromhex("aabbcc"), [1, 4294967295]), BYTES,
     (bytes.fromhex("a9f4aa1400000000000000000000000000000000000000000000000000000000"
     "000000ffffffffffffffffffffffffffffffffffffffffffffffffffffffffff"
     "ffffff8000000000000000000000000000000000000000000000000000000000"
     "0000008000000000000000000000000000000000000000000000000000000000"
     "000000c000000000000000000000000000000000000000000000000000000000"
     "00000003aabbcc00000000000000000000000000000000000000000000000000"
     "0000000000000000000000000000000000000000000000000000000000000000"
     "0000000200000000000000000000000000000000000000000000000000000000"
     "0000000100000000000000000000000000000000000000000000000000000000" "ffffffff"),)),
    ("s4()", (), BYTES, (words(1, 2**256 - 1, 288, 1, 352, 161, 2**256 - 1, 2, 2**256 - 5, 1,
     0x7800000000000000000000000000000000000000000000000000000000000000, 2,
     0x102000000000000000000000000000000000000000000000000000000000000),)),
    ("s5()", (), ("bytes", "bytes", "uint256"), (b"", b"", 4)),
)

ARRAY_WIDENING_AND_SLICE_ENCODINGS_LINES = (  # signature, calldata, returned (None: reverts)
    ("d1(bytes)", (32, 544, 160, 288, 384, 2**256 - 5, 161, 3, 0, 2, 1, 2, 2**248,
     0xff00000000000000000000000000000000000000000000000000000000000000, 2, 2**256 - 1, 2, 2**256 - 128, 127), (32, 544,
     160, 288, 384, 2**256 - 5, 161, 3, 0, 2, 1, 2, 2**248,
     0xff00000000000000000000000000000000000000000000000000000000000000, 2, 2**256 - 1, 2, 2**256 - 128, 127)),  # valid
    # enum element 3
    ("d1(bytes)", (32, 544, 160, 288, 384, 2**256 - 5, 161, 3, 0, 3, 1, 2, 2**248,
     0xff00000000000000000000000000000000000000000000000000000000000000, 2, 2**256 - 1, 2, 2**256 - 128, 127), None),
)

CALLDATA_PARAMETER_VALIDATION = (  # signature, calldata, returned (None: reverts)
    ("a(uint8[])", (32, 3, 1, 2, 3), (3,)),  # valid
    ("a(uint8[])", (32, 3, 256, 2, 3), (3,)),  # element 0 = 256, never read
    ("a(uint8[])", (32, 4, 1, 2, 3), None),  # length 4 with 3 elements
    ("a(uint8[])", (160, 3, 1, 2, 3), None),  # offset = body length
    ("a(uint8[])", (2**255, 3, 1, 2, 3), None),  # offset 2^255
    ("a(uint8[])", (32, 3, 1, 2, bytes(31)), None),  # last element one byte short
    ("a(uint8[])", (), None),  # no body
    ("b(uint8[],uint256)", (64, 1, 3, 1, 2, 3), (2,)),  # valid
    ("b(uint8[],uint256)", (64, 1, 3, 256, 2, 3), (2,)),  # x[0] dirty, reads x[1]
    ("b(uint8[],uint256)", (64, 1, 3, 1, 256, 3), None),  # x[1] dirty, reads x[1]
    ("b(uint8[],uint256)", (64, 3, 3, 1, 2, 3), None),  # index 3 out of range
    ("b(uint8[],uint256)", (64, 2**200, 3, 1, 2, 3), None),  # index 2^200
    ("c(uint8[])", (32, 3, 1, 2, 3), (3,)),  # valid
    ("c(uint8[])", (32, 3, 1, 2, 256), None),  # x[2] dirty, whole copy
    ("d(bytes)", (32, 33, 0x101010101010101010101010101010101010101010101010101010101010101, 2**248), (33,)),  # valid
    ("d(bytes)", (32, 33, 0x101010101010101010101010101010101010101010101010101010101010101, bytes.fromhex("01")),
     (33,)),  # no padding
    # one data byte missing
    ("d(bytes)", (32, 33, 0x101010101010101010101010101010101010101010101010101010101010101), None),
    # length 2^64
    ("d(bytes)", (32, 2**64, 0x101010101010101010101010101010101010101010101010101010101010101, 2**248), None),
    # valid
    ("e((uint8,bytes,int32[],(bool,string),uint8))", (32, 255, 160, 224, 320, 2, 3,
     0x102030000000000000000000000000000000000000000000000000000000000, 2, 2**256 - 1, 5, 1, 64, 3, "hey"), (255,)),
    # s.a = 256, read
    ("e((uint8,bytes,int32[],(bool,string),uint8))", (32, 256, 160, 224, 320, 2, 3,
     0x102030000000000000000000000000000000000000000000000000000000000, 2, 2**256 - 1, 5, 1, 64, 3, "hey"), None),
    # s.k = 3, not read
    ("e((uint8,bytes,int32[],(bool,string),uint8))", (32, 255, 160, 224, 320, 3, 3,
     0x102030000000000000000000000000000000000000000000000000000000000, 2, 2**256 - 1, 5, 1, 64, 3, "hey"), (255,)),
    # s.c offset bad, not read
    ("e((uint8,bytes,int32[],(bool,string),uint8))", (32, 255, 160, 2**64 - 1, 320, 2, 3,
     0x102030000000000000000000000000000000000000000000000000000000000, 2, 2**256 - 1, 5, 1, 64, 3, "hey"), (255,)),
    # struct head one byte short
    ("e((uint8,bytes,int32[],(bool,string),uint8))", (32, 255, 160, 224, 320, bytes(31)), None),
    # valid
    ("f((uint8,bytes,int32[],(bool,string),uint8))", (32, 255, 160, 224, 320, 2, 3,
     0x102030000000000000000000000000000000000000000000000000000000000, 2, 2**256 - 1, 5, 1, 64, 3, "hey"), (2,)),
    # s.c offset 2^64-1, read
    ("f((uint8,bytes,int32[],(bool,string),uint8))", (32, 255, 160, 2**64 - 1, 320, 2, 3,
     0x102030000000000000000000000000000000000000000000000000000000000, 2, 2**256 - 1, 5, 1, 64, 3, "hey"), None),
    # s.c offset past end, read
    ("f((uint8,bytes,int32[],(bool,string),uint8))", (32, 255, 160, 480, 320, 2, 3,
     0x102030000000000000000000000000000000000000000000000000000000000, 2, 2**256 - 1, 5, 1, 64, 3, "hey"), None),
    # s.a = 256, not read
    ("f((uint8,bytes,int32[],(bool,string),uint8))", (32, 256, 160, 224, 320, 2, 3,
     0x102030000000000000000000000000000000000000000000000000000000000, 2, 2**256 - 1, 5, 1, 64, 3, "hey"), (2,)),
    # s.c length 2^63
    ("f((uint8,bytes,int32[],(bool,string),uint8))", (32, 255, 160, 224, 320, 2, 3,
     0x102030000000000000000000000000000000000000000000000000000000000, 2**63, 2**256 - 1, 5, 1, 64, 3, "hey"), None),
    ("f2((uint8,bytes,int32[],(bool,string),uint8))", (32, 255, 160, 224, 320, 2, 3,
     0x102030000000000000000000000000000000000000000000000000000000000, 2, 2**256 - 1, 5, 1, 64, 3, "hey"),
     (0xfc0f1ae6b7d6b379907fd00b87084cda70158de8b69dbda5e41e2a40fe84daf7,)),  # valid
    # s.k = 3, whole value used
    ("f2((uint8,bytes,int32[],(bool,string),uint8))", (32, 255, 160, 224, 320, 3, 3,
     0x102030000000000000000000000000000000000000000000000000000000000, 2, 2**256 - 1, 5, 1, 64, 3, "hey"), None),
    # s.c[0] = 2^31, whole value used
    ("f2((uint8,bytes,int32[],(bool,string),uint8))", (32, 255, 160, 224, 320, 2, 3,
     0x102030000000000000000000000000000000000000000000000000000000000, 2, 2147483648, 5, 1, 64, 3, "hey"), None),
    ("g(string[],uint256)", (64, 1, 3, 96, 160, 224, 1,
     0x6100000000000000000000000000000000000000000000000000000000000000, 3, "bcd", 0), (3,)),  # valid
    # x[0] offset bad, reads x[1]
    ("g(string[],uint256)", (64, 1, 3, 2**64 - 1, 160, 224, 1,
     0x6100000000000000000000000000000000000000000000000000000000000000, 3, "bcd", 0), (3,)),
    # x[1] offset bad, reads x[1]
    ("g(string[],uint256)", (64, 1, 3, 96, 2**64 - 1, 224, 1,
     0x6100000000000000000000000000000000000000000000000000000000000000, 3, "bcd", 0), None),
    ("h(uint256[2][],uint256)", (64, 1, 2, 1, 2, 3, 4), (4,)),  # valid
    ("h(uint256[2][],uint256)", (64, 2, 2, 1, 2, 3, 4), None),  # index 2 out of range
    ("h(uint256[2][],uint256)", (64, 1, 2, 1, 2, 3, bytes(31)), None),  # last word short
    ("k(bool,address)", (1, 161), (1, 161)),  # valid
    ("k(bool,address)", (2, 161), None),  # bool 2
    ("k(bool,address)", (1, 2**160 + 1), None),  # address bit 160
    ("k(bool,address)", (1, bytes(31)), None),  # 63 bytes
    ("k(bool,address)", (1, 161, bytes(5)), (1, 161)),  # extra bytes
    ("m(bytes4,int16,uint8)", (0x102030400000000000000000000000000000000000000000000000000000000, 2**256 - 5, 2),
     (0x102030400000000000000000000000000000000000000000000000000000000, 2**256 - 5, 2)),  # valid
    # bytes4 dirty
    ("m(bytes4,int16,uint8)", (0x102030400000000000000000000000000000000000000000000000000000001, 2**256 - 5, 2), None),
    # int16 32768
    ("m(bytes4,int16,uint8)", (0x102030400000000000000000000000000000000000000000000000000000000, 32768, 2), None),
    # enum 3
    ("m(bytes4,int16,uint8)", (0x102030400000000000000000000000000000000000000000000000000000000, 2**256 - 5, 3), None),
    ("n(bytes,uint256,uint256)", (96, 2, 7, 10, 0x1020304050607080900000000000000000000000000000000000000000000), (32,
     5, 0x203040506000000000000000000000000000000000000000000000000000000)),  # valid slice
    # start > end
    ("n(bytes,uint256,uint256)", (96, 7, 2, 10, 0x1020304050607080900000000000000000000000000000000000000000000), None),
    ("n(bytes,uint256,uint256)", (96, 2, 11, 10, 0x1020304050607080900000000000000000000000000000000000000000000),
     None),  # end > length
    ("n(bytes,uint256,uint256)", (96, 10, 10, 10, 0x1020304050607080900000000000000000000000000000000000000000000), (32,
     0)),  # empty at end
)


RUNS = (  # fixture, contract, calls, calldata lines
    pytest.param("evm/abi_encode_forms", "AbiEncodeForms", ABI_ENCODE_FORMS, (), id="abi_encode_forms-evm-via-ir"),
    pytest.param("evm/abi_decode_inputs", "AbiDecodeInputs", (), ABI_DECODE_INPUTS, id="abi_decode_inputs-evm-via-ir"),
    pytest.param("evm/typed_memory_reads_at_page_ends", "TypedMemoryReadsAtPageEnds", TYPED_MEMORY_READS_AT_PAGE_ENDS,
     (), id="typed_memory_reads_at_page_ends-evm-via-ir"),
    pytest.param("evm/array_widening_and_slice_encodings", "ArrayWideningAndSliceEncodings",
     ARRAY_WIDENING_AND_SLICE_ENCODINGS_CALLS, ARRAY_WIDENING_AND_SLICE_ENCODINGS_LINES,
     id="array_widening_and_slice_encodings-evm-via-ir"),
    pytest.param("evm/calldata_parameter_validation", "CalldataParameterValidation", (), CALLDATA_PARAMETER_VALIDATION,
     id="calldata_parameter_validation-evm-via-ir"),
)


@pytest.mark.parametrize("fixture, contract, cases, lines", RUNS)
def test_abi_codec_forms(harness, fixture, contract, cases, lines):
    app = harness.deploy(compile_app(harness, fixture, True, "evm"), contract)
    wrong = []
    for sig, args, kinds, values in cases:
        try:
            got = evm_call(harness, app, sig, args, kinds, reverts=values is REVERTS, budget_pool=12)
        except Exception as error:  # the harness raises on another outcome than the row's
            got = f"{type(error).__name__}: {error}"[:300]
        if got != values:
            wrong.append((sig, args, got, values))
    assert not wrong, (len(wrong), wrong[:20])
    replay_expectation_lines(harness, app, lines, budget_pool=12)
