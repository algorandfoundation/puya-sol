"""Calls and statements in every form the language has: the order arguments are evaluated in, explicit
conversions, statements and their scopes, push, pop and new on arrays, function pointers, user-defined operators and
library calls, struct constructors and built-in functions, the ABI encoding functions, events and errors by where
they are declared, and calls to a contract created with new.
Expectations: solc 0.8.38 on an EVM."""
import pytest

from framework.dual import dual_call
from framework.evm import evm_call_events, words

REVERTS = None  # in place of results: the call reverts
ADDRESS = ("address",)
BOOL = ("bool",)
BOOL_UINT256 = ("bool", "uint256")
BYTES = ("bytes",)
BYTES_UINT256_BYTES32 = ("bytes", "uint256", "bytes32")
BYTES_UINT256_BYTES4 = ("bytes", "uint256", "bytes4")
NOTHING = ()
STRING = ("string",)
STRING_BYTES = ("string", "bytes")
STRING_UINT256 = ("string", "uint256")
UINT128_BOOL_BOOL = ("uint128", "bool", "bool")
UINT256 = ("uint256",)
UINT256_BOOL_BYTES = ("uint256", "bool", "bytes")
UINT256_STRING = ("uint256", "string")
UINT256_UINT256 = ("uint256", "uint256")
UINT8 = ("uint8",)
UINT8_UINT8_UINT256 = ("uint8", "uint8", "uint256")

EVALUATION_ORDER_OF_ARGUMENTS_VIA_IR = (  # signature, arguments, result types, results, events
    ("orderPos()", (), UINT256_UINT256, (123, 123)),
    ("orderNamed()", (), UINT256_UINT256, (231, 123)),  # legacy: (231, 231)
    ("structNamed()", (), UINT256_UINT256, (231, 123)),  # legacy: (231, 231)
    ("structPos()", (), UINT256_UINT256, (123, 123)),
    ("structStorageNamed()", (), UINT256_UINT256, (231, 123)),  # legacy: (231, 231)
    ("reqErr(bool)", (True,), UINT256, (12,)),
    ("x()", (), UINT256, (12,)),
    ("reqErr(bool)", (False,), UINT256, REVERTS),
    ("reqStr(bool)", (True,), UINT256, (7,)),
    ("x()", (), UINT256, (7,)),
    ("reqStr(bool)", (False,), UINT256, REVERTS),
    ("reqCondEffect(uint256)", (3,), UINT256, (31,)),
    ("reqCondEffect(uint256)", (0,), UINT256, REVERTS),
    ("emitOrder()", (), UINT256, (123,), (words(0x6482da72b484e801f9c6fb8ee72f66cfbe0fd38ebb06513c2db3c5ab6854a8bb, 2,
     1, 3),)),
    ("emitNamed()", (), UINT256, (123,), (words(0x6482da72b484e801f9c6fb8ee72f66cfbe0fd38ebb06513c2db3c5ab6854a8bb, 3,
     2, 1),)),
    ("binOrder()", (), UINT256_UINT256, (10, 5123)),  # legacy: (10, 3215)
    ("addmodOrder()", (), UINT256_UINT256, (0, 123)),  # legacy: (0, 321)
    ("mulmodOrder()", (), UINT256_UINT256, (2, 423)),  # legacy: (2, 324)
    ("ptrOrder()", (), UINT256_UINT256, (123, 9123)),  # legacy: (123, 1239)
    ("ptrLocal(bool)", (False,), UINT256_UINT256, (123, 123)),
    ("ptrLocal(bool)", (True,), UINT256_UINT256, (321, 123)),
    ("boundOrder()", (), UINT256_UINT256, (1002, 12)),  # legacy: (1002, 21)
    ("boundMem()", (), UINT256_UINT256, (8, 8)),
    ("superChain()", (), UINT256_UINT256, (15, 654)),  # legacy: (15, 456)
    ("superPub()", (), UINT256, (7,)),
    ("basePub()", (), UINT256, (204,)),
    ("partialTup()", (), UINT256_UINT256, (123, 123123)),
    ("partialAssign()", (), UINT256_UINT256, (23, 123123)),
    ("discard()", (), UINT256, (12345,)),
    ("fact(uint256)", (10,), UINT256, (3628800,)),
    ("isEven(uint256)", (7,), BOOL, (False,)),
    ("isOdd(uint256)", (7,), BOOL, (True,)),
    ("memAlias()", (), UINT256, (97079,)),
    ("condCall(bool)", (True,), UINT256_UINT256, (1, 1)),
    ("condCall(bool)", (False,), UINT256_UINT256, (2, 2)),
    ("shortCircuit(bool)", (True,), BOOL_UINT256, (True, 1)),
    ("shortCircuit(bool)", (False,), BOOL_UINT256, (False, 2)),
    ("assignOrder()", (), UINT256_UINT256, (2, 21)),
    ("compoundOrder()", (), UINT256_UINT256, (7, 21)),
    ("revertErr(bool)", (True,), UINT256, REVERTS),
    ("revertErr(bool)", (False,), UINT256, (5,)),
    ("namedErr()", (), UINT256, (12,)),  # legacy: 21
    ("pubv(uint256)", (4,), UINT256, (13,)),
)

EVALUATION_ORDER_OF_ARGUMENTS_LEGACY = (  # signature, arguments, result types, results
    ("orderPos()", (), UINT256_UINT256, (123, 123)),
    ("orderNamed()", (), UINT256_UINT256, (231, 231)),  # via-IR: (231, 123)
    ("structNamed()", (), UINT256_UINT256, (231, 231)),  # via-IR: (231, 123)
    ("structPos()", (), UINT256_UINT256, (123, 123)),
    ("structStorageNamed()", (), UINT256_UINT256, (231, 231)),  # via-IR: (231, 123)
    ("reqErr(bool)", (True,), UINT256, (12,)),
    ("x()", (), UINT256, (12,)),
    ("reqErr(bool)", (False,), UINT256, REVERTS),
    ("reqStr(bool)", (True,), UINT256, (7,)),
    ("x()", (), UINT256, (7,)),
    ("reqStr(bool)", (False,), UINT256, REVERTS),
    ("reqCondEffect(uint256)", (3,), UINT256, (31,)),
    ("reqCondEffect(uint256)", (0,), UINT256, REVERTS),
    ("binOrder()", (), UINT256_UINT256, (10, 3215)),  # via-IR: (10, 5123)
    ("addmodOrder()", (), UINT256_UINT256, (0, 321)),  # via-IR: (0, 123)
    ("mulmodOrder()", (), UINT256_UINT256, (2, 324)),  # via-IR: (2, 423)
    ("ptrOrder()", (), UINT256_UINT256, (123, 1239)),  # via-IR: (123, 9123)
    ("ptrLocal(bool)", (False,), UINT256_UINT256, (123, 123)),
    ("ptrLocal(bool)", (True,), UINT256_UINT256, (321, 123)),
    ("boundOrder()", (), UINT256_UINT256, (1002, 21)),  # via-IR: (1002, 12)
    ("boundMem()", (), UINT256_UINT256, (8, 8)),
    ("superChain()", (), UINT256_UINT256, (15, 456)),  # via-IR: (15, 654)
    ("superPub()", (), UINT256, (7,)),
    ("basePub()", (), UINT256, (204,)),
    ("partialTup()", (), UINT256_UINT256, (123, 123123)),
    ("partialAssign()", (), UINT256_UINT256, (23, 123123)),
    ("discard()", (), UINT256, (12345,)),
    ("fact(uint256)", (10,), UINT256, (3628800,)),
    ("isEven(uint256)", (7,), BOOL, (False,)),
    ("isOdd(uint256)", (7,), BOOL, (True,)),
    ("memAlias()", (), UINT256, (97079,)),
    ("condCall(bool)", (True,), UINT256_UINT256, (1, 1)),
    ("condCall(bool)", (False,), UINT256_UINT256, (2, 2)),
    ("shortCircuit(bool)", (True,), BOOL_UINT256, (True, 1)),
    ("shortCircuit(bool)", (False,), BOOL_UINT256, (False, 2)),
    ("assignOrder()", (), UINT256_UINT256, (2, 21)),
    ("compoundOrder()", (), UINT256_UINT256, (7, 21)),
    ("revertErr(bool)", (True,), UINT256, REVERTS),
    ("revertErr(bool)", (False,), UINT256, (5,)),
    ("namedErr()", (), UINT256, (21,)),  # via-IR: 12
    ("pubv(uint256)", (4,), UINT256, (13,)),
)

EXPLICIT_CONVERSION_EDGES = (  # signature, arguments, result types, results
    ("u(uint256)", (2**256 - 1,), ("uint8", "uint16", "uint64", "uint72", "uint128", "uint248", "uint256"), (255, 65535,
     2**64 - 1, 2**72 - 1, 2**128 - 1, 2**248 - 1, 255)),
    ("u(uint256)", (0x1234567890abcdef1122334455667788990011223344556677889900aabbccdd,),
     ("uint8", "uint16", "uint64", "uint72", "uint128", "uint248", "uint256"), (221, 52445, 0x77889900aabbccdd,
     0x6677889900aabbccdd, 0x990011223344556677889900aabbccdd,
     0x34567890abcdef1122334455667788990011223344556677889900aabbccdd, 221)),
    ("uWiden(uint8,uint64,uint72)", (255, 2**64 - 1, 2**72 - 1),
     ("uint256", "uint128", "uint72", "uint16", "uint256", "uint64"), (255, 2**64 - 1, 2**64 - 1, 255, 2**72 - 1,
     2**64 - 1)),
    ("i(int256)", (-1,), ("int8", "int16", "int64", "int72", "int128", "int248", "int256"), (-1, -1, -1, -1, -1, -1,
     -1)),
    ("i(int256)", (-2**255,), ("int8", "int16", "int64", "int72", "int128", "int248", "int256"), (0, 0, 0, 0, 0, 0, 0)),
    ("i(int256)", (32640,), ("int8", "int16", "int64", "int72", "int128", "int248", "int256"), (-128, 32640, 32640,
     32640, 32640, 32640, -128)),
    ("i(int256)", (-0x1234567890abcdef1122334455667788990011223344556677889900aabbcc80,),
     ("int8", "int16", "int64", "int72", "int128", "int248", "int256"), (-128, 13184, -0x77889900aabbcc80,
     -0x6677889900aabbcc80, 0x66ffeeddccbbaa99887766ff55443380,
     -0x34567890abcdef1122334455667788990011223344556677889900aabbcc80, -128)),
    ("iWiden(int8,int64,int72)", (-128, -2**63, -2**71), ("int256", "int128", "int72", "int16", "int256", "int64"),
     (-128, -2**63, -2**63, -128, -2**71, 0)),
    ("iWiden(int8,int64,int72)", (127, 2**63 - 1, 2**71 - 1), ("int256", "int128", "int72", "int16", "int256", "int64"),
     (127, 2**63 - 1, 2**63 - 1, 127, 2**71 - 1, -1)),
    ("ui(uint256,int256)", (2**256 - 1, -1),
     ("int256", "uint256", "uint8", "int8", "uint64", "int64", "uint128", "int128"), (-1, 2**256 - 1, 255, -1,
     2**64 - 1, -1, 2**128 - 1, -1)),
    ("ui(uint256,int256)", (200, -56), ("int256", "uint256", "uint8", "int8", "uint64", "int64", "uint128", "int128"),
     (200, 2**256 - 56, 200, -56, 2**64 - 56, 200, 2**128 - 56, 200)),
    ("ui(uint256,int256)", (2**63, -2**127),
     ("int256", "uint256", "uint8", "int8", "uint64", "int64", "uint128", "int128"), (2**63,
     0xffffffffffffffffffffffffffffffff80000000000000000000000000000000, 0, 0, 0, -2**63, 2**127, 2**63)),
    ("ub(uint256)", (0x1234567890abcdef1122334455667788990011223344556677889900aabbccdd,),
     ("bytes4", "bytes32", "bytes1", "bytes8", "bytes5", "bytes20", "bytes9"), (bytes.fromhex("aabbccdd"),
     words(0x1234567890abcdef1122334455667788990011223344556677889900aabbccdd), bytes.fromhex("dd"),
     bytes.fromhex("77889900aabbccdd"), bytes.fromhex("00aabbccdd"),
     bytes.fromhex("55667788990011223344556677889900aabbccdd"), bytes.fromhex("6677889900aabbccdd"))),
    ("bu(bytes32)", (words(0xa1a2a3a4a5a6a7a8a9aaabacadaeafb0b1b2b3b4b5b6b7b8b9babbbcbdbebfc0),),
     ("uint32", "uint256", "uint8", "uint64", "uint40", "uint160", "uint72"), (2711790500,
     0xa1a2a3a4a5a6a7a8a9aaabacadaeafb0b1b2b3b4b5b6b7b8b9babbbcbdbebfc0, 161, 0xa1a2a3a4a5a6a7a8, 0xa1a2a3a4a5,
     0xa1a2a3a4a5a6a7a8a9aaabacadaeafb0b1b2b3b4, 0xa1a2a3a4a5a6a7a8a9)),
    ("bb(bytes32)", (words(0xa1a2a3a4a5a6a7a8a9aaabacadaeafb0b1b2b3b4b5b6b7b8b9babbbcbdbebfc0),),
     ("bytes2", "bytes4", "bytes32", "bytes1", "bytes16", "bytes31", "bytes32", "bytes8"), (bytes.fromhex("a1a2"),
     bytes.fromhex("a1a20000"), words(0xa100000000000000000000000000000000000000000000000000000000000000),
     bytes.fromhex("a1"), bytes.fromhex("a1a2a3a4a5a6a7a8a9aaabacadaeafb0"),
     bytes.fromhex("a1a2a3a4a5a6a7a8a9aaabacadaeafb0b1b2b3b4b5b6b7b8b9babbbcbdbebf"),
     words(0xa1a2a3a4a5a6a7a8a9aaabacadaeafb0b1b2b3b4b5b6b7b8b9babbbcbdbebf00), bytes.fromhex("a1a2a3a4a5a6a7a8"))),
    ("ad(address,uint256,bytes32)", ("0x00112233445566778899aabbccddeeff00112233", 2**256 - 1,
     words(0xa1a2a3a4a5a6a7a8a9aaabacadaeafb0b1b2b3b4b5b6b7b8b9babbbcbdbebfc0)),
     ("address", "uint160", "bytes20", "address", "uint256", "address", "address", "bytes32", "bytes32"),
     ("0xffffffffffffffffffffffffffffffffffffffff", 0x112233445566778899aabbccddeeff00112233,
     bytes.fromhex("00112233445566778899aabbccddeeff00112233"), "0xa1a2a3a4a5a6a7a8a9aaabacadaeafb0b1b2b3b4",
     0x112233445566778899aabbccddeeff00112233, "0xadaeafb0b1b2b3b4b5b6b7b8b9babbbcbdbebfc0",
     "0x00112233445566778899aabbccddeeff00112233",
     words(0x112233445566778899aabbccddeeff00112233000000000000000000000000),
     words(0x112233445566778899aabbccddeeff00112233))),
    ("ad(address,uint256,bytes32)", ("0x00112233445566778899aabbccddeeff00112233", 57005,
     words(0xa1a2a3a4a5a6a7a8a9aaabacadaeafb0b1b2b3b4b5b6b7b8b9babbbcbdbebfc0)),
     ("address", "uint160", "bytes20", "address", "uint256", "address", "address", "bytes32", "bytes32"),
     ("0x000000000000000000000000000000000000dead", 0x112233445566778899aabbccddeeff00112233,
     bytes.fromhex("00112233445566778899aabbccddeeff00112233"), "0xa1a2a3a4a5a6a7a8a9aaabacadaeafb0b1b2b3b4",
     0x112233445566778899aabbccddeeff00112233, "0xadaeafb0b1b2b3b4b5b6b7b8b9babbbcbdbebfc0",
     "0x00112233445566778899aabbccddeeff00112233",
     words(0x112233445566778899aabbccddeeff00112233000000000000000000000000),
     words(0x112233445566778899aabbccddeeff00112233))),
    ("ct(address)", ("0x00112233445566778899aabbccddeeff00112233",), ("address", "address", "address"),
     ("0x00112233445566778899aabbccddeeff00112233", "0x00112233445566778899aabbccddeeff00112233",
     "0x00112233445566778899aabbccddeeff00112233")),
    ("en(uint256)", (0,), UINT8_UINT8_UINT256, (0, 0, 0)),
    ("en(uint256)", (2,), UINT8_UINT8_UINT256, (2, 2, 2)),
    ("en(uint256)", (3,), UINT8_UINT8_UINT256, REVERTS),
    ("en(uint256)", (2**64,), UINT8_UINT8_UINT256, REVERTS),
    ("en(uint256)", (2**256 - 1,), UINT8_UINT8_UINT256, REVERTS),
    ("en8(uint8)", (2,), UINT8, (2,)),
    ("en8(uint8)", (3,), UINT8, REVERTS),
    ("enDiscard(uint256)", (1,), UINT256, (7,)),
    ("enDiscard(uint256)", (3,), UINT256, REVERTS),
    ("bs(bytes)", (b"hello world",), ("string", "bytes32", "bytes32"), ("hello world",
     words(0x47173285a8d7341e5e972fc677286384f802f8ef42a5ec5f03bbfa254cb01fad),
     words(0x47173285a8d7341e5e972fc677286384f802f8ef42a5ec5f03bbfa254cb01fad))),
    ("bn(bytes)", (bytes.fromhex("0102030405"),), ("bytes32", "bytes4", "bytes1", "bytes16"),
     (words(0x102030405000000000000000000000000000000000000000000000000000000), bytes.fromhex("01020304"),
     bytes.fromhex("01"), bytes.fromhex("01020304050000000000000000000000"))),
    ("bn(bytes)", (b"",), ("bytes32", "bytes4", "bytes1", "bytes16"), (bytes(32), bytes(4), bytes.fromhex("00"),
     bytes(16))),
    ("bn(bytes)", (bytes.fromhex("abababababababababababababababababababababababababababababababababababababababab"),),
     ("bytes32", "bytes4", "bytes1", "bytes16"),
     (words(0xabababababababababababababababababababababababababababababababab), bytes.fromhex("abababab"),
     bytes.fromhex("ab"), bytes.fromhex("abababababababababababababababab"))),
    ("bn(bytes)", (words(0xcdcdcdcdcdcdcdcdcdcdcdcdcdcdcdcdcdcdcdcdcdcdcdcdcdcdcdcdcdcdcdcd),),
     ("bytes32", "bytes4", "bytes1", "bytes16"),
     (words(0xcdcdcdcdcdcdcdcdcdcdcdcdcdcdcdcdcdcdcdcdcdcdcdcdcdcdcdcdcdcdcdcd), bytes.fromhex("cdcdcdcd"),
     bytes.fromhex("cd"), bytes.fromhex("cdcdcdcdcdcdcdcdcdcdcdcdcdcdcdcd"))),
    ("bnCd(bytes)", (bytes.fromhex("0102030405060708"),), ("bytes32", "bytes4", "bytes4", "bytes2"),
     (words(0x102030405060708000000000000000000000000000000000000000000000000), bytes.fromhex("01020304"),
     bytes.fromhex("02030405"), bytes.fromhex("0304"))),
    ("bnCd(bytes)",
     (bytes.fromhex("abababababababababababababababababababababababababababababababababababababababab"),),
     ("bytes32", "bytes4", "bytes4", "bytes2"),
     (words(0xabababababababababababababababababababababababababababababababab), bytes.fromhex("abababab"),
     bytes.fromhex("abababab"), bytes.fromhex("abab"))),
    ("bnCd(bytes)", (bytes.fromhex("0102"),), ("bytes32", "bytes4", "bytes4", "bytes2"), REVERTS),
    ("lit()", (),
     ("bytes4", "bytes4", "bytes32", "bytes1", "bytes2", "bytes4", "uint8", "int8", "uint256", "address", "address"),
     (bytes.fromhex("12345678"), bytes.fromhex("61620000"), words("hello"), bytes.fromhex("01"), bytes.fromhex("0102"),
     bytes(4), 255, -128, 2**255, "0x0000000000000000000000000000000000000000",
     "0x000000000000000000000000000000000000dead")),
    ("udvt(uint256,int256,bytes32,address,bool)", (2**256 - 1, -3,
     words(0xa1a2a3a4a5a6a7a8a9aaabacadaeafb0b1b2b3b4b5b6b7b8b9babbbcbdbebfc0),
     "0x00112233445566778899aabbccddeeff00112233", True),
     ("uint128", "int8", "bytes4", "address", "bool", "uint128", "int256"), (2**128 - 1, -3, bytes.fromhex("a1a2a3a4"),
     "0x00112233445566778899aabbccddeeff00112233", True, 255, -3)),
    ("boolc(bool)", (True,), BOOL, (True,)),
    ("chain(uint256)", (0x1234567890abcdef1122334455667788990011223344556677889900aabbccdd,),
     ("int256", "uint256", "bytes32"), (-35, 0x77889900aabbccdd,
     words(0xaabbccdd00000000000000000000000000000000000000000000000000000000))),
    ("signNarrowWiden(int256)", (-1,), ("int16", "int256", "uint256", "int128"), (-1, -3, 2**256 - 1, -2)),
    ("signNarrowWiden(int256)", (128,), ("int16", "int256", "uint256", "int128"), (-128, -384, 2**256 - 128, 127)),
    ("signNarrowWiden(int256)", (-2**63,), ("int16", "int256", "uint256", "int128"), (0, 0, 0, -2**63 - 1)),
)

STATEMENT_FORMS_AND_SCOPES = (  # signature, arguments, result types, results
    ("loopDefault()", (), UINT256, (567,)),
    ("loopDefaultTypes()", (), UINT256, (0,)),
    ("whileDefault()", (), UINT256, (0,)),
    ("shadow()", (), UINT256, (232171,)),
    ("doWhileCont()", (), UINT256_UINT256, (9, 5)),
    ("doWhileCondEffect()", (), UINT256, (4123,)),
    ("doWhileOnce()", (), UINT256, (1,)),
    ("doWhileBreak()", (), UINT256, (10011,)),
    ("forPostEffect()", (), UINT256, (102222,)),
    ("forNoParts()", (), UINT256, (310,)),
    ("condEffects()", (), UINT256, (20511123,)),
    ("nested()", (), UINT256, (1063,)),
    ("retInLoops(uint256)", (6,), UINT256, (0,)),
    ("retInLoops(uint256)", (0,), UINT256, (2**256 - 5,)),
    ("retInLoops(uint256)", (77,), UINT256, (999,)),
    ("uncheckedScope(uint256)", (0,), UINT256, REVERTS),
    ("uncheckedScope(uint256)", (5,), UINT256, (4,)),
    ("uncheckedCallChecked(uint256)", (0,), UINT256, REVERTS),
    ("uncheckedCallChecked(uint256)", (3,), UINT256, (2,)),
    ("checkedAfterUnchecked(uint256)", (0,), UINT256, REVERTS),
    ("checkedAfterUnchecked(uint256)", (2,), UINT256, (1,)),
    ("tupleDecl()", (), UINT256_UINT256, REVERTS),
    ("discardRevert(uint256,uint256)", (1, 0), UINT256, REVERTS),
    ("discardRevert(uint256,uint256)", (1, 2), UINT256, (1,)),
    ("discardSub(uint256,uint256)", (1, 2), UINT256, REVERTS),
    ("discardSub(uint256,uint256)", (2, 1), UINT256, (1,)),
    ("discardIndex(uint256)", (2,), UINT256, (1,)),
    ("discardIndex(uint256)", (3,), UINT256, REVERTS),
    ("discardCond(bool)", (True,), UINT256, (134,)),
    ("discardCond(bool)", (False,), UINT256, (234,)),
    ("assignInCond(uint256)", (1,), UINT256, (11501,)),
    ("assignInCond(uint256)", (4,), UINT256, (904,)),
    ("fnPtrDefault(bool)", (False,), UINT256, (5,)),
    ("fnPtrDefault(bool)", (True,), UINT256, REVERTS),
    ("condTuple(bool)", (True,), UINT256_UINT256, (1, 2)),
    ("condTuple(bool)", (False,), UINT256_UINT256, (3, 4)),
    ("memAliasLoop()", (), UINT256, (909192,)),
    ("storagePtrLoop()", (), UINT256, (135,)),
    ("wrap8()", (), UINT256, (11,)),
    ("deleteLocal()", (), UINT256, (0,)),
    ("earlyRet(uint256)", (1,), UINT256, (6,)),
    ("earlyRet(uint256)", (4,), UINT256, (9,)),
    ("namedRetDefault(bool)", (True,), UINT256_BOOL_BYTES, (1, True, bytes.fromhex("ff"))),
    ("namedRetDefault(bool)", (False,), UINT256_BOOL_BYTES, (0, False, b"")),
)

ARRAY_PUSH_POP_NEW_FORMS = (  # signature, arguments, result types, results
    ("pushDirty()", (), UINT256, (708,)),
    ("pushDirtyStruct()", (), UINT256, (56,)),
    ("pushDirtySmall()", (), UINT256, (102197121,)),
    ("popClears()", (), ("uint256", "uint256", "uint256"), (7, 0, 1)),
    ("popStructClears()", (), ("uint256", "uint256", "uint256", "uint256"), (1, 2, 0, 0)),
    ("popEmpty()", (), UINT256, REVERTS),
    ("pushRet()", (), UINT256, (42516923,)),
    ("pushStructRef()", (), UINT256, (0x170668b9e4483,)),
    ("pushNested()", (), UINT256, (33045634,)),
    ("pushDyn()", (), UINT256_STRING, (1237, "a string that is longer than thirty-two bytes for sure")),
    ("bytesPush(uint256)", (0,), BYTES_UINT256_BYTES32, (b"", 0, bytes(32))),
    ("bytesPush(uint256)", (31,), BYTES_UINT256_BYTES32,
     (bytes.fromhex("0102030405060708090a0b0c0d0e0f101112131415161718191a1b1c1d1e1f"), 31,
     words(0x102030405060708090a0b0c0d0e0f101112131415161718191a1b1c1d1e1f3e))),
    ("bytesPush(uint256)", (32,), BYTES_UINT256_BYTES32,
     (words(0x102030405060708090a0b0c0d0e0f101112131415161718191a1b1c1d1e1f20), 32, words(65))),
    ("bytesPush(uint256)", (33,), BYTES_UINT256_BYTES32,
     (bytes.fromhex("0102030405060708090a0b0c0d0e0f101112131415161718191a1b1c1d1e1f2021"), 33, words(67))),
    ("bytesPop(uint256,uint256)", (33, 1), ("bytes", "bytes32", "bytes32", "bytes32"),
     (words(0x102030405060708090a0b0c0d0e0f101112131415161718191a1b1c1d1e1f20), words(65),
     words(0x102030405060708090a0b0c0d0e0f101112131415161718191a1b1c1d1e1f20), bytes(32))),
    ("bytesPop(uint256,uint256)", (33, 2), ("bytes", "bytes32", "bytes32", "bytes32"),
     (bytes.fromhex("0102030405060708090a0b0c0d0e0f101112131415161718191a1b1c1d1e1f"),
     words(0x102030405060708090a0b0c0d0e0f101112131415161718191a1b1c1d1e1f3e), bytes(32), bytes(32))),
    ("bytesPop(uint256,uint256)", (32, 1), ("bytes", "bytes32", "bytes32", "bytes32"),
     (bytes.fromhex("0102030405060708090a0b0c0d0e0f101112131415161718191a1b1c1d1e1f"),
     words(0x102030405060708090a0b0c0d0e0f101112131415161718191a1b1c1d1e1f3e), bytes(32), bytes(32))),
    ("bytesPop(uint256,uint256)", (40, 9), ("bytes", "bytes32", "bytes32", "bytes32"),
     (bytes.fromhex("0102030405060708090a0b0c0d0e0f101112131415161718191a1b1c1d1e1f"),
     words(0x102030405060708090a0b0c0d0e0f101112131415161718191a1b1c1d1e1f3e), bytes(32), bytes(32))),
    ("bytesPop(uint256,uint256)", (5, 5), ("bytes", "bytes32", "bytes32", "bytes32"), (b"", bytes(32), bytes(32),
     bytes(32))),
    ("bytesPushRef()", (), BYTES, (bytes.fromhex("41004333"),)),
    ("bytesPopEmpty()", (), UINT256, REVERTS),
    ("strPush()", (), STRING_UINT256, ("hi!", 3)),
    ("newArrays(uint256)", (0,), ("uint256", "uint256", "uint256", "uint256", "uint256"), (0, 0, 0, 0, 0)),
    ("newArrays(uint256)", (1,), ("uint256", "uint256", "uint256", "uint256", "uint256"), (0, 1, 1, 1, 101)),
    ("newArrays(uint256)", (4,), ("uint256", "uint256", "uint256", "uint256", "uint256"), (246, 4, 4, 4, 404)),
    ("newHuge(uint256)", (2**64,), UINT256, REVERTS),
    ("newHuge(uint256)", (2**255,), UINT256, REVERTS),
    ("newBytesHuge(uint256)", (2**64,), UINT256, REVERTS),
    ("literals()", (), UINT256_UINT256, (336, 433232)),
    ("concat(bytes,string)", (bytes.fromhex("010203"), "hello"), ("bytes", "string", "bytes", "uint256"),
     (bytes.fromhex("010203aabb112268656c6c6f6c6974"), "hellostlit\x01\x02\x03", b"", 0)),
    ("concat(bytes,string)", (b"", ""), ("bytes", "string", "bytes", "uint256"), (bytes.fromhex("aabb11226c6974"),
     "stlit", b"", 0)),
)

BYTES_CAST_PUSH_POP_BASES = (  # signature, arguments, result types, results
    ("structMember()", (), STRING_UINT256, ("abC", 32)),
    ("mappingEntry()", (), STRING, ("xyz",)),
    ("arrayElem()", (), STRING, ("qr",)),
    ("ptr()", (), STRING_BYTES, ("1234", bytes.fromhex("090a"))),
    ("paren()", (), STRING, ("abc",)),
    ("cond(bool)", (True,), STRING_BYTES, ("pA", bytes.fromhex("01"))),
    ("cond(bool)", (False,), STRING_BYTES, ("p", bytes.fromhex("0141"))),
    ("long()", (), STRING_UINT256, ("012345678901234567890123456789", 3330)),
)

FUNCTION_POINTERS_OPERATORS_LIBRARIES = (  # signature, arguments, result types, results
    ("fp01(uint256)", (1,), UINT256, (6,)),
    ("fp01(uint256)", (5,), UINT256, (18,)),
    ("fp02(uint256)", (3,), UINT256, (664675,)),
    ("fp03(uint256)", (0,), UINT256, REVERTS),
    ("fp03(uint256)", (1,), UINT256, (2,)),
    ("fp03(uint256)", (2,), UINT256, REVERTS),
    ("op01(uint128,uint128)", (5, 7), UINT128_BOOL_BOOL, (2**128 - 13, False, True)),
    ("op01(uint128,uint128)", (9, 9), UINT128_BOOL_BOOL, (2**128 - 19, True, False)),
    ("op01(uint128,uint128)", (2**128 - 1, 1), UINT128_BOOL_BOOL, REVERTS),
    ("lib01(uint256)", (4,), UINT256, (28,)),
    ("lib01(uint256)", (6,), UINT256, (50,)),
    ("ov01()", (), UINT256, (6631,)),
    ("ms01(uint256)", (7,), UINT256, (0xfffffffffffffffffffffffffffffffffffffffffffffffffffffffffffffc32,)),
    ("lt01()", (), ("uint256", "int256", "int256", "bytes32", "bytes4", "address"),
     (0x8000000000000000000000000000000000000000000000001bc16d674ec9519a, 4, -2**255,
     words(0x9e62630000000000000000000000000000000000000000000000000000000000), b"sVVx",
     "0x0000000000000000000000000000000000000000")),
    ("st01(uint256)", (200,), UINT256, (5,)),
    ("st01(uint256)", (3,), UINT256, REVERTS),
    ("st01v(bool)", (True,), NOTHING, ()),
    ("st01v(bool)", (False,), NOTHING, REVERTS),
    ("st02(bool)", (True,), UINT256, (111100002,)),
    ("st02(bool)", (False,), UINT256, (10101012,)),
)

STRUCT_CONSTRUCTION_AND_BUILTIN_CALLS = (  # signature, arguments, result types, results
    ("sc01(uint256)", (4,), UINT256_STRING, (25424421, "str")),
    ("sc02(uint256)", (3,), UINT256, (30506,)),
    ("cd01(bytes,uint256[])", (bytes.fromhex("0102030405060708"), [5, 6, 7]), BYTES_UINT256_BYTES4,
     (bytes.fromhex("0506"), 408, bytes.fromhex("01020304"))),
    ("cd01(bytes,uint256[])", (bytes.fromhex("010203"), [5, 6]), BYTES_UINT256_BYTES4, REVERTS),
    ("cd01(bytes,uint256[])", (bytes.fromhex("0102030405"), [5]), BYTES_UINT256_BYTES4, REVERTS),
    ("nw01(uint256)", (1,), UINT256, (115594,)),
    ("nw01(uint256)", (3,), UINT256, (125594,)),
    ("nwBig(uint256)", (200,), UINT256, (200005016,)),
    ("nwBig(uint256)", (1,), UINT256, (1000048,)),
    ("ec(bytes32,uint8,bytes32,bytes32)", (words(0x102030405060708090a0b0c0d0e0f101112131415161718191a1b1c1d1e1f20), 28,
     words(0x354dcca918a233f69a0f8b4948ec1f3b68b316713eed1eec639fd294ff24e0e0),
     words(0x1a3632aa97a6b3c798550e9b9127e7666ff7f10e8e0a0f08a83a679fb754554e)), ADDRESS,
     ("0x4a62316623ad457f02cdc5d997ded67a383ec569",)),
    ("ec(bytes32,uint8,bytes32,bytes32)", (words(0x102030405060708090a0b0c0d0e0f101112131415161718191a1b1c1d1e1f20), 29,
     words(0x354dcca918a233f69a0f8b4948ec1f3b68b316713eed1eec639fd294ff24e0e0),
     words(0x1a3632aa97a6b3c798550e9b9127e7666ff7f10e8e0a0f08a83a679fb754554e)), ADDRESS,
     ("0x0000000000000000000000000000000000000000",)),
    ("ec(bytes32,uint8,bytes32,bytes32)", (words(0x102030405060708090a0b0c0d0e0f101112131415161718191a1b1c1d1e1f20), 28,
     bytes(32), words(0x1a3632aa97a6b3c798550e9b9127e7666ff7f10e8e0a0f08a83a679fb754554e)), ADDRESS,
     ("0x0000000000000000000000000000000000000000",)),
    ("mt01()", (), ("uint256", "int256", "string", "bytes4", "uint8", "uint8"), (2**128 - 1, -2**63,
     "StructConstructionAndBuiltinCalls", bytes.fromhex("c0e668ec"), 2, 0)),
)

ABI_ENCODE_CALL_AND_DECODE_FORMS = (  # signature, arguments, result types, results
    ("e1(uint256)", (9,), BYTES, (bytes.fromhex("1ba84e0800000000000000000000000000000000000000000000000000000000"
     "0000000900000000000000000000000000000000000000000000000000000000"
     "0000004000000000000000000000000000000000000000000000000000000000"
     "0000000178000000000000000000000000000000000000000000000000000000" "00000000"),)),
    ("e2(uint256)", (9,), BYTES, (bytes.fromhex("1ba84e0800000000000000000000000000000000000000000000000000000000"
     "0000000900000000000000000000000000000000000000000000000000000000"
     "0000004000000000000000000000000000000000000000000000000000000000"
     "0000000179000000000000000000000000000000000000000000000000000000" "00000000"),)),
    ("e3(uint256)", (9,), BYTES, (bytes.fromhex("1ba84e0800000000000000000000000000000000000000000000000000000000"
     "0000000900000000000000000000000000000000000000000000000000000000"
     "0000004000000000000000000000000000000000000000000000000000000000"
     "000000017a000000000000000000000000000000000000000000000000000000" "00000000"),)),
    ("e4(uint256)", (9,), BYTES, (bytes.fromhex("1ba84e0800000000000000000000000000000000000000000000000000000000"
     "0000000900000000000000000000000000000000000000000000000000000000"
     "0000004000000000000000000000000000000000000000000000000000000000"
     "0000000178000000000000000000000000000000000000000000000000000000"
     "0000000001020304000000000000000000000000000000000000000000000000" "0000000000000009017301"),)),
    ("d1(bytes)", (words(77, 64, 7, "decoded"),), UINT256_STRING, (77, "decoded")),
    ("d2(uint256)", (9,), ("(uint256,string)",), ((9, "s"),)),
    ("d3(uint256)", (9,), UINT256_STRING, (9, "s")),
    ("ret7(uint256)", (9,), ("bytes", "bytes", "bytes", "bytes", "uint256", "string", "(uint256,string)"),
     (bytes.fromhex("01"), bytes.fromhex("0202"), bytes.fromhex("030303"), bytes.fromhex("04040404"), 9, "why", (9,
     "s"))),
)

EVENT_AND_ERROR_DECLARATION_SITES = (  # signature, arguments, result types, results, events
    ("t1()", (), NOTHING, (), (words(0xf196745cb6c193223a31ea74a57d4c9948c05f6a2f481008aff46aa41c47d71b, 1),
     words(0xe0f8818d1e4fea1c180aa383a25db6d5199f1d500f36bdcd9dd7c56178ff901, 2),
     words(0xe0f8818d1e4fea1c180aa383a25db6d5199f1d500f36bdcd9dd7c56178ff901, 7),
     words(0x9603cbca0b62ac08c78b546b891fd8d8d5ad23abf0d37b428cef4b910895274e, 4660, 32, 2,
     0x6869000000000000000000000000000000000000000000000000000000000000), words(1, 2, 3),
     words(0xfb7be352b84af5785a69451f6c20fec766e88b7d740a97311da535b1dd1a9a99, 1),
     words(0x561275b73219ade08ee7ef0bd658140d3387ce08ea3b3facd2b639afc36157e3, 1, 2),
     words(0x3db2a12a1fcfb6e2e0de8666c64b3244166edb7b25b200204a8d0cca9b65cf37))),
    ("t2(uint256[])", ([1, 2],), NOTHING, (), (words(0x8925cc3abc2efac60f7eac7ef3181d5b3110f4c0e8e100d0d989c4c7e7651c83,
     0x63e57b7e0a24ff169bb363e59f36b0915aa2f3e9019c2a7d1167b1b3a1db9202,
     0xe90b7bceb6e7df5418fb78d8ee546e97c83a08bbccc01a0644d599ccd2a7c2e0, 64, 160, 2, 1, 2, 2,
     0x102000000000000000000000000000000000000000000000000000000000000),
     words(0xd269e5761e900384921ea9b5ba573d628f47adef017efdf365ee7e24347f0981, 32, 5, 64, 4, "five"))),
    ("t2(uint256[])", ([],), NOTHING, (), (words(0x8925cc3abc2efac60f7eac7ef3181d5b3110f4c0e8e100d0d989c4c7e7651c83,
     0x63e57b7e0a24ff169bb363e59f36b0915aa2f3e9019c2a7d1167b1b3a1db9202,
     0xe90b7bceb6e7df5418fb78d8ee546e97c83a08bbccc01a0644d599ccd2a7c2e0, 64, 96, 0, 2,
     0x102000000000000000000000000000000000000000000000000000000000000),
     words(0xd269e5761e900384921ea9b5ba573d628f47adef017efdf365ee7e24347f0981, 32, 5, 64, 4, "five"))),
    ("t3(uint256[])", ([3, 4, 5],), NOTHING, (),
     (words(0x3c14ae406cd4fe26ae3efa9b68e301713d8d2e26328ca2f19005ee949680a68d, 2**256 - 1, 1,
     0x102030400000000000000000000000000000000000000000000000000000000, 2**256 - 2,
     0xa0b0c0000000000000000000000000000000000000000000000000000000000, 48879),
     words(0xb05520b676043ed14fbeee9df9f739ace20e176b02a7199b7bd68a5366e44feb,
     0xec7d891cf4cee81045f97f832e1c8e0cd3eb12a7c78c3353c7f4235f56d6824,
     0xf1885eda54b7a053318cd41e2093220dab15d65381b1157a3633a83bfd5c9239,
     0x64b16db378c99c5c8fb5c5eda89c08147cd4982dc1b5ff9d3caa7ad85cbca9f3))),
    ("t4()", (), NOTHING, (), (words(0x8925cc3abc2efac60f7eac7ef3181d5b3110f4c0e8e100d0d989c4c7e7651c83,
     0xe380556cb10c91e9ffc0893260ba9dfd315f3cfd38617cceaa18171f4df1f653,
     0xad3228b676f7d3cd4284a5443f17f1962b36e491b30a40b2405849e597ba5fb5, 64, 160, 2, 1, 2, 43,
     "stored string longer than thirty", "-two bytes!"),)),
    ("er(uint256)", (1,), UINT256, REVERTS),
    ("er(uint256)", (2,), UINT256, REVERTS),
    ("er(uint256)", (3,), UINT256, REVERTS),
    ("er(uint256)", (4,), UINT256, REVERTS),
    ("er(uint256)", (5,), UINT256, REVERTS),
    ("er(uint256)", (6,), UINT256, REVERTS),
    ("er(uint256)", (7,), UINT256, REVERTS),
    ("er(uint256)", (8,), UINT256, REVERTS),
    ("er(uint256)", (9,), UINT256, REVERTS),
    ("er(uint256)", (10,), UINT256, REVERTS),
    ("er(uint256)", (11,), UINT256, REVERTS),
    ("er(uint256)", (12,), UINT256, REVERTS),
    ("er(uint256)", (13,), UINT256, (13,)),
    ("erDyn(string,bool)", ("dynamic reason", False), UINT256, REVERTS),
    ("erDyn(string,bool)", ("", False), UINT256, REVERTS),
    ("erDyn(string,bool)", ("x", True), UINT256, (1,)),
)

CALLS_TO_CREATED_CHILD = (  # signature, arguments, result types, results
    ("mk()", (), NOTHING, ()),
    ("tr(uint256)", (4,), UINT256_STRING, (10, "ok")),
    ("trNew()", (), UINT256, (5,)),
    ("memMut()", (), UINT256, (705,)),
    ("bytesMut()", (), UINT256, REVERTS),
    ("storMut()", (), UINT256, (905,)),
    ("storBytesMut()", (), UINT256, REVERTS),
    ("order()", (), UINT256_UINT256, (203, 123)),
    ("partialRet()", (), UINT256, (123,)),
    ("getter()", (), UINT256, (10,)),
    ("structCall()", (), ("uint256", "string", "uint8", "int8", "bool", "bytes4", "uint256"), (42, "str", 9, 5, True,
     bytes.fromhex("ff00ff00"), 413)),
)


RUNS = (  # fixture, contract, ABI profile, via-IR, compiler arguments, deploy options, fee, budget pool, calls
    pytest.param("evm/evaluation_order_of_arguments", "EvaluationOrderOfArguments", "evm", True, ("--events", "evm"),
     {}, 40_000, 8, EVALUATION_ORDER_OF_ARGUMENTS_VIA_IR, id="evaluation_order_of_arguments-evm-via-ir"),
    pytest.param("evm/evaluation_order_of_arguments", "EvaluationOrderOfArguments", "evm", False, ("--events", "evm"),
     {}, 40_000, 8, EVALUATION_ORDER_OF_ARGUMENTS_LEGACY, id="evaluation_order_of_arguments-evm-legacy"),
    pytest.param("evm/evaluation_order_of_arguments", "EvaluationOrderOfArguments", "arc4", True, (), {}, 40_000, 8,
     EVALUATION_ORDER_OF_ARGUMENTS_VIA_IR, id="evaluation_order_of_arguments-arc4-via-ir"),
    pytest.param("evm/explicit_conversion_edges", "ExplicitConversionEdges", "evm", True, (), {}, 40_000, 8,
     EXPLICIT_CONVERSION_EDGES, id="explicit_conversion_edges-evm-via-ir"),
    pytest.param("evm/statement_forms_and_scopes", "StatementFormsAndScopes", "evm", True, (), {}, 40_000, 12,
     STATEMENT_FORMS_AND_SCOPES, id="statement_forms_and_scopes-evm-via-ir"),
    pytest.param("evm/statement_forms_and_scopes", "StatementFormsAndScopes", "evm", False, (), {}, 40_000, 12,
     STATEMENT_FORMS_AND_SCOPES, id="statement_forms_and_scopes-evm-legacy"),
    pytest.param("evm/statement_forms_and_scopes", "StatementFormsAndScopes", "arc4", True, (), {}, 40_000, 12,
     STATEMENT_FORMS_AND_SCOPES, id="statement_forms_and_scopes-arc4-via-ir"),
    pytest.param("evm/array_push_pop_new_forms", "ArrayPushPopNewForms", "evm", True, (), {}, 80_000, 15,
     ARRAY_PUSH_POP_NEW_FORMS, id="array_push_pop_new_forms-evm-via-ir"),
    pytest.param("evm/array_push_pop_new_forms", "ArrayPushPopNewForms", "evm", False, (), {}, 80_000, 15,
     ARRAY_PUSH_POP_NEW_FORMS, id="array_push_pop_new_forms-evm-legacy"),
    pytest.param("evm/array_push_pop_new_forms", "ArrayPushPopNewForms", "arc4", True, (), {}, 80_000, 15,
     ARRAY_PUSH_POP_NEW_FORMS, id="array_push_pop_new_forms-arc4-via-ir"),
    pytest.param("evm/bytes_cast_push_pop_bases", "BytesCastPushPopBases", "evm", True, (), {}, 40_000, 12,
     BYTES_CAST_PUSH_POP_BASES, id="bytes_cast_push_pop_bases-evm-via-ir"),
    pytest.param("evm/function_pointers_operators_libraries", "FunctionPointersOperatorsLibraries", "evm", True, (), {},
     40_000, 12, FUNCTION_POINTERS_OPERATORS_LIBRARIES, id="function_pointers_operators_libraries-evm-via-ir"),
    pytest.param("evm/struct_construction_and_builtin_calls", "StructConstructionAndBuiltinCalls", "evm", True, (), {},
     80_000, 15, STRUCT_CONSTRUCTION_AND_BUILTIN_CALLS, id="struct_construction_and_builtin_calls-evm-via-ir"),
    pytest.param("evm/abi_encode_call_and_decode_forms", "AbiEncodeCallAndDecodeForms", "evm", True, (), {}, 80_000, 15,
     ABI_ENCODE_CALL_AND_DECODE_FORMS, id="abi_encode_call_and_decode_forms-evm-via-ir"),
    pytest.param("evm/event_and_error_declaration_sites", "EventAndErrorDeclarationSites", "evm", True,
     ("--events", "evm"), {}, 40_000, 12, EVENT_AND_ERROR_DECLARATION_SITES,
     id="event_and_error_declaration_sites-evm-via-ir"),
    pytest.param("evm/calls_to_created_child", "CallsToCreatedChild", "evm", True, (),
     {"extra_funding_microalgos": 30_000_000}, 120_000, 12, CALLS_TO_CREATED_CHILD,
     id="calls_to_created_child-evm-via-ir"),
    pytest.param("evm/calls_to_created_child", "CallsToCreatedChild", "evm", False, (),
     {"extra_funding_microalgos": 30_000_000}, 120_000, 12, CALLS_TO_CREATED_CHILD,
     id="calls_to_created_child-evm-legacy"),
)


@pytest.mark.parametrize("fixture, contract, profile, via_ir, arguments, deploy, extra_fee, budget_pool, cases", RUNS)
def test_call_and_statement_forms(
        harness, fixture, contract, profile, via_ir, arguments, deploy, extra_fee, budget_pool, cases):
    artifact = harness.compile(f"puyasolRegression/contracts/{fixture}.sol", via_yul_behavior=via_ir,
                               extra_args=["--contract-abi", profile, *arguments])
    app = harness.deploy(artifact, contract, **deploy)
    evm_events = profile == "evm" and "--events" in arguments  # then a log is an event's topics and data, as on the EVM
    wrong = []
    for sig, args, kinds, values, *events in cases:
        try:
            if evm_events and values is not REVERTS:
                got = evm_call_events(harness, app, sig, args, kinds, extra_fee=extra_fee, budget_pool=budget_pool)
                values = (values, events[0] if events else ())
            else:
                got = dual_call(harness, app, profile, sig, args, kinds, reverts=values is REVERTS, signed=True,
                                extra_fee=extra_fee, budget_pool=budget_pool)
        except Exception as error:  # the harness raises on another outcome than the row's
            got = f"{type(error).__name__}: {error}"[:300]
        if got != values:
            wrong.append((sig, args, got, values))
    assert not wrong, (len(wrong), wrong[:20])
