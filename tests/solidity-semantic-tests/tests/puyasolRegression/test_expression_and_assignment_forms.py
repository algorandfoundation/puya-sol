"""Expressions and assignments in every form the language has: member names that are also built-in members, library
functions named like the members of type(T) taken as function values, tuple assignments, operators, literals and
meta types, assignment targets, calldata references and slices, memory aliases, tuples that copy between storage
and memory, mapping keys of every type, constants used inside unchecked blocks, struct constructors with named
fields, and shifts nested in shift amounts.
Expectations: solc 0.8.38 on an EVM."""
import pytest

from framework.dual import dual_call
from framework.evm import evm_call_events, words

REVERTS = None  # in place of results: the call reverts
BOOL = ("bool",)
BOOL_BOOL = ("bool", "bool")
BOOL_BOOL_BOOL = ("bool", "bool", "bool")
BOOL_BOOL_UINT256 = ("bool", "bool", "uint256")
BOOL_UINT8 = ("bool", "uint8")
BYTES = ("bytes",)
BYTES1 = ("bytes1",)
BYTES1_UINT256 = ("bytes1", "uint256")
BYTES32 = ("bytes32",)
BYTES4 = ("bytes4",)
BYTES4_BYTES_UINT256 = ("bytes4", "bytes", "uint256")
BYTES_BYTES1 = ("bytes", "bytes1")
BYTES_UINT256 = ("bytes", "uint256")
INT256 = ("int256",)
INT256_INT256 = ("int256", "int256")
INT8 = ("int8",)
INT8_INT8 = ("int8", "int8")
NOTHING = ()
STRING = ("string",)
STRING_ARRAY2_UINT8_ARRAY2_ARRAY2_UINT256 = ("string[2]", "uint8[2][2]", "uint256")
STRING_BYTES = ("string", "bytes")
STRING_UINT256 = ("string", "uint256")
UINT16_INT32_UINT256 = ("uint16", "int32", "uint256")
UINT256 = ("uint256",)
UINT256_ARRAY = ("uint256[]",)
UINT256_ARRAY2_UINT256 = ("uint256[2]", "uint256")
UINT256_ARRAY_UINT256 = ("uint256[]", "uint256")
UINT256_INT256 = ("uint256", "int256")
UINT256_UINT256 = ("uint256", "uint256")
UINT256_UINT256_BYTES = ("uint256", "uint256", "bytes")
UINT256_UINT256_UINT256 = ("uint256", "uint256", "uint256")
UINT256_UINT64_UINT256 = ("uint256", "uint64", "uint256")
UINT256_UINT8_UINT256 = ("uint256", "uint8", "uint256")
UINT64 = ("uint64",)
UINT64_BOOL = ("uint64", "bool")
UINT8 = ("uint8",)
UINT8_ARRAY3_INT8_ARRAY2_UINT256_ARRAY2 = ("uint8[3]", "int8[2]", "uint256[2]")
UINT8_INT16_BOOL = ("uint8", "int16", "bool")
UINT8_UINT8 = ("uint8", "uint8")
UINT8_UINT8_BOOL = ("uint8", "uint8", "bool")

MEMBER_NAMES_LIKE_BUILTINS = (  # signature, arguments, result types, results
    ("v()", (), UINT256, (26,)),
    ("f1()", (), UINT256, (35,)),
    ("f2((uint256,uint256,uint256,uint256,uint256,uint256))", ((1, 2, 3, 4, 5, 6),), UINT256, (22,)),
    ("f3()", (), ("uint256", "uint64", "uint8"), (4, 6, 1)),
    ("f4(bool,uint256)", (True, 4), UINT256, (7,)),
    ("f4(bool,uint256)", (False, 4), UINT256, (12,)),
    ("f5()", (), UINT256, (19,)),
    ("f6()", (), UINT256, (0,)),
    ("f7(int256)", (-5,), INT256_INT256, (-5, -5)),
    ("f7(int256)", (-2**255,), INT256_INT256, (-2**255, -2**255)),
    ("f8(address)", ("0x000000000000000000000000000000000000dEaD",), BOOL_BOOL_BOOL, (True, False, True)),
    ("f8(address)", ("0x0000000000000000000000000000000000000000",), BOOL_BOOL_BOOL, (False, True, True)),
    ("f9()", (), ("bool", "uint256", "bytes1"), (True, 3, b"b")),
    ("f10()", (), ("bytes32", "bytes4", "bytes32"),
     (words(0x7521d1cadbcfa91eec65aa16715b94ffc1c9654ba57ea2ef1a2127bca1127a83), bytes.fromhex("39eabce6"),
     words(0xb30c6e011c2816674a43c08a53579e48c30e2158e65c09ae36edd17363863f98))),
    ("f11()", (), ("bytes4", "bool"), (bytes.fromhex("7c2efcba"), True)),
    ("f12(uint256)", (41,), UINT256_UINT256, (42, 1)),
    ("f13(((uint256,uint256[]),uint256))", (((1, [2, 3]), 4),), UINT256, (15,)),
    ("f14(uint256[2][])", ([[1, 2], [3, 4]],), UINT256, (319,)),
    ("f15(bool[],int8[],address[],bytes32[],string[])", ([True, False], [-128, 5],
     ["0x000000000000000000000000000000000000dEaD"], [words(2**256 - 1)], ["a", "b"]),
     ("bool", "int8", "address", "bytes32", "string"), REVERTS),
    ("f15(bool[],int8[],address[],bytes32[],string[])", ([False], [5], ["0x000000000000000000000000000000000000dEaD"],
     [bytes(32)], ["a"]), ("bool", "int8", "address", "bytes32", "string"), (True, 4,
     "0x0000000000000000000000000000000000000001", words(1), "zz")),
    ("f16()", (), UINT256, (6,)),
    ("f17(uint256)", (3,), UINT256, (1,)),
    ("f17(uint256)", (7,), UINT256, (2,)),
    ("f17(uint256)", (70,), UINT256, (3,)),
    ("f18(uint8)", (1,), BOOL_UINT8, (True, 0)),
    ("f18(uint8)", (0,), BOOL_UINT8, (False, 1)),
    ("f18(uint8)", (2,), BOOL_UINT8, REVERTS),
    ("f19(uint256)", (0,), UINT256, (4,)),
    ("f19(uint256)", (9,), UINT256, (4,)),
)

LIBRARY_FUNCTIONS_NAMED_LIKE_META_MEMBERS = (  # signature, arguments, result types, results
    ("f(uint256,uint256)", (3, 9), UINT256, (9,)),
    ("f2(uint256,uint256,bool)", (3, 9, False), UINT256, (3,)),
    ("h()", (), STRING, ("x",)),
    ("direct(uint256,uint256)", (3, 9), UINT256_UINT256, (9, 3)),
)

TUPLE_ASSIGNMENT_FORMS = (  # signature, arguments, result types, results
    ("condSwapLocal(bool,uint256,uint256)", (True, 1, 2), UINT256_UINT256, (2, 1)),
    ("condSwapLocal(bool,uint256,uint256)", (False, 1, 2), UINT256_UINT256, (1, 2)),
    ("condSwapState(bool,uint256,uint256)", (True, 1, 2), UINT256_UINT256, (2, 1)),
    ("condSwapState(bool,uint256,uint256)", (False, 1, 2), UINT256_UINT256, (1, 2)),
    ("condSwapParen(bool,uint256,uint256)", (True, 1, 2), UINT256_UINT256, (2, 1)),
    ("swapLocal(uint256,uint256)", (1, 2), UINT256_UINT256, (2, 1)),
    ("swapState(uint256,uint256)", (1, 2), UINT256_UINT256, (2, 1)),
    ("swapArr(uint256,uint256)", (1, 2), UINT256_UINT256, (2, 1)),
    ("swapStruct(uint256,uint256)", (1, 2), UINT256_UINT256, (2, 1)),
    ("swapMap(uint256,uint256)", (1, 2), UINT256_UINT256, (2, 1)),
    ("swapMem(uint256,uint256)", (1, 2), UINT256_UINT256, (2, 1)),
    ("rot3(uint256,uint256,uint256)", (1, 2, 3), UINT256_UINT256_UINT256, (2, 3, 1)),
    ("nested(uint256,uint256,uint256)", (1, 2, 3), UINT256_UINT256_UINT256, (3, 1, 2)),
    ("partialT()", (), UINT256_UINT256, (7, 9)),
    ("fromDecode(bytes)", (words(5, 6),), UINT256_UINT256, (5, 6)),
    ("idxSide()", (), UINT256_UINT256_UINT256, (5, 6, 2)),
    ("selfRef(uint256,uint256)", (1, 2), UINT256_UINT256_UINT256, (11, 2, 1)),
    ("condSide(uint256,uint256)", (1, 2), UINT256_UINT256_UINT256, (2, 1, 1)),
    ("fromPtr()", (), UINT256_UINT256, (9, 7)),
    ("condCalls(bool)", (True,), UINT256_UINT256, (7, 9)),
    ("condCalls(bool)", (False,), UINT256_UINT256, (1, 2)),
    ("mixed()", (), ("uint256", "int256", "bytes32"), (200, -3,
     words(0x6162000000000000000000000000000000000000000000000000000000000000))),
    ("strSwap()", (), ("string", "string"), ("one", "one")),
    ("dynSwap()", (), ("uint256", "uint256", "uint256", "uint256"), (1, 1, 1, 1)),
    ("condSwap3(uint256,uint256,uint256,uint256)", (0, 1, 2, 3), UINT256_UINT256_UINT256, (2, 3, 1)),
    ("condSwap3(uint256,uint256,uint256,uint256)", (1, 1, 2, 3), UINT256_UINT256_UINT256, (3, 1, 2)),
    ("condSwapMem(bool,uint256,uint256)", (True, 1, 2), UINT256_UINT256, (2, 1)),
)

OPERATORS_LITERALS_META_TYPES = (  # signature, arguments, result types, results
    ("lit1()", (), ("uint256", "uint256", "uint256", "uint256", "uint256"), (1000000000000000000, 1500, 16, 1000000,
     2**256 - 1)),
    ("lit2()", (), ("uint256", "uint256", "uint256", "uint256"), (1000000000000000000, 2000000000, 259200, 2437568)),
    ("lit3()", (), ("int256", "int8", "int256", "uint256"), (-1, -128, -3, 4)),
    ("lit4()", (), ("uint256", "uint256", "int256"), (5, 1, -2**255)),
    ("lit5()", (), ("bytes4", "bytes32", "bytes1", "bytes2"), (bytes.fromhex("12345678"), words("abc"),
     bytes.fromhex("ff"), bytes.fromhex("1234"))),
    ("lit6()", (), ("string", "bytes", "string"), ("a\nbA\xe9\xe9", bytes.fromhex("00ff10"), "h\xe9llo \U0001f600")),
    ("lit7()", (), ("address", "address", "uint160"), ("0x5b38da6a701c568545dcfcb03fcb875f56beddc4",
     "0xab8483f64d9c6d1ecf9b849ae677dd3315835cb2", 0x5b38da6a701c568545dcfcb03fcb875f56beddc4)),
    ("lit8()", (), ("bool", "bool", "uint8", "int16"), (True, False, 255, -32768)),
    ("meta()", (), ("uint256", "int256", "int256", "uint256", "uint8", "uint8"), (2**256 - 1, -2**255, 2**255 - 1,
     2**128 - 1, 2, 0)),
    ("metaName()", (), STRING, ("OperatorsLiteralsMetaTypes",)),
    ("shl1(uint8)", (3,), UINT256, (8,)),
    ("shl1(uint8)", (7,), UINT256, (128,)),
    ("shl1(uint8)", (8,), UINT256, (256,)),
    ("shl1(uint8)", (255,), UINT256, (2**255,)),
    ("exp2(uint8)", (7,), UINT256, (128,)),
    ("exp2(uint8)", (8,), UINT256, (256,)),
    ("exp2(uint8)", (0,), UINT256, (1,)),
    ("exp10(uint256)", (77,), UINT256, (0xdd15fe86affad91249ef0eb713f39ebeaa987b6e6fd2a0000000000000000000,)),
    ("exp10(uint256)", (78,), UINT256, REVERTS),
    ("exp10(uint256)", (2,), UINT256, (100,)),
    ("shrLit(uint256)", (4,), UINT256, (16,)),
    ("shrLit(uint256)", (300,), UINT256, (0,)),
    ("shrLit(uint256)", (2**200,), UINT256, (0,)),
    ("negLitShift(uint256)", (3,), INT256, (-1,)),
    ("negLitShift(uint256)", (2**100,), INT256, (-1,)),
    ("litCmp(uint8)", (199,), BOOL_BOOL, (True, False)),
    ("litCmp(uint8)", (255,), BOOL_BOOL, (False, True)),
    ("condLit(bool,uint8)", (True, 200), UINT256_INT256, (1, -1)),
    ("condLit(bool,uint8)", (False, 200), UINT256_INT256, (200, 2)),
    ("condStr(bool)", (True,), STRING_BYTES, ("abc", b"x")),
    ("condStr(bool)", (False,), STRING_BYTES, ("de", b"yz")),
    ("condBytesN(bool)", (True,), BYTES4, (bytes.fromhex("12345678"),)),
    ("condBytesN(bool)", (False,), BYTES4, (bytes(4),)),
    ("unary(int8,uint8,bool,bytes2)", (-5, 5, True, bytes.fromhex("0ff0")),
     ("int8", "uint8", "bool", "bytes2", "int256"), (5, 250, False, bytes.fromhex("f00f"), 5)),
    ("unary(int8,uint8,bool,bytes2)", (127, 255, False, bytes.fromhex("ffff")),
     ("int8", "uint8", "bool", "bytes2", "int256"), (-127, 0, True, bytes.fromhex("0000"), -127)),
    ("unary(int8,uint8,bool,bytes2)", (-128, 0, False, bytes.fromhex("0000")),
     ("int8", "uint8", "bool", "bytes2", "int256"), REVERTS),
    ("uncheckedNeg(int8)", (-128,), INT8, (-128,)),
    ("uncheckedNeg(int8)", (5,), INT8, (-5,)),
    ("incdec(uint8)", (5,), ("uint8", "uint8", "uint8", "uint8", "uint8"), (5, 5, 7, 7, 5)),
    ("incdec(uint8)", (255,), ("uint8", "uint8", "uint8", "uint8", "uint8"), REVERTS),
    ("incdec(uint8)", (254,), ("uint8", "uint8", "uint8", "uint8", "uint8"), REVERTS),
    ("en(uint8)", (2,), UINT8_UINT8_BOOL, (2, 2, True)),
    ("en(uint8)", (3,), UINT8_UINT8_BOOL, REVERTS),
    ("en(uint8)", (0,), UINT8_UINT8_BOOL, (0, 0, False)),
    ("enCmp(uint8,uint8)", (0, 2), BOOL_BOOL_BOOL, (True, False, False)),
    ("enCmp(uint8,uint8)", (2, 2), BOOL_BOOL_BOOL, (False, True, True)),
    ("enCmp(uint8,uint8)", (3, 1), BOOL_BOOL_BOOL, REVERTS),
    ("udvt(uint64)", (41,), UINT64_BOOL, (42, True)),
    ("udvt(uint64)", (2**64 - 1,), UINT64_BOOL, REVERTS),
    ("bidx(bytes4,uint256)", (bytes.fromhex("11223344"), 0), BYTES1_UINT256, (bytes.fromhex("11"), 4)),
    ("bidx(bytes4,uint256)", (bytes.fromhex("11223344"), 3), BYTES1_UINT256, (b"D", 4)),
    ("bidx(bytes4,uint256)", (bytes.fromhex("11223344"), 4), BYTES1_UINT256, REVERTS),
    ("bidx(bytes4,uint256)", (bytes.fromhex("11223344"), 2**70), BYTES1_UINT256, REVERTS),
    ("sc(bool)", (True,), BOOL_BOOL_UINT256, (True, True, 1)),
    ("sc(bool)", (False,), BOOL_BOOL_UINT256, (False, True, 2)),
    ("scDiv(uint256,uint256)", (4, 0), BOOL, (False,)),
    ("scDiv(uint256,uint256)", (4, 2), BOOL, (True,)),
    ("cmp(int8,int16,uint8,uint256)", (-1, -1, 255, 255), ("bool", "bool", "bool", "bool"), (False, True, False, True)),
    ("cmp(int8,int16,uint8,uint256)", (-128, 127, 0, 2**256 - 1), ("bool", "bool", "bool", "bool"), (True, False, True,
     False)),
    ("cmp(int8,int16,uint8,uint256)", (127, -32768, 255, 256), ("bool", "bool", "bool", "bool"), (False, False, True,
     False)),
    ("mixArith(uint8,uint16,int8,int32)", (255, 65280, -128, 16777216), UINT16_INT32_UINT256, (65535, -2147483648,
     16646400)),
    ("mixArith(uint8,uint16,int8,int32)", (255, 65281, 2, 3), UINT16_INT32_UINT256, REVERTS),
    ("mixArith(uint8,uint16,int8,int32)", (1, 2, -128, 16777217), UINT16_INT32_UINT256, REVERTS),
    ("mixArith(uint8,uint16,int8,int32)", (1, 2, -1, -2147483648), UINT16_INT32_UINT256, REVERTS),
    ("bitops(uint8,uint8,int8)", (204, 170, -127), ("uint8", "uint8", "uint8", "int8", "int8"), (136, 238, 102, -64,
     2)),
    ("bitops(uint8,uint8,int8)", (255, 1, 127), ("uint8", "uint8", "uint8", "int8", "int8"), (1, 255, 254, 63, -2)),
    ("bitops(uint8,uint8,int8)", (0, 0, -128), ("uint8", "uint8", "uint8", "int8", "int8"), (0, 0, 0, -64, 0)),
    ("divmod(int8,int8)", (-7, 2), INT8_INT8, (-3, -1)),
    ("divmod(int8,int8)", (7, -2), INT8_INT8, (-3, 1)),
    ("divmod(int8,int8)", (-128, -1), INT8_INT8, REVERTS),
    ("divmod(int8,int8)", (5, 0), INT8_INT8, REVERTS),
    ("divmod(int8,int8)", (-128, 127), INT8_INT8, (-1, -1)),
    ("expSigned(int8,uint8)", (-2, 7), INT8, (-128,)),
    ("expSigned(int8,uint8)", (-2, 8), INT8, REVERTS),
    ("expSigned(int8,uint8)", (2, 7), INT8, REVERTS),
    ("expSigned(int8,uint8)", (-1, 255), INT8, (-1,)),
    ("expSigned(int8,uint8)", (0, 0), INT8, (1,)),
    ("expSigned(int8,uint8)", (-128, 1), INT8, (-128,)),
    ("shlBig(uint8,uint256)", (1, 7), UINT8_UINT8, (128, 128)),
    ("shlBig(uint8,uint256)", (1, 8), UINT8_UINT8, (0, 0)),
    ("shlBig(uint8,uint256)", (3, 2**64), UINT8_UINT8, (0, 0)),
    ("shlBig(uint8,uint256)", (3, 2**256 - 1), UINT8_UINT8, (0, 0)),
    ("shrSigned(int8,uint256)", (-128, 7), INT8_INT8, (-1, -1)),
    ("shrSigned(int8,uint256)", (-128, 8), INT8_INT8, (-1, -1)),
    ("shrSigned(int8,uint256)", (-1, 2**64), INT8_INT8, (-1, -1)),
    ("shrSigned(int8,uint256)", (64, 2**256 - 1), INT8_INT8, (0, 0)),
    ("bytesOps(bytes4,bytes4,uint256)", (bytes.fromhex("12345678"), bytes.fromhex("ff00ff00"), 8),
     ("bytes4", "bytes4", "bytes4", "bytes4", "bytes4", "bool", "bool"), (bytes.fromhex("12005600"),
     bytes.fromhex("ed34a978"), bytes.fromhex("34567800"), bytes.fromhex("00123456"), bytes.fromhex("26ff2e00"), True,
     False)),
    ("bytesOps(bytes4,bytes4,uint256)", (bytes.fromhex("80000001"), bytes.fromhex("80000001"), 31),
     ("bytes4", "bytes4", "bytes4", "bytes4", "bytes4", "bool", "bool"), (bytes.fromhex("80000001"), bytes(4),
     bytes.fromhex("80000000"), bytes.fromhex("00000001"), bytes.fromhex("80000100"), False, True)),
    ("bytesOps(bytes4,bytes4,uint256)", (bytes.fromhex("ffffffff"), bytes(4), 32),
     ("bytes4", "bytes4", "bytes4", "bytes4", "bytes4", "bool", "bool"), (bytes(4), bytes.fromhex("ffffffff"), bytes(4),
     bytes(4), bytes.fromhex("00ff0000"), False, False)),
    ("bytesOps(bytes4,bytes4,uint256)", (bytes.fromhex("ffffffff"), bytes.fromhex("00000001"), 2**64),
     ("bytes4", "bytes4", "bytes4", "bytes4", "bytes4", "bool", "bool"), (bytes.fromhex("00000001"),
     bytes.fromhex("fffffffe"), bytes(4), bytes(4), bytes.fromhex("00ff0000"), False, False)),
)

ASSIGNMENT_AND_LVALUE_FORMS_VIA_IR = (  # signature, arguments, result types, results
    ("idxRebind(uint256[],uint256[])", ([1, 2, 3], [7, 8, 9]), UINT256, (3,)),
    ("argRebind(uint256[],uint256[])", ([1, 2, 3], [7, 8, 9]), UINT256_UINT256, (1, 7)),
    ("structRebind((uint256,uint64),(uint256,uint64))", ((1, 2), (7, 8)), UINT256_UINT256, (1, 7)),
    ("idxStructRebind(uint256[],uint256[])", ([1, 2, 3], [7, 8, 9]), UINT256_UINT256, (8, 7)),  # legacy: (14, 7)
    ("argOrder()", (), UINT256_UINT256, (2, 2)),  # legacy: (1, 2)
    ("tupOrder()", (), UINT256_ARRAY_UINT256, ((1, 99), 2)),
    ("structOrder()", (), UINT256_UINT256, (6, 6)),  # legacy: (1, 6)
    ("inl1()", (), UINT8_ARRAY3_INT8_ARRAY2_UINT256_ARRAY2, ((1, 2, 3), (1, -1), (1, 2))),
    ("inl2()", (), STRING_ARRAY2_UINT8_ARRAY2_ARRAY2_UINT256, (("a", "bc"), ((1, 2), (3, 4)), 3)),
    ("inl3(uint256)", (2,), UINT256, (30,)),
    ("inl3(uint256)", (3,), UINT256, REVERTS),
    ("del1(uint256[],(uint256,uint64))", ([1, 2, 3], (5, 6)), ("uint256", "uint256", "uint256", "uint64"), (3, 0, 0,
     6)),
    ("del2(uint256[])", ([1, 2, 3],), UINT256_ARRAY, ((1, 0, 3),)),
    ("del2(uint256[])", ([1],), UINT256_ARRAY, REVERTS),
    ("del3()", (), ("uint256", "uint256", "uint256", "uint64"), (20, 0, 3, 0)),
    ("del4(bytes,string,bool,int8)", (bytes.fromhex("0102"), "hi", True, -3), ("uint256", "uint256", "bool", "int8"),
     (0, 0, False, 0)),
    ("inc1(uint256)", (3,), UINT256_UINT256_UINT256, (5, 7, 7)),
    ("inc2()", (), UINT256_UINT64_UINT256, (1, 1, 2)),
    ("inc3(uint256[])", ([5, 6, 7],), UINT256_ARRAY_UINT256, ((6, 7, 7), 1)),
    ("inc4(uint8)", (254,), UINT8, (255,)),
    ("inc4(uint8)", (255,), UINT8, REVERTS),
    ("inc5(int8)", (-127,), INT8, (-128,)),
    ("inc5(int8)", (-128,), INT8, REVERTS),
    ("inc6(uint8)", (255,), UINT8, (0,)),
    ("inc7()", (), UINT256_UINT256, (4, 10)),
    ("by1(bytes,uint256)", (bytes.fromhex("00010203"), 3), BYTES, (bytes.fromhex("80810241"),)),
    ("by1(bytes,uint256)", (bytes.fromhex("00010203"), 4), BYTES, REVERTS),
    ("by2(uint256)", (5,), BYTES, (bytes.fromhex("80010203047f"),)),
    ("by2(uint256)", (6,), BYTES, REVERTS),
    ("ch1(uint8)", (200,), UINT256_UINT8_UINT256, (7, 200, 7)),
    ("ch2(uint256)", (5,), UINT256_UINT256, (15, 15)),
    ("ch3(uint256)", (3,), UINT256_UINT256, (10, 50)),  # legacy: (7, 28)
)

ASSIGNMENT_AND_LVALUE_FORMS_LEGACY = (  # signature, arguments, result types, results
    ("idxRebind(uint256[],uint256[])", ([1, 2, 3], [7, 8, 9]), UINT256, (3,)),
    ("argRebind(uint256[],uint256[])", ([1, 2, 3], [7, 8, 9]), UINT256_UINT256, (1, 7)),
    ("structRebind((uint256,uint64),(uint256,uint64))", ((1, 2), (7, 8)), UINT256_UINT256, (1, 7)),
    ("idxStructRebind(uint256[],uint256[])", ([1, 2, 3], [7, 8, 9]), UINT256_UINT256, (14, 7)),  # via-IR: (8, 7)
    ("argOrder()", (), UINT256_UINT256, (1, 2)),  # via-IR: (2, 2)
    ("tupOrder()", (), UINT256_ARRAY_UINT256, ((1, 99), 2)),
    ("structOrder()", (), UINT256_UINT256, (1, 6)),  # via-IR: (6, 6)
    ("inl1()", (), UINT8_ARRAY3_INT8_ARRAY2_UINT256_ARRAY2, ((1, 2, 3), (1, -1), (1, 2))),
    ("inl2()", (), STRING_ARRAY2_UINT8_ARRAY2_ARRAY2_UINT256, (("a", "bc"), ((1, 2), (3, 4)), 3)),
    ("inl3(uint256)", (2,), UINT256, (30,)),
    ("inl3(uint256)", (3,), UINT256, REVERTS),
    ("del1(uint256[],(uint256,uint64))", ([1, 2, 3], (5, 6)), ("uint256", "uint256", "uint256", "uint64"), (3, 0, 0,
     6)),
    ("del2(uint256[])", ([1, 2, 3],), UINT256_ARRAY, ((1, 0, 3),)),
    ("del2(uint256[])", ([1],), UINT256_ARRAY, REVERTS),
    ("del3()", (), ("uint256", "uint256", "uint256", "uint64"), (20, 0, 3, 0)),
    ("del4(bytes,string,bool,int8)", (bytes.fromhex("0102"), "hi", True, -3), ("uint256", "uint256", "bool", "int8"),
     (0, 0, False, 0)),
    ("inc1(uint256)", (3,), UINT256_UINT256_UINT256, (5, 7, 7)),
    ("inc2()", (), UINT256_UINT64_UINT256, (1, 1, 2)),
    ("inc3(uint256[])", ([5, 6, 7],), UINT256_ARRAY_UINT256, ((6, 7, 7), 1)),
    ("inc4(uint8)", (254,), UINT8, (255,)),
    ("inc4(uint8)", (255,), UINT8, REVERTS),
    ("inc5(int8)", (-127,), INT8, (-128,)),
    ("inc5(int8)", (-128,), INT8, REVERTS),
    ("inc6(uint8)", (255,), UINT8, (0,)),
    ("inc7()", (), UINT256_UINT256, (4, 10)),
    ("by1(bytes,uint256)", (bytes.fromhex("00010203"), 3), BYTES, (bytes.fromhex("80810241"),)),
    ("by1(bytes,uint256)", (bytes.fromhex("00010203"), 4), BYTES, REVERTS),
    ("by2(uint256)", (5,), BYTES, (bytes.fromhex("80010203047f"),)),
    ("by2(uint256)", (6,), BYTES, REVERTS),
    ("ch1(uint8)", (200,), UINT256_UINT8_UINT256, (7, 200, 7)),
    ("ch2(uint256)", (5,), UINT256_UINT256, (15, 15)),
    ("ch3(uint256)", (3,), UINT256_UINT256, (7, 28)),  # via-IR: (10, 50)
)

CALLDATA_REFERENCES_AND_SLICES_EVM = (  # signature, arguments, result types, results
    ("sl1(uint256[],uint256,uint256)", ([10, 20, 30, 40, 50], 1, 4), UINT256_UINT256_UINT256, (3, 90, 20)),
    ("sl1(uint256[],uint256,uint256)", ([10, 20, 30, 40, 50], 2, 2), UINT256_UINT256_UINT256, (0, 0, 999)),
    ("sl1(uint256[],uint256,uint256)", ([10, 20, 30, 40, 50], 3, 2), UINT256_UINT256_UINT256, REVERTS),
    ("sl1(uint256[],uint256,uint256)", ([10, 20, 30, 40, 50], 0, 6), UINT256_UINT256_UINT256, REVERTS),
    ("sl1(uint256[],uint256,uint256)", ([10, 20, 30, 40, 50], 2**64, 5), UINT256_UINT256_UINT256, REVERTS),
    ("sl2(uint256[],uint256,uint256,uint256)", ([10, 20, 30, 40, 50], 1, 4, 2), UINT256, (40,)),
    ("sl2(uint256[],uint256,uint256,uint256)", ([10, 20, 30, 40, 50], 1, 4, 3), UINT256, REVERTS),
    ("sl3(uint256[],uint256)", ([10, 20, 30, 40, 50], 2), UINT256_UINT256, (3, 2)),
    ("sl3(uint256[],uint256)", ([10, 20, 30, 40, 50], 5), UINT256_UINT256, (0, 5)),
    ("sl3(uint256[],uint256)", ([10, 20, 30, 40, 50], 6), UINT256_UINT256, REVERTS),
    ("sl4(uint256[],uint256,uint256)", ([10, 20, 30, 40, 50], 1, 3), UINT256_ARRAY, ((20, 30),)),
    ("sl4(uint256[],uint256,uint256)", ([10, 20, 30, 40, 50], 5, 5), UINT256_ARRAY, ((),)),
    ("sl5(uint256[])", ([10, 20, 30, 40, 50],), UINT256, (260,)),
    ("sl5(uint256[])", ([1],), UINT256, REVERTS),
    ("sl5(uint256[])", ([],), UINT256, REVERTS),
    ("sl6(bytes)", (bytes.fromhex("0102030405060708"),), BYTES4_BYTES_UINT256, (bytes.fromhex("01020304"),
     bytes.fromhex("05060708"), 4)),
    ("sl6(bytes)", (bytes.fromhex("010203"),), BYTES4_BYTES_UINT256, REVERTS),
    ("sl7(bytes,uint256,uint256)", (bytes.fromhex("0102030405060708"), 2, 5), BYTES_BYTES1, (bytes.fromhex("030405"),
     bytes.fromhex("03"))),
    ("sl7(bytes,uint256,uint256)", (bytes.fromhex("0102030405060708"), 5, 5), BYTES_BYTES1, REVERTS),
    ("sl8(bytes)", (bytes.fromhex("deadbeef00000000000000000000000000000000000000000000000000000000"
     "0000000700000000000000000000000000000000000000000000000000000000" "00000009"),), UINT256_UINT256, (7, 9)),
    ("sl8(bytes)", (bytes.fromhex("deadbeef00000000000000000000000000000000000000000000000000000000"
     "0000000700000000000000000000000000000000000000000000000000000000" "000009"),), UINT256_UINT256, REVERTS),
    ("sl9(bytes)", (bytes.fromhex("01020304"),), BYTES32,
     (words(0xf04887863766f8a30fa96d305a3989a8f84e3f2e501233edb995323e58419885),)),
    ("sl10(string)", ("hello",), BYTES_UINT256, (b"el", 5)),
    ("nest1(uint256[][],uint256,uint256)", ([[1, 2], [3], []], 0, 1), UINT256_UINT256_UINT256, (3, 2, 2)),
    ("nest1(uint256[][],uint256,uint256)", ([[1, 2], [3], []], 2, 0), UINT256_UINT256_UINT256, REVERTS),
    ("nest1(uint256[][],uint256,uint256)", ([[1, 2], [3], []], 3, 0), UINT256_UINT256_UINT256, REVERTS),
    ("nest2(uint256[][],uint256)", ([[1, 2], [3, 4, 5], []], 1), UINT256_ARRAY_UINT256, ((3, 4, 5), 12)),
    ("nest2(uint256[][],uint256)", ([[1, 2], [3, 4, 5], []], 2), UINT256_ARRAY_UINT256, ((), 0)),
    ("nest3(uint256[2][],uint256)", ([[1, 2], [3, 4]], 1), UINT256_ARRAY2_UINT256, ((3, 4), 4)),
    ("st1((uint256,uint256[],bytes),uint256)", ((7, [1, 2, 3], bytes.fromhex("aabb")), 2),
     ("uint256", "uint256", "uint256", "bytes", "bytes1"), (7, 3, 3, bytes.fromhex("aabb"), bytes.fromhex("aa"))),
    ("st1((uint256,uint256[],bytes),uint256)", ((7, [1, 2, 3], b""), 0),
     ("uint256", "uint256", "uint256", "bytes", "bytes1"), REVERTS),
    ("st2((uint256,uint256[],bytes)[],uint256,uint256)", ([(7, [1, 2, 3], bytes.fromhex("aabb")), (8, [4],
     bytes.fromhex("cc"))], 1, 0), UINT256_UINT256_BYTES, (8, 4, bytes.fromhex("cc"))),
    ("st3((uint8,int16,bool))", ((255, -2, True),), UINT8_INT16_BOOL, (255, -2, True)),
    ("st4((uint8,int16,bool)[],uint256)", ([(1, -1, False), (2, -32768, True)], 1), ("(uint8,int16,bool)", "int16"),
     ((2, -32768, True), -32768)),
    ("str1(string[],uint256)", (["a", "bcd", ""], 1), STRING_UINT256, ("bcd", 3)),
    ("str1(string[],uint256)", (["a", "bcd", ""], 2), STRING_UINT256, ("", 0)),
    ("cond1(bool,uint256[],uint256[])", (True, [10, 20, 30, 40, 50], [1, 2]), UINT256_UINT256, (5, 140)),
    ("cond1(bool,uint256[],uint256[])", (False, [10, 20, 30, 40, 50], [1, 2]), UINT256_UINT256, (2, 3)),
    ("reb1(uint256[],uint256[])", ([10, 20, 30, 40, 50], [1, 2]), UINT256_UINT256, (10, 1)),
    ("tup1(uint256[],uint256[])", ([10, 20, 30, 40, 50], [1, 2]), UINT256_UINT256, (1, 10)),
    ("len1(uint256[],bytes,string,uint256[3])", ([10, 20, 30, 40, 50], bytes.fromhex("010203"), "h\xe9llo", [1, 2, 3]),
     ("uint256", "uint256", "uint256", "uint256"), (5, 3, 6, 6)),
    ("idx1(uint256[],uint256)", ([10, 20, 30, 40, 50], 4), UINT256, (50,)),
    ("idx1(uint256[],uint256)", ([10, 20, 30, 40, 50], 5), UINT256, REVERTS),
    ("idx1(uint256[],uint256)", ([10, 20, 30, 40, 50], 2**256 - 1), UINT256, REVERTS),
    ("byt1(bytes,uint256)", (bytes.fromhex("0a0b"), 1), BYTES1, (bytes.fromhex("0b"),)),
    ("byt1(bytes,uint256)", (bytes.fromhex("0a0b"), 2), BYTES1, REVERTS),
    ("msgd(uint256)", (5,), ("bytes", "bytes4", "uint256"), (words(5), bytes.fromhex("e9ab4e49"), 36)),
)

CALLDATA_REFERENCES_AND_SLICES_ARC4 = (  # signature, arguments, result types, results
    ("sl1(uint256[],uint256,uint256)", ([10, 20, 30, 40, 50], 1, 4), UINT256_UINT256_UINT256, (3, 90, 20)),
    ("sl1(uint256[],uint256,uint256)", ([10, 20, 30, 40, 50], 2, 2), UINT256_UINT256_UINT256, (0, 0, 999)),
    ("sl1(uint256[],uint256,uint256)", ([10, 20, 30, 40, 50], 3, 2), UINT256_UINT256_UINT256, REVERTS),
    ("sl1(uint256[],uint256,uint256)", ([10, 20, 30, 40, 50], 0, 6), UINT256_UINT256_UINT256, REVERTS),
    ("sl1(uint256[],uint256,uint256)", ([10, 20, 30, 40, 50], 2**64, 5), UINT256_UINT256_UINT256, REVERTS),
    ("sl2(uint256[],uint256,uint256,uint256)", ([10, 20, 30, 40, 50], 1, 4, 2), UINT256, (40,)),
    ("sl2(uint256[],uint256,uint256,uint256)", ([10, 20, 30, 40, 50], 1, 4, 3), UINT256, REVERTS),
    ("sl3(uint256[],uint256)", ([10, 20, 30, 40, 50], 2), UINT256_UINT256, (3, 2)),
    ("sl3(uint256[],uint256)", ([10, 20, 30, 40, 50], 5), UINT256_UINT256, (0, 5)),
    ("sl3(uint256[],uint256)", ([10, 20, 30, 40, 50], 6), UINT256_UINT256, REVERTS),
    ("sl4(uint256[],uint256,uint256)", ([10, 20, 30, 40, 50], 1, 3), UINT256_ARRAY, ((20, 30),)),
    ("sl4(uint256[],uint256,uint256)", ([10, 20, 30, 40, 50], 5, 5), UINT256_ARRAY, ((),)),
    ("sl5(uint256[])", ([10, 20, 30, 40, 50],), UINT256, (260,)),
    ("sl5(uint256[])", ([1],), UINT256, REVERTS),
    ("sl5(uint256[])", ([],), UINT256, REVERTS),
    ("sl6(bytes)", (bytes.fromhex("0102030405060708"),), BYTES4_BYTES_UINT256, (bytes.fromhex("01020304"),
     bytes.fromhex("05060708"), 4)),
    ("sl6(bytes)", (bytes.fromhex("010203"),), BYTES4_BYTES_UINT256, REVERTS),
    ("sl7(bytes,uint256,uint256)", (bytes.fromhex("0102030405060708"), 2, 5), BYTES_BYTES1, (bytes.fromhex("030405"),
     bytes.fromhex("03"))),
    ("sl7(bytes,uint256,uint256)", (bytes.fromhex("0102030405060708"), 5, 5), BYTES_BYTES1, REVERTS),
    ("sl8(bytes)", (bytes.fromhex("deadbeef00000000000000000000000000000000000000000000000000000000"
     "0000000700000000000000000000000000000000000000000000000000000000" "00000009"),), UINT256_UINT256, (7, 9)),
    ("sl8(bytes)", (bytes.fromhex("deadbeef00000000000000000000000000000000000000000000000000000000"
     "0000000700000000000000000000000000000000000000000000000000000000" "000009"),), UINT256_UINT256, REVERTS),
    ("sl9(bytes)", (bytes.fromhex("01020304"),), BYTES32,
     (words(0xf04887863766f8a30fa96d305a3989a8f84e3f2e501233edb995323e58419885),)),
    ("sl10(string)", ("hello",), BYTES_UINT256, (b"el", 5)),
    ("nest1(uint256[][],uint256,uint256)", ([[1, 2], [3], []], 0, 1), UINT256_UINT256_UINT256, (3, 2, 2)),
    ("nest1(uint256[][],uint256,uint256)", ([[1, 2], [3], []], 2, 0), UINT256_UINT256_UINT256, REVERTS),
    ("nest1(uint256[][],uint256,uint256)", ([[1, 2], [3], []], 3, 0), UINT256_UINT256_UINT256, REVERTS),
    ("nest2(uint256[][],uint256)", ([[1, 2], [3, 4, 5], []], 1), UINT256_ARRAY_UINT256, ((3, 4, 5), 12)),
    ("nest2(uint256[][],uint256)", ([[1, 2], [3, 4, 5], []], 2), UINT256_ARRAY_UINT256, ((), 0)),
    ("nest3(uint256[2][],uint256)", ([[1, 2], [3, 4]], 1), UINT256_ARRAY2_UINT256, ((3, 4), 4)),
    ("st1((uint256,uint256[],bytes),uint256)", ((7, [1, 2, 3], bytes.fromhex("aabb")), 2),
     ("uint256", "uint256", "uint256", "bytes", "bytes1"), (7, 3, 3, bytes.fromhex("aabb"), bytes.fromhex("aa"))),
    ("st1((uint256,uint256[],bytes),uint256)", ((7, [1, 2, 3], b""), 0),
     ("uint256", "uint256", "uint256", "bytes", "bytes1"), REVERTS),
    ("st2((uint256,uint256[],bytes)[],uint256,uint256)", ([(7, [1, 2, 3], bytes.fromhex("aabb")), (8, [4],
     bytes.fromhex("cc"))], 1, 0), UINT256_UINT256_BYTES, (8, 4, bytes.fromhex("cc"))),
    ("st3((uint8,int16,bool))", ((255, -2, True),), UINT8_INT16_BOOL, (255, -2, True)),
    ("st4((uint8,int16,bool)[],uint256)", ([(1, -1, False), (2, -32768, True)], 1), ("(uint8,int16,bool)", "int16"),
     ((2, -32768, True), -32768)),
    ("str1(string[],uint256)", (["a", "bcd", ""], 1), STRING_UINT256, ("bcd", 3)),
    ("str1(string[],uint256)", (["a", "bcd", ""], 2), STRING_UINT256, ("", 0)),
    ("cond1(bool,uint256[],uint256[])", (True, [10, 20, 30, 40, 50], [1, 2]), UINT256_UINT256, (5, 140)),
    ("cond1(bool,uint256[],uint256[])", (False, [10, 20, 30, 40, 50], [1, 2]), UINT256_UINT256, (2, 3)),
    ("reb1(uint256[],uint256[])", ([10, 20, 30, 40, 50], [1, 2]), UINT256_UINT256, (10, 1)),
    ("tup1(uint256[],uint256[])", ([10, 20, 30, 40, 50], [1, 2]), UINT256_UINT256, (1, 10)),
    ("len1(uint256[],bytes,string,uint256[3])", ([10, 20, 30, 40, 50], bytes.fromhex("010203"), "h\xe9llo", [1, 2, 3]),
     ("uint256", "uint256", "uint256", "uint256"), (5, 3, 6, 6)),
    ("idx1(uint256[],uint256)", ([10, 20, 30, 40, 50], 4), UINT256, (50,)),
    ("idx1(uint256[],uint256)", ([10, 20, 30, 40, 50], 5), UINT256, REVERTS),
    ("idx1(uint256[],uint256)", ([10, 20, 30, 40, 50], 2**256 - 1), UINT256, REVERTS),
    ("byt1(bytes,uint256)", (bytes.fromhex("0a0b"), 1), BYTES1, (bytes.fromhex("0b"),)),
    ("byt1(bytes,uint256)", (bytes.fromhex("0a0b"), 2), BYTES1, REVERTS),
)

MEMORY_ALIAS_FORMS = (  # signature, arguments, result types, results
    ("al1()", (), UINT256_UINT256, (7, 7)),
    ("al2()", (), UINT256, (5,)),
    ("al3()", (), ("uint256", "uint256", "uint256", "uint256"), (9, 9, 4, 4)),
    ("al4()", (), UINT256_UINT256_UINT256, (8, 8, 8)),
    ("al6()", (), UINT256_UINT256, (1, 2)),
    ("al7()", (), ("uint256", "uint256", "uint256", "uint256"), (1, 0, 1, 0)),
    ("al8()", (), UINT256_UINT256, (0, 0)),
    ("al9()", (), UINT256, (42,)),
    ("al10()", (), UINT256, (3,)),
    ("al11()", (), UINT256, (6,)),
    ("al12()", (), BYTES, (bytes.fromhex("4100"),)),
    ("al13()", (), STRING, ("Xbc",)),
    ("al14()", (), UINT256_UINT256, (5, 6)),
    ("al15()", (), UINT256_UINT256, (1, 0)),
    ("al16()", (), UINT256, (1,)),
    ("al18()", (), UINT256_UINT256, (3, 5)),
    ("al19()", (), UINT256_UINT256_UINT256, (5, 0, 7)),
    ("al20()", (), ("uint256", "uint256", "uint256", "uint256"), (2, 1, 0, 3)),
    ("al23()", (), UINT256_UINT256, (1, 5)),
    ("al24()", (), UINT256, (105,)),
    ("al26()", (), UINT256_UINT256, (9, 9)),
    ("al28()", (), UINT256_UINT256, (4, 2)),
    ("al5(bool)", (True,), UINT256_UINT256, (5, 0)),
    ("al5(bool)", (False,), UINT256_UINT256, (0, 5)),
    ("al17(uint256[])", ([1, 2],), UINT256, (9,)),
    ("al21((uint256,uint64))", ((5, 6),), ("uint256", "uint64"), (77, 7)),
    ("al22(bool)", (True,), UINT256_UINT256, (9, 3)),
    ("al22(bool)", (False,), UINT256_UINT256, (1, 9)),
    ("al25(uint256[],uint256[])", ([1, 2], [3, 4]), UINT256_UINT256, (100, 1)),
    ("al27(string)", ("hey",), STRING_UINT256, ("he!", 3)),
    ("al27(string)", ("",), STRING_UINT256, ("", 0)),
)

CROSS_LOCATION_TUPLES_AND_CONDITIONAL_REFERENCES = (  # signature, arguments, result types, results
    ("ta1()", (), UINT256_UINT256_UINT256, (2, 1, 1)),
    ("ta2()", (), UINT256_UINT256_UINT256, (3, 10, 2)),
    ("ta3()", (), UINT256_UINT256, (3, 8)),
    ("ta4()", (), UINT256_UINT256_UINT256, (3, 12, 5)),
    ("ta5()", (), UINT256_UINT256_UINT256, (4, 42, 5)),
    ("ta6()", (), UINT256_UINT256_UINT256, (2, 1, 1)),
    ("ta7()", (), UINT256_UINT256_UINT256, (1, 2, 4)),
    ("ta8()", (), UINT256_UINT64_UINT256, (3, 4, 2)),
    ("ta9()", (), ("uint256", "bytes", "string"), (9, b"lit", "str")),
    ("ta10()", (), UINT256_UINT256_UINT256, (3, 2, 1)),
    ("pu1()", (), UINT256_UINT256_UINT256, (2, 11, 17)),
    ("pu2()", (), UINT256_UINT256_UINT256, (3, 12, 5)),
    ("pu3()", (), ("uint256", "string", "bytes"), (2, "abc", bytes.fromhex("414200"))),
    ("pu4()", (), UINT256_UINT256_UINT256, (3, 319, 9)),
    ("cr1(bool)", (True,), UINT256_UINT256, (360, 107)),
    ("cr1(bool)", (False,), UINT256_UINT256, (201, 260)),
    ("cr2(bool)", (True,), UINT256_UINT256, (11, 2)),
    ("cr2(bool)", (False,), UINT256_UINT256, (1, 12)),
    ("cr3(bool)", (True,), UINT256_UINT256, (91, 56)),
    ("cr3(bool)", (False,), UINT256_UINT256, (34, 91)),
    ("cr4(bool)", (True,), UINT256_UINT256, (2, 1)),
    ("cr4(bool)", (False,), UINT256_UINT256, (1, 7)),
    ("cr5(bool,uint256[])", (True, [1, 2, 3]), UINT256_UINT256_UINT256, (3, 2, 2)),
    ("cr5(bool,uint256[])", (False, [1, 2, 3]), UINT256_UINT256_UINT256, (1, 1, 1)),
    ("cr6(bool)", (True,), STRING_UINT256, ("abc", 6)),
    ("cr6(bool)", (False,), STRING_UINT256, ("stored", 1)),
    ("tm1(uint256)", (2,), UINT256_UINT256_UINT256, (12, 4, 0)),
    ("tm1(uint256)", (3,), UINT256_UINT256_UINT256, REVERTS),
    ("tm2()", (), ("uint256", "uint64", "bytes1", "uint256"), (1, 3, b"b", 5)),
    ("tm3()", (), UINT256, (9,)),
    ("tm4(bytes)", (words(64, 9, 3, 5, 6, 7),), UINT256_UINT256, (6, 12)),
)

MAPPING_KEY_TYPES = (  # signature, arguments, result types, results
    ("t1(uint8,uint256)", (255, 11), UINT256_UINT256, (11, 11)),
    ("t2(int8,uint256)", (-1, 12), UINT256_UINT256_UINT256, (12, 12, 12)),
    ("t2(int8,uint256)", (-128, 13), UINT256_UINT256_UINT256, (13, 13, 12)),
    ("t3(bool,uint256)", (True, 14), UINT256_UINT256, (14, 14)),
    ("t4(bytes4,uint256)", (bytes.fromhex("deadbeef"), 15), UINT256_UINT256, (15, 15)),
    ("t5(uint8,uint256)", (2, 16), UINT256_UINT256, (16, 16)),
    ("t6(uint64,uint256)", (2**64 - 1, 17), UINT256_UINT256, (17, 17)),
    ("t7(address,uint256)", ("0x5B38Da6a701c568545dCfcB03FcB875f56beddC4", 18), UINT256_UINT256_UINT256, (18, 18, 19)),
    ("t8(string,uint256)", ("abc", 19), ("uint256", "uint256", "uint256", "uint256"), (19, 19, 19, 19)),
    ("t8(string,uint256)", ("", 20), ("uint256", "uint256", "uint256", "uint256"), (20, 20, 20, 19)),
    ("t8(string,uint256)", ("a much longer key that exceeds thirty-two bytes in length!", 21),
     ("uint256", "uint256", "uint256", "uint256"), (21, 21, 21, 19)),
    ("t9(bytes,uint256)", (bytes.fromhex("0102"), 22), UINT256_UINT256_UINT256, (22, 22, 22)),
    ("t9(bytes,uint256)", (b"", 23), UINT256_UINT256_UINT256, (23, 23, 22)),
    ("t10(bytes32,int256,uint256)", (words(0xabababababababababababababababababababababababababababababababab), -5, 24),
     UINT256_UINT256, (25, 25)),
    ("t11(bytes4,uint256)", (bytes.fromhex("01020304"), 25), UINT256_UINT256, (25, 25)),
    ("t12(uint256,uint256)", (9, 26), UINT256_UINT256_UINT256, (2, 2, 27)),
    ("t13(uint256)", (27,), UINT256_UINT256, (27, 28)),
    ("t14(uint256)", (513,), UINT256, (7,)),
)

CONSTANTS_IN_UNCHECKED_BLOCKS = (  # signature, arguments, result types, results
    ("chk()", (), UINT256, REVERTS),
    ("unchk()", (), UINT256, (0,)),
    ("unchk8()", (), UINT8, (44,)),
    ("chk8()", (), UINT8, REVERTS),
    ("unchkNeg()", (), INT8, (-128,)),
    ("unchkFile()", (), UINT256, (0,)),
    ("unchkD()", (), UINT256, (2**256 - 1,)),
    ("unchkExpr()", (), UINT256, (1,)),
    ("chkUse()", (), UINT256, REVERTS),
)

STRUCT_FIELD_EVALUATION_ORDER = (  # signature, arguments, result types, results, events
    ("mk()", (), UINT256_UINT256, (1, 2)),
    ("mkNamed()", (), UINT256_UINT256, (4, 3)),
    ("mkRet()", (), ("(uint256,uint256)",), ((5, 6),)),
    ("mkStore()", (), UINT256_UINT256, (7, 8)),
    ("mkNested()", (), ("uint256", "uint256", "uint256", "uint256"), (9, 10, 11, 12)),
    ("mkEnc()", (), BYTES, (words(13, 14),)),
    ("mkEmit()", (), NOTHING, (), (words(0x8cde0f1c7772be7b2b8db62aca660e7ae4aa21d60c68cfb1a1c2a70b3c2e77b5, 15, 16),)),
    ("mkRev()", (), UINT256, REVERTS),
    ("mkRevRet()", (), ("(uint256,uint256)",), REVERTS),
)

NESTED_SHIFT_AMOUNTS = (  # signature, arguments, result types, results
    ("nested(uint256,uint64,uint256)", (5, 1, 3), UINT256, (1280,)),
    ("nested(uint256,uint64,uint256)", (2**128 - 1, 3, 2), UINT256, (0xffffffffffffffffffffffffffffffff000,)),
    ("siblings(uint256,uint64,uint256)", (5, 1, 3), UINT256, (48,)),
    ("nested2(uint64,uint256,uint256)", (1024, 16, 2), UINT64, (64,)),
    ("nested2(uint64,uint256,uint256)", (2**64 - 1, 255, 4), UINT64, (2**49 - 1,)),
)


RUNS = (  # fixture, contract, ABI profile, via-IR, compiler arguments, calls
    pytest.param("evm/member_names_like_builtins", "MemberNamesLikeBuiltins", "evm", True, (),
     MEMBER_NAMES_LIKE_BUILTINS, id="member_names_like_builtins-evm-via-ir"),
    pytest.param("evm/library_functions_named_like_meta_members", "LibraryFunctionsNamedLikeMetaMembers", "evm", True,
     (), LIBRARY_FUNCTIONS_NAMED_LIKE_META_MEMBERS, id="library_functions_named_like_meta_members-evm-via-ir"),
    pytest.param("evm/tuple_assignment_forms", "TupleAssignmentForms", "evm", True, (), TUPLE_ASSIGNMENT_FORMS,
     id="tuple_assignment_forms-evm-via-ir"),
    pytest.param("evm/tuple_assignment_forms", "TupleAssignmentForms", "evm", False, (), TUPLE_ASSIGNMENT_FORMS,
     id="tuple_assignment_forms-evm-legacy"),
    pytest.param("evm/operators_literals_meta_types", "OperatorsLiteralsMetaTypes", "evm", True, (),
     OPERATORS_LITERALS_META_TYPES, id="operators_literals_meta_types-evm-via-ir"),
    pytest.param("evm/assignment_and_lvalue_forms", "AssignmentAndLvalueForms", "evm", True, (),
     ASSIGNMENT_AND_LVALUE_FORMS_VIA_IR, id="assignment_and_lvalue_forms-evm-via-ir"),
    pytest.param("evm/assignment_and_lvalue_forms", "AssignmentAndLvalueForms", "evm", False, (),
     ASSIGNMENT_AND_LVALUE_FORMS_LEGACY, id="assignment_and_lvalue_forms-evm-legacy"),
    pytest.param("evm/calldata_references_and_slices", "CalldataReferencesAndSlices", "evm", True, (),
     CALLDATA_REFERENCES_AND_SLICES_EVM, id="calldata_references_and_slices-evm-via-ir"),
    pytest.param("evm/calldata_references_and_slices", "CalldataReferencesAndSlices", "arc4", True, (),
     CALLDATA_REFERENCES_AND_SLICES_ARC4, id="calldata_references_and_slices-arc4-via-ir"),
    pytest.param("evm/memory_alias_forms", "MemoryAliasForms", "evm", True, (), MEMORY_ALIAS_FORMS,
     id="memory_alias_forms-evm-via-ir"),
    pytest.param("evm/cross_location_tuples_and_conditional_references", "CrossLocationTuplesAndConditionalReferences",
     "evm", True, (), CROSS_LOCATION_TUPLES_AND_CONDITIONAL_REFERENCES,
     id="cross_location_tuples_and_conditional_references-evm-via-ir"),
    pytest.param("evm/cross_location_tuples_and_conditional_references", "CrossLocationTuplesAndConditionalReferences",
     "evm", False, (), CROSS_LOCATION_TUPLES_AND_CONDITIONAL_REFERENCES,
     id="cross_location_tuples_and_conditional_references-evm-legacy"),
    pytest.param("evm/mapping_key_types", "MappingKeyTypes", "evm", True, (), MAPPING_KEY_TYPES,
     id="mapping_key_types-evm-via-ir"),
    pytest.param("evm/constants_in_unchecked_blocks", "ConstantsInUncheckedBlocks", "evm", True, (),
     CONSTANTS_IN_UNCHECKED_BLOCKS, id="constants_in_unchecked_blocks-evm-via-ir"),
    pytest.param("evm/constants_in_unchecked_blocks", "ConstantsInUncheckedBlocks", "evm", False, (),
     CONSTANTS_IN_UNCHECKED_BLOCKS, id="constants_in_unchecked_blocks-evm-legacy"),
    pytest.param("evm/struct_field_evaluation_order", "StructFieldEvaluationOrder", "evm", True, ("--events", "evm"),
     STRUCT_FIELD_EVALUATION_ORDER, id="struct_field_evaluation_order-evm-via-ir"),
    pytest.param("evm/nested_shift_amounts", "NestedShiftAmounts", "evm", True, (), NESTED_SHIFT_AMOUNTS,
     id="nested_shift_amounts-evm-via-ir"),
)


@pytest.mark.parametrize("fixture, contract, profile, via_ir, arguments, cases", RUNS)
def test_expression_and_assignment_forms(harness, fixture, contract, profile, via_ir, arguments, cases):
    artifact = harness.compile(f"puyasolRegression/contracts/{fixture}.sol", via_yul_behavior=via_ir,
                               extra_args=["--contract-abi", profile, *arguments])
    app = harness.deploy(artifact, contract)
    evm_events = profile == "evm" and "--events" in arguments  # then a log is an event's topics and data, as on the EVM
    wrong = []
    for sig, args, kinds, values, *events in cases:
        try:
            if evm_events and values is not REVERTS:
                got = evm_call_events(harness, app, sig, args, kinds)
                values = (values, events[0] if events else ())
            else:
                got = dual_call(harness, app, profile, sig, args, kinds, reverts=values is REVERTS, signed=True)
        except Exception as error:  # the harness raises on another outcome than the row's
            got = f"{type(error).__name__}: {error}"[:300]
        if got != values:
            wrong.append((sig, args, got, values))
    assert not wrong, (len(wrong), wrong[:20])
