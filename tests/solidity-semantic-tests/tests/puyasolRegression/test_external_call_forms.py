"""Calls that leave the contract or go through a pointer: send and transfer where they stand in an expression,
calls a contract makes to itself, internal function pointers in every position, external function pointers to
the contract's own functions (selector, address, equality, call, a zero pointer), calls between two contracts with
every kind of argument, a child created with a payment and arguments of every kind, reverts in every form, and the
precompiles at constant addresses.
Expectations: solc 0.8.38 on an EVM, its optimizer on for the calls between contracts and the created
child."""
import pytest

from framework.dual import compile_app, dual_call
from framework.evm import words

REVERTS = None  # in place of results: the call reverts
ADDRESS = ("address",)
BOOL = ("bool",)
BOOL_BOOL_BOOL = ("bool", "bool", "bool")
BOOL_BYTES = ("bool", "bytes")
BOOL_UINT256 = ("bool", "uint256")
INT8_INT256 = ("int8", "int256")
NOTHING = ()
UINT256 = ("uint256",)
UINT256_UINT256 = ("uint256", "uint256")
UINT256_UINT256_BYTES32 = ("uint256", "uint256", "bytes32")

TRANSFER_EFFECT_ORDER_VIA_IR = (  # signature, arguments, result types, results, payment
    ("fund()", (), NOTHING, (), 3000000),
    ("tupleOrder(address)", ("0x1111111111111111111111111111111111111111",), UINT256, (200000,)),
    ("returnOrder(address)", ("0x1111111111111111111111111111111111111111",), BOOL_UINT256, (True, 600000)),
    ("argOrder(address)", ("0x1111111111111111111111111111111111111111",), UINT256, (200000,)),
    ("condOrder(address)", ("0x1111111111111111111111111111111111111111",), UINT256, (200000,)),
    ("andOrder(address)", ("0x1111111111111111111111111111111111111111",), BOOL, (True,)),
    ("arrOrder(address)", ("0x1111111111111111111111111111111111111111",), UINT256, (200000,)),
    ("stmtThenRead(address)", ("0x1111111111111111111111111111111111111111",), UINT256, (200000,)),
    ("declOrder(address)", ("0x1111111111111111111111111111111111111111",), UINT256, (200000,)),
    ("addOrder(address)", ("0x1111111111111111111111111111111111111111",), UINT256, (200000,)),  # legacy: 0
    ("transferThenRead(address)", ("0x1111111111111111111111111111111111111111",), UINT256, (200000,)),
)

TRANSFER_EFFECT_ORDER_LEGACY = (  # signature, arguments, result types, results, payment
    ("fund()", (), NOTHING, (), 3000000),
    ("tupleOrder(address)", ("0x1111111111111111111111111111111111111111",), UINT256, (200000,)),
    ("returnOrder(address)", ("0x1111111111111111111111111111111111111111",), BOOL_UINT256, (True, 600000)),
    ("argOrder(address)", ("0x1111111111111111111111111111111111111111",), UINT256, (200000,)),
    ("condOrder(address)", ("0x1111111111111111111111111111111111111111",), UINT256, (200000,)),
    ("andOrder(address)", ("0x1111111111111111111111111111111111111111",), BOOL, (True,)),
    ("arrOrder(address)", ("0x1111111111111111111111111111111111111111",), UINT256, (200000,)),
    ("stmtThenRead(address)", ("0x1111111111111111111111111111111111111111",), UINT256, (200000,)),
    ("declOrder(address)", ("0x1111111111111111111111111111111111111111",), UINT256, (200000,)),
    ("addOrder(address)", ("0x1111111111111111111111111111111111111111",), UINT256, (0,)),  # via-IR: 200000
    ("transferThenRead(address)", ("0x1111111111111111111111111111111111111111",), UINT256, (200000,)),
)

SELF_CALL_FORMS = (  # signature, arguments, result types, results
    ("selfSender()", (), BOOL, (True,)),
    ("selfSet(uint256)", (5,), UINT256_UINT256, (6, 5)),
    ("x()", (), UINT256, (5,)),
    ("selfYul()", (), UINT256, (43,)),
    ("selfEarly()", (), UINT256, (12,)),
    ("sameTs()", (), BOOL, (True,)),
    ("sameNum()", (), BOOL, (True,)),
    ("selfDyn()", (), ("uint256", "bytes32", "uint256"), (9,
     words(0x20c165fa4c6222c4d53ac7d264d6a44c354a815f735d9e86e216b19d04b3a5d5), 3)),
)

INTERNAL_FUNCTION_POINTER_FORMS_EVM_VIA_IR = (  # signature, arguments, result types, results
    ("local(uint256,bool)", (7, True), UINT256, (14,)),
    ("local(uint256,bool)", (7, False), UINT256, (49,)),
    ("zeroPtr(uint256)", (3,), UINT256, REVERTS),
    ("callStored(uint256)", (3,), UINT256, REVERTS),
    ("storeAndCall(uint256)", (9,), UINT256, (81,)),
    ("callStored(uint256)", (4,), UINT256, (16,)),
    ("storedZero(uint256)", (1,), UINT256, REVERTS),
    ("arr(uint256,uint256)", (5, 0), UINT256, (10,)),
    ("arr(uint256,uint256)", (5, 2), UINT256, (25,)),
    ("arr(uint256,uint256)", (5, 1), UINT256, REVERTS),
    ("mem(uint256,uint256)", (6, 0), UINT256, (12,)),
    ("mem(uint256,uint256)", (6, 1), UINT256, (36,)),
    ("memZero(uint256)", (6,), UINT256, REVERTS),
    ("structMem(uint256)", (5,), UINT256, (28,)),
    ("structSto(uint256)", (5,), UINT256, (14,)),
    ("mapPtr(uint256)", (11,), UINT256, (121,)),
    ("mapZero(uint256)", (11,), UINT256, REVERTS),
    ("eq()", (), BOOL_BOOL_BOOL, (True, False, False)),
    ("lib(uint256)", (7,), UINT256, (81414,)),
    ("virt(uint256)", (1,), UINT256, (201101,)),
    ("pubMulti(uint256)", (40,), UINT256_UINT256, (40, 41)),
    ("pubSingle(uint256)", (40,), UINT256, (120,)),
    ("pubDynPtr(uint256)", (40,), UINT256_UINT256_BYTES32, (41, 41,
     words(0xd86bf3166e74681d0086db47c0cf5657754a6ba7c8c830caef0f5e14ea8beff8))),
    ("pubSignedPtr(int8,int16)", (-5, -300), INT8_INT256, (-5, -301)),
    ("pubSignedPtr(int8,int16)", (127, 32767), INT8_INT256, (127, 32766)),
    ("passArg(uint256)", (3,), UINT256, (81,)),
    ("retCall(uint256,bool)", (3, True), UINT256, (6,)),
    ("retCall(uint256,bool)", (3, False), UINT256, (9,)),
    ("asmId()", (), UINT256_UINT256, (1, 0)),
    ("asmForge(uint256,uint256)", (0, 3), UINT256, REVERTS),
    ("asmForge(uint256,uint256)", (2**256 - 1, 3), UINT256, REVERTS),
)

INTERNAL_FUNCTION_POINTER_FORMS_EVM_LEGACY = (  # signature, arguments, result types, results
    ("local(uint256,bool)", (7, True), UINT256, (14,)),
    ("local(uint256,bool)", (7, False), UINT256, (49,)),
    ("zeroPtr(uint256)", (3,), UINT256, REVERTS),
    ("callStored(uint256)", (3,), UINT256, REVERTS),
    ("storeAndCall(uint256)", (9,), UINT256, (81,)),
    ("callStored(uint256)", (4,), UINT256, (16,)),
    ("storedZero(uint256)", (1,), UINT256, REVERTS),
    ("arr(uint256,uint256)", (5, 0), UINT256, (10,)),
    ("arr(uint256,uint256)", (5, 2), UINT256, (25,)),
    ("arr(uint256,uint256)", (5, 1), UINT256, REVERTS),
    ("mem(uint256,uint256)", (6, 0), UINT256, (12,)),
    ("mem(uint256,uint256)", (6, 1), UINT256, (36,)),
    ("memZero(uint256)", (6,), UINT256, REVERTS),
    ("structMem(uint256)", (5,), UINT256, (28,)),
    ("structSto(uint256)", (5,), UINT256, (14,)),
    ("mapPtr(uint256)", (11,), UINT256, (121,)),
    ("mapZero(uint256)", (11,), UINT256, REVERTS),
    ("eq()", (), BOOL_BOOL_BOOL, (True, False, False)),
    ("lib(uint256)", (7,), UINT256, (81414,)),
    ("virt(uint256)", (1,), UINT256, (201101,)),
    ("pubMulti(uint256)", (40,), UINT256_UINT256, (40, 41)),
    ("pubSingle(uint256)", (40,), UINT256, (120,)),
    ("pubDynPtr(uint256)", (40,), UINT256_UINT256_BYTES32, (41, 41,
     words(0xd86bf3166e74681d0086db47c0cf5657754a6ba7c8c830caef0f5e14ea8beff8))),
    ("pubSignedPtr(int8,int16)", (-5, -300), INT8_INT256, (-5, -301)),
    ("pubSignedPtr(int8,int16)", (127, 32767), INT8_INT256, (127, 32766)),
    ("passArg(uint256)", (3,), UINT256, (81,)),
    ("retCall(uint256,bool)", (3, True), UINT256, (6,)),
    ("retCall(uint256,bool)", (3, False), UINT256, (9,)),
    ("asmForge(uint256,uint256)", (0, 3), UINT256, REVERTS),
    ("asmForge(uint256,uint256)", (2**256 - 1, 3), UINT256, REVERTS),
)

INTERNAL_FUNCTION_POINTER_FORMS_ARC4_VIA_IR = (  # signature, arguments, result types, results
    ("local(uint256,bool)", (7, True), UINT256, (14,)),
    ("local(uint256,bool)", (7, False), UINT256, (49,)),
    ("zeroPtr(uint256)", (3,), UINT256, REVERTS),
    ("structSto(uint256)", (5,), UINT256, (14,)),
    ("mapPtr(uint256)", (11,), UINT256, (121,)),
    ("lib(uint256)", (7,), UINT256, (81414,)),
    ("virt(uint256)", (1,), UINT256, (201101,)),
    ("pubMulti(uint256)", (40,), UINT256_UINT256, (40, 41)),
    ("pubSingle(uint256)", (40,), UINT256, (120,)),
    ("pubDynPtr(uint256)", (40,), UINT256_UINT256_BYTES32, (41, 41,
     words(0xd86bf3166e74681d0086db47c0cf5657754a6ba7c8c830caef0f5e14ea8beff8))),
    ("pubSignedPtr(int8,int16)", (-5, -300), INT8_INT256, (-5, -301)),
    ("pubSignedPtr(int8,int16)", (127, 32767), INT8_INT256, (127, 32766)),
    ("passArg(uint256)", (3,), UINT256, (81,)),
)

EXTERNAL_FUNCTION_POINTERS_TO_SELF = (  # signature, arguments, result types, results
    ("extSel()", (), ("bytes4", "bool", "bool", "bool"), (bytes.fromhex("997ba69b"), True, True, False)),
    ("extCall(uint256)", (5,), UINT256, (12,)),
    ("extZero()", (), UINT256, REVERTS),
    ("extZeroSel()", (), ("bytes4", "address"), (bytes(4), "0x0000000000000000000000000000000000000000")),
    ("extStore(uint256)", (5,), UINT256, (13,)),
    ("extStored(uint256)", (6,), ("uint256", "bytes4"), (14, bytes.fromhex("3e2700cb"))),
)

CALLS_BETWEEN_CONTRACTS_EVM = (  # signature, arguments, result types, results, payment
    ("fund()", (), NOTHING, (), 2000000),
    ("setup()", (), NOTHING, ()),
    ("tDyn()", (), BOOL, (True,)),
    ("tDynEmpty()", (), BOOL, (True,)),
    ("tStruct()", (), BOOL, (True,)),
    ("tStructs()", (), BOOL, (True,)),
    ("tNested()", (), BOOL, (True,)),
    ("tSigned()", (), BOOL, (True,)),
    ("tFixed()", (), BOOL, (True,)),
    ("tMany()", (), BOOL, (True,)),
    ("tWho()", (), BOOL, (True,)),
    ("tValue()", (), UINT256_UINT256, (1000, 9)),
    ("tTry()", (), UINT256, (100,)),
    ("tLow()", (), BOOL_BYTES, (True, bytes(32))),
    ("tLowCall()", (), BOOL_UINT256, (True, 78)),
    ("tLowVoid()", (), BOOL_UINT256, (True, 0)),
    ("tStatic()", (), BOOL_UINT256, (True, 78)),
    ("tBadDecode()", (), UINT256, REVERTS),
    ("tBadDecode2()", (), UINT256, REVERTS),
    ("tFail()", (), NOTHING, REVERTS),
    ("tFailCustom()", (), NOTHING, REVERTS),
    ("tPay()", (), UINT256, (1,)),
)

CALLS_BETWEEN_CONTRACTS_ARC4 = (  # signature, arguments, result types, results, payment
    ("fund()", (), NOTHING, (), 2000000),
    ("setup()", (), NOTHING, ()),
    ("tDyn()", (), BOOL, (True,)),
    ("tDynEmpty()", (), BOOL, (True,)),
    ("tStruct()", (), BOOL, (True,)),
    ("tStructs()", (), BOOL, (True,)),
    ("tNested()", (), BOOL, (True,)),
    ("tSigned()", (), BOOL, (True,)),
    ("tFixed()", (), BOOL, (True,)),
    ("tMany()", (), BOOL, (True,)),
    ("tWho()", (), BOOL, (True,)),
    ("tValue()", (), UINT256_UINT256, (1000, 9)),
    ("tTry()", (), UINT256, (100,)),
    ("tLowCall()", (), BOOL_UINT256, (True, 78)),
    ("tBadDecode()", (), UINT256, REVERTS),
    ("tBadDecode2()", (), UINT256, REVERTS),
    ("tFail()", (), NOTHING, REVERTS),
    ("tFailCustom()", (), NOTHING, REVERTS),
    ("tPay()", (), UINT256, (1,)),
)

CHILD_CREATION_AND_REVERT_FORMS = (  # signature, arguments, result types, results, payment
    ("fund()", (), NOTHING, (), 3000000),
    ("create()", (), BOOL, (True,)),
    ("rLong()", (), NOTHING, REVERTS),
    ("rEmpty()", (), NOTHING, REVERTS),
    ("rBare()", (), NOTHING, REVERTS),
    ("rReq(bool)", (False,), NOTHING, REVERTS),
    ("rReqEmpty(bool)", (False,), NOTHING, REVERTS),
    ("rReq31(bool)", (False,), NOTHING, REVERTS),
    ("rReq32(bool)", (False,), NOTHING, REVERTS),
    ("rDynMsg(string)", ("",), NOTHING, REVERTS),
    ("rDynMsg(string)", (("xxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxx"
     "xxxxxxxxxxxxxxxxxxxx"),), NOTHING, REVERTS),
    ("rDyn(uint256)", (0,), NOTHING, REVERTS),
    ("rDyn(uint256)", (3,), NOTHING, REVERTS),
    ("rPlain()", (), NOTHING, REVERTS),
    ("rEmptyErr()", (), NOTHING, REVERTS),
    ("rAssert(uint256)", (1,), NOTHING, REVERTS),
)

PRECOMPILES_WITH_CONSTANT_TARGETS = (  # signature, arguments, result types, results
    ("ecr(bytes)", (words(0x7a20474958936e25d1f5f0c259a3a9305aa9394d2ddd5ba64e2b1b51aa47d99d, 27,
     0xc66462d0403094ac51d608989e1293a29f289f3c631963ce9d90135a1a788ffa,
     0x1841902e4092586bdc890fd8d0182f115cef2053084a1768ddc021ceb29f36ff),), BOOL_BYTES, (True,
     words(0x4a62316623ad457f02cdc5d997ded67a383ec569))),
    ("ecr(bytes)", (words(0x7a20474958936e25d1f5f0c259a3a9305aa9394d2ddd5ba64e2b1b51aa47d99d, 29,
     0xc66462d0403094ac51d608989e1293a29f289f3c631963ce9d90135a1a788ffa,
     0x1841902e4092586bdc890fd8d0182f115cef2053084a1768ddc021ceb29f36ff),), BOOL_BYTES, (True, b"")),
    ("ecr(bytes)", (words(0x7a20474958936e25d1f5f0c259a3a9305aa9394d2ddd5ba64e2b1b51aa47d99d, 2**200 + 27,
     0xc66462d0403094ac51d608989e1293a29f289f3c631963ce9d90135a1a788ffa,
     0x1841902e4092586bdc890fd8d0182f115cef2053084a1768ddc021ceb29f36ff),), BOOL_BYTES, (True, b"")),
    ("ecr(bytes)", (words(0x7a20474958936e25d1f5f0c259a3a9305aa9394d2ddd5ba64e2b1b51aa47d99d, 27, 0,
     0x1841902e4092586bdc890fd8d0182f115cef2053084a1768ddc021ceb29f36ff),), BOOL_BYTES, (True, b"")),
    ("ecr(bytes)", (words(0x7a20474958936e25d1f5f0c259a3a9305aa9394d2ddd5ba64e2b1b51aa47d99d, 27,
     0xc66462d0403094ac51d608989e1293a29f289f3c631963ce9d90135a1a788ffa,
     0xfffffffffffffffffffffffffffffffebaaedce6af48a03bbfd25e8cd0364141),), BOOL_BYTES, (True, b"")),
    ("ecr(bytes)", (words(0x7a20474958936e25d1f5f0c259a3a9305aa9394d2ddd5ba64e2b1b51aa47d99d, 27,
     0xc66462d0403094ac51d608989e1293a29f289f3c631963ce9d90135a1a788ffa,
     0xe7be6fd1bf6da7942376f0272fe7d0ed5dbfbc93a6fe88d2e2123cbe1d970a42),), BOOL_BYTES, (True,
     words(0x3085da01e8dd3037848e454d3ee58024abfb263b))),
    ("ecr(bytes)", (bytes.fromhex("7a20474958936e25d1f5f0c259a3a9305aa9394d2ddd5ba64e2b1b51aa47d99d"
     "000000000000000000000000000000000000000000000000000000000000001b"
     "c66462d0403094ac51d608989e1293a29f289f3c631963ce9d90135a1a788ffa" "1841902e"),), BOOL_BYTES, (True,
     words(0xc88e8333299ba27bd93c5550efc3595157a3e183))),
    ("ecr(bytes)", (bytes.fromhex("7a20474958936e25d1f5f0c259a3a9305aa9394d2ddd5ba64e2b1b51aa47d99d"
     "000000000000000000000000000000000000000000000000000000000000001b"
     "c66462d0403094ac51d608989e1293a29f289f3c631963ce9d90135a1a788ffa"
     "1841902e4092586bdc890fd8d0182f115cef2053084a1768ddc021ceb29f36ff"
     "aaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaa" "aaaaaaaaaaaaaaaa"),), BOOL_BYTES, (True,
     words(0x4a62316623ad457f02cdc5d997ded67a383ec569))),
    ("ecr(bytes)", (b"",), BOOL_BYTES, (True, b"")),
    ("ecrBuiltin(bytes32,uint8,bytes32,bytes32)",
     (words(0x7a20474958936e25d1f5f0c259a3a9305aa9394d2ddd5ba64e2b1b51aa47d99d), 27,
     words(0xc66462d0403094ac51d608989e1293a29f289f3c631963ce9d90135a1a788ffa),
     words(0x1841902e4092586bdc890fd8d0182f115cef2053084a1768ddc021ceb29f36ff)), ADDRESS,
     ("0x4a62316623ad457f02cdc5d997ded67a383ec569",)),
    ("ecrBuiltin(bytes32,uint8,bytes32,bytes32)",
     (words(0x7a20474958936e25d1f5f0c259a3a9305aa9394d2ddd5ba64e2b1b51aa47d99d), 26,
     words(0xc66462d0403094ac51d608989e1293a29f289f3c631963ce9d90135a1a788ffa),
     words(0x1841902e4092586bdc890fd8d0182f115cef2053084a1768ddc021ceb29f36ff)), ADDRESS,
     ("0x0000000000000000000000000000000000000000",)),
    ("ecrBuiltin(bytes32,uint8,bytes32,bytes32)",
     (words(0x7a20474958936e25d1f5f0c259a3a9305aa9394d2ddd5ba64e2b1b51aa47d99d), 27, bytes(32),
     words(0x1841902e4092586bdc890fd8d0182f115cef2053084a1768ddc021ceb29f36ff)), ADDRESS,
     ("0x0000000000000000000000000000000000000000",)),
    ("ecrBuiltin(bytes32,uint8,bytes32,bytes32)",
     (words(0x7a20474958936e25d1f5f0c259a3a9305aa9394d2ddd5ba64e2b1b51aa47d99d), 28,
     words(0xc66462d0403094ac51d608989e1293a29f289f3c631963ce9d90135a1a788ffa),
     words(0x1841902e4092586bdc890fd8d0182f115cef2053084a1768ddc021ceb29f36ff)), ADDRESS,
     ("0x3085da01e8dd3037848e454d3ee58024abfb263b",)),
    ("sha(bytes)", (b"",), BOOL_BYTES, (True,
     words(0xe3b0c44298fc1c149afbf4c8996fb92427ae41e4649b934ca495991b7852b855))),
    ("sha(bytes)", (b"abc",), BOOL_BYTES, (True,
     words(0xba7816bf8f01cfea414140de5dae2223b00361a396177a9cb410ff61f20015ad))),
    ("viaCall(bytes)", (b"abc",), BOOL_BYTES, (True,
     words(0xba7816bf8f01cfea414140de5dae2223b00361a396177a9cb410ff61f20015ad))),
    ("shaBuiltin(bytes)", (bytes.fromhex("6161616161616161616161616161616161616161616161616161616161616161"
     "6161616161616161616161616161616161616161616161616161616161616161"
     "6161616161616161616161616161616161616161616161616161616161616161"
     "6161616161616161616161616161616161616161616161616161616161616161"
     "6161616161616161616161616161616161616161616161616161616161616161"
     "6161616161616161616161616161616161616161616161616161616161616161" "6161616161616161"),), ("bytes32",),
     (words(0xc2a908d98f5df987ade41b5fce213067efbcc21ef2240212a41e54b5e7c28ae5),)),
    ("ident(bytes)", (b"",), BOOL_BYTES, (True, b"")),
    ("ident(bytes)", (bytes.fromhex("000102030405060708090a0b0c0d0e0f101112131415161718191a1b1c1d1e1f"
     "202122232425262728292a2b2c2d2e2f303132333435363738393a3b3c3d3e3f" "404142434445"),), BOOL_BYTES, (True,
     bytes.fromhex("000102030405060708090a0b0c0d0e0f101112131415161718191a1b1c1d1e1f"
     "202122232425262728292a2b2c2d2e2f303132333435363738393a3b3c3d3e3f" "404142434445"))),
    ("modexp(bytes)", (words(32, 32, 32, 3, 5, 7),), BOOL_BYTES, (True, words(5))),
    ("modexp(bytes)", (words(32, 32, 32, 3, 5, 0),), BOOL_BYTES, (True, bytes(32))),
    ("modexp(bytes)", (words(32, 32, 32, 3, 0, 7),), BOOL_BYTES, (True, words(1))),
    ("modexp(bytes)", (words(32, 32, 32, 3, 0, 1),), BOOL_BYTES, (True, bytes(32))),
    ("modexp(bytes)", (words(32, 32, 32, 0, 0, 7),), BOOL_BYTES, (True, words(1))),
    ("modexp(bytes)", (words(32, 32, 32, 0, 5, 7),), BOOL_BYTES, (True, bytes(32))),
    ("modexp(bytes)", (words(32, 32, 32, 2**256 - 1, 2**256 - 1, 2**256 - 1),), BOOL_BYTES, (True, bytes(32))),
    ("modexp(bytes)", (words(32, 32, 32, 5, 0x30644e72e131a029b85045b68181585d2833e84879b9709143e1f593efffffff,
     0x30644e72e131a029b85045b68181585d2833e84879b9709143e1f593f0000001),), BOOL_BYTES, (True,
     words(0x135b52945a13d9aa49b9b57c33cd568ba9ae5ce9ca4a2d06e7f3fbd4c6666667))),
    ("modexp(bytes)", (words(32, 32, 32, 0x8000000000000000000000000000000000000000000000000000000000003039, 2**64 - 1,
     0x30644e72e131a029b85045b68181585d97816a916871ca8d3c208c16d87cfd47),), BOOL_BYTES, (True,
     words(0x2f65fbbb3b5ba01ff0c3902247ff776adb95090f2e091cd62a77414389b1136))),
    ("modexp(bytes)", (words(32, 32, 32, 7, 2**64,
     0x30644e72e131a029b85045b68181585d97816a916871ca8d3c208c16d87cfd47),), BOOL_BYTES, (True,
     words(0x1d1f7a1a30e63fec4cbc26f24724943567b2f3537ebba7afe1adc15a76b68bc))),
    ("modexp(bytes)", (words(32, 32, 32, 7, 2**64 + 1,
     0x30644e72e131a029b85045b68181585d97816a916871ca8d3c208c16d87cfd47),), BOOL_BYTES, (True,
     words(0xcbdc56b7564bbf761925109ff2000d75d5e4a748772195cf2bc049793efdd24))),
    ("modexp(bytes)", (words(32, 32, 32, 7, 0xf00000000000000000000000000000000000000000000000000000000000000,
     0x30644e72e131a029b85045b68181585d97816a916871ca8d3c208c16d87cfd47),), BOOL_BYTES, (True,
     words(0x30045e06af41d40053e2aeccdaa0b26ae044ca5addf78f965fd0ac1ad74b6e50))),
    ("modexp(bytes)", (words(32, 32, 32, 7, 2**255,
     0x30644e72e131a029b85045b68181585d97816a916871ca8d3c208c16d87cfd47),), BOOL_BYTES, (True,
     words(0x163b360e2647b82c13b03c3f890bf5d83f1cd71612f9afe76a564b92345f45e1))),
    ("modexp(bytes)", (words(32, 32, 32, 123456789, 65537, 2**255 - 19),), BOOL_BYTES, (True,
     words(0x5a65130ba65b330525a6361c214a6df2fc48fa2d78dac7e46e274cab248f4a7e))),
    ("modexp(bytes)", (words(32, 32, 32, 9, 1, 5),), BOOL_BYTES, (True, words(4))),
    ("modexp(bytes)", (bytes.fromhex("0000000000000000000000000000000000000000000000000000000000000020"
     "0000000000000000000000000000000000000000000000000000000000000020"
     "0000000000000000000000000000000000000000000000000000000000000020"
     "0000000000000000000000000000000000000000000000000000000000000003"
     "00000000000000000000000000000000000000000000"),), BOOL_BYTES, (True, bytes(32))),
    ("ecadd(bytes)", (words(1, 2, 1, 2),), BOOL_BYTES, (True,
     words(0x30644e72e131a029b85045b68181585d97816a916871ca8d3c208c16d87cfd3,
     0x15ed738c0e0a7c92e7845f96b2ae9c0a68a6a449e3538fc7ff3ebf7a5a18a2c4))),
    ("ecadd(bytes)", (words(1, 2, 0, 0),), BOOL_BYTES, (True, words(1, 2))),
    ("ecadd(bytes)", (bytes(128),), BOOL_BYTES, (True, bytes(64))),
    ("ecadd(bytes)", (words(1, 2, 1, 0x30644e72e131a029b85045b68181585d97816a916871ca8d3c208c16d87cfd45),), BOOL_BYTES,
     (True, bytes(64))),
    ("ecadd(bytes)", (words(1, 2),), BOOL_BYTES, (True, words(1, 2))),
    ("ecadd(bytes)", (b"",), BOOL_BYTES, (True, bytes(64))),
    ("ecadd(bytes)", (bytes.fromhex("0000000000000000000000000000000000000000000000000000000000000001"
     "0000000000000000000000000000000000000000000000000000000000000002"
     "0000000000000000000000000000000000000000000000000000000000000001"
     "0000000000000000000000000000000000000000000000000000000000000002"
     "0101010101010101010101010101010101010101010101010101010101010101" "01"),), BOOL_BYTES, (True,
     words(0x30644e72e131a029b85045b68181585d97816a916871ca8d3c208c16d87cfd3,
     0x15ed738c0e0a7c92e7845f96b2ae9c0a68a6a449e3538fc7ff3ebf7a5a18a2c4))),
    ("ecmul(bytes)", (words(1, 2, 2),), BOOL_BYTES, (True,
     words(0x30644e72e131a029b85045b68181585d97816a916871ca8d3c208c16d87cfd3,
     0x15ed738c0e0a7c92e7845f96b2ae9c0a68a6a449e3538fc7ff3ebf7a5a18a2c4))),
    ("ecmul(bytes)", (words(1, 2, 0),), BOOL_BYTES, (True, bytes(64))),
    ("ecmul(bytes)", (words(1, 2, 0x30644e72e131a029b85045b68181585d2833e84879b9709143e1f593f0000001),), BOOL_BYTES,
     (True, bytes(64))),
    ("ecmul(bytes)", (words(1, 2, 2**256 - 1),), BOOL_BYTES, (True,
     words(0x2f588cffe99db877a4434b598ab28f81e0522910ea52b45f0adaa772b2d5d352,
     0x12f42fa8fd34fb1b33d8c6a718b6590198389b26fc9d8808d971f8b009777a97))),
    ("ecmul(bytes)", (words(1, 2),), BOOL_BYTES, (True, bytes(64))),
    ("ecmul(bytes)", (words(0, 0, 5),), BOOL_BYTES, (True, bytes(64))),
    ("pairing(bytes)", (b"",), BOOL_BYTES, (True, words(1))),
    ("pairing(bytes)", (words(1, 2, 0x198e9393920d483a7260bfb731fb5d25f1aa493335a9e71297e485b7aef312c2,
     0x1800deef121f1e76426a00665e5c4479674322d4f75edadd46debd5cd992f6ed,
     0x90689d0585ff075ec9e99ad690c3395bc4b313370b38ef355acdadcd122975b,
     0x12c85ea5db8c6deb4aab71808dcb408fe3d1e7690c43d37b4ce6cc0166fa7daa, 1,
     0x30644e72e131a029b85045b68181585d97816a916871ca8d3c208c16d87cfd45,
     0x198e9393920d483a7260bfb731fb5d25f1aa493335a9e71297e485b7aef312c2,
     0x1800deef121f1e76426a00665e5c4479674322d4f75edadd46debd5cd992f6ed,
     0x90689d0585ff075ec9e99ad690c3395bc4b313370b38ef355acdadcd122975b,
     0x12c85ea5db8c6deb4aab71808dcb408fe3d1e7690c43d37b4ce6cc0166fa7daa),), BOOL_BYTES, (True, words(1))),
    ("pairing(bytes)", (words(1, 2, 0x198e9393920d483a7260bfb731fb5d25f1aa493335a9e71297e485b7aef312c2,
     0x1800deef121f1e76426a00665e5c4479674322d4f75edadd46debd5cd992f6ed,
     0x90689d0585ff075ec9e99ad690c3395bc4b313370b38ef355acdadcd122975b,
     0x12c85ea5db8c6deb4aab71808dcb408fe3d1e7690c43d37b4ce6cc0166fa7daa),), BOOL_BYTES, (True, bytes(32))),
    ("pairing(bytes)", (words(0, 0, 0x198e9393920d483a7260bfb731fb5d25f1aa493335a9e71297e485b7aef312c2,
     0x1800deef121f1e76426a00665e5c4479674322d4f75edadd46debd5cd992f6ed,
     0x90689d0585ff075ec9e99ad690c3395bc4b313370b38ef355acdadcd122975b,
     0x12c85ea5db8c6deb4aab71808dcb408fe3d1e7690c43d37b4ce6cc0166fa7daa),), BOOL_BYTES, (True, words(1))),
    ("pairing(bytes)", (words(1, 2, 0, 0, 0, 0),), BOOL_BYTES, (True, words(1))),
    ("addmodB(uint256,uint256,uint256)", (2**256 - 1, 2**256 - 1, 2**256 - 2), UINT256, (2,)),
    ("mulmodB(uint256,uint256,uint256)", (2**256 - 1, 2**256 - 1, 2**256 - 2), UINT256, (1,)),
    ("addmodB(uint256,uint256,uint256)", (5, 6, 0), UINT256, REVERTS),
    ("mulmodB(uint256,uint256,uint256)", (5, 6, 0), UINT256, REVERTS),
    ("mulmodB(uint256,uint256,uint256)", (5, 6, 1), UINT256, (0,)),
    ("yulWin(uint256,bytes,uint256)", (2, b"abc", 32), ("uint256", "uint256", "bytes32", "bytes32", "bytes32"), (1, 32,
     words(0xba7816bf8f01cfea414140de5dae2223b00361a396177a9cb410ff61f20015ad), words(2**256 - 1), words(2**256 - 1))),
    ("yulWin(uint256,bytes,uint256)", (2, b"abc", 16), ("uint256", "uint256", "bytes32", "bytes32", "bytes32"), (1, 32,
     words(0xba7816bf8f01cfea414140de5dae2223ffffffffffffffffffffffffffffffff), words(2**256 - 1), words(2**256 - 1))),
    ("yulWin(uint256,bytes,uint256)", (2, b"abc", 0), ("uint256", "uint256", "bytes32", "bytes32", "bytes32"), (1, 32,
     words(2**256 - 1), words(2**256 - 1), words(2**256 - 1))),
    ("yulWin(uint256,bytes,uint256)", (2, b"abc", 64), ("uint256", "uint256", "bytes32", "bytes32", "bytes32"), (1, 32,
     words(0xba7816bf8f01cfea414140de5dae2223b00361a396177a9cb410ff61f20015ad), words(2**256 - 1), words(2**256 - 1))),
    ("yulWin(uint256,bytes,uint256)", (4,
     bytes.fromhex("000102030405060708090a0b0c0d0e0f101112131415161718191a1b1c1d1e1f2021222324252627"), 16),
     ("uint256", "uint256", "bytes32", "bytes32", "bytes32"), (1, 40,
     words(0x102030405060708090a0b0c0d0e0fffffffffffffffffffffffffffffffff), words(2**256 - 1), words(2**256 - 1))),
    ("yulWin(uint256,bytes,uint256)", (4,
     bytes.fromhex("000102030405060708090a0b0c0d0e0f101112131415161718191a1b1c1d1e1f2021222324252627"), 96),
     ("uint256", "uint256", "bytes32", "bytes32", "bytes32"), (1, 40,
     words(0x102030405060708090a0b0c0d0e0f101112131415161718191a1b1c1d1e1f),
     words(0x2021222324252627ffffffffffffffffffffffffffffffffffffffffffffffff), words(2**256 - 1))),
    ("yulWin(uint256,bytes,uint256)", (4, b"", 32), ("uint256", "uint256", "bytes32", "bytes32", "bytes32"), (1, 0,
     words(2**256 - 1), words(2**256 - 1), words(2**256 - 1))),
    ("yulWin(uint256,bytes,uint256)", (1, words(0x7a20474958936e25d1f5f0c259a3a9305aa9394d2ddd5ba64e2b1b51aa47d99d, 27,
     0xc66462d0403094ac51d608989e1293a29f289f3c631963ce9d90135a1a788ffa,
     0x1841902e4092586bdc890fd8d0182f115cef2053084a1768ddc021ceb29f36ff), 32),
     ("uint256", "uint256", "bytes32", "bytes32", "bytes32"), (1, 32, words(0x4a62316623ad457f02cdc5d997ded67a383ec569),
     words(2**256 - 1), words(2**256 - 1))),
    ("yulWin(uint256,bytes,uint256)", (1, words(0x7a20474958936e25d1f5f0c259a3a9305aa9394d2ddd5ba64e2b1b51aa47d99d, 30,
     0xc66462d0403094ac51d608989e1293a29f289f3c631963ce9d90135a1a788ffa,
     0x1841902e4092586bdc890fd8d0182f115cef2053084a1768ddc021ceb29f36ff), 32),
     ("uint256", "uint256", "bytes32", "bytes32", "bytes32"), (1, 0, words(2**256 - 1), words(2**256 - 1),
     words(2**256 - 1))),
    ("yulWin(uint256,bytes,uint256)", (1, words(0x7a20474958936e25d1f5f0c259a3a9305aa9394d2ddd5ba64e2b1b51aa47d99d, 27,
     0xc66462d0403094ac51d608989e1293a29f289f3c631963ce9d90135a1a788ffa,
     0x1841902e4092586bdc890fd8d0182f115cef2053084a1768ddc021ceb29f36ff), 20),
     ("uint256", "uint256", "bytes32", "bytes32", "bytes32"), (1, 32, words(0x4a62316623ad457fffffffffffffffffffffffff),
     words(2**256 - 1), words(2**256 - 1))),
    ("yulWin(uint256,bytes,uint256)", (1, words(0x7a20474958936e25d1f5f0c259a3a9305aa9394d2ddd5ba64e2b1b51aa47d99d, 27,
     0xc66462d0403094ac51d608989e1293a29f289f3c631963ce9d90135a1a788ffa,
     0x1841902e4092586bdc890fd8d0182f115cef2053084a1768ddc021ceb29f36ff), 64),
     ("uint256", "uint256", "bytes32", "bytes32", "bytes32"), (1, 32, words(0x4a62316623ad457f02cdc5d997ded67a383ec569),
     words(2**256 - 1), words(2**256 - 1))),
)


RUNS = (  # fixture, contract, ABI profile, via-IR, deploy options, fee, budget pool, calls
    pytest.param("evm/transfer_effect_order", "TransferEffectOrder", "evm", True, {}, 60_000, 8,
     TRANSFER_EFFECT_ORDER_VIA_IR, id="transfer_effect_order-evm-via-ir"),
    pytest.param("evm/transfer_effect_order", "TransferEffectOrder", "evm", False, {}, 60_000, 8,
     TRANSFER_EFFECT_ORDER_LEGACY, id="transfer_effect_order-evm-legacy"),
    pytest.param("evm/self_call_forms", "SelfCallForms", "evm", True, {}, 120_000, 8, SELF_CALL_FORMS,
     id="self_call_forms-evm-via-ir"),
    pytest.param("evm/internal_function_pointer_forms", "InternalFunctionPointerForms", "evm", True, {}, 40_000, 8,
     INTERNAL_FUNCTION_POINTER_FORMS_EVM_VIA_IR, id="internal_function_pointer_forms-evm-via-ir"),
    pytest.param("evm/internal_function_pointer_forms", "InternalFunctionPointerForms", "evm", False, {}, 40_000, 8,
     INTERNAL_FUNCTION_POINTER_FORMS_EVM_LEGACY, id="internal_function_pointer_forms-evm-legacy"),
    pytest.param("evm/internal_function_pointer_forms", "InternalFunctionPointerForms", "arc4", True, {}, 40_000, 8,
     INTERNAL_FUNCTION_POINTER_FORMS_ARC4_VIA_IR, id="internal_function_pointer_forms-arc4-via-ir"),
    pytest.param("evm/internal_function_pointer_forms", "P4b", "evm", True, {}, 120_000, 8,
     EXTERNAL_FUNCTION_POINTERS_TO_SELF, id="external_function_pointers_to_self-evm-via-ir"),
    pytest.param("evm/calls_between_contracts", "CallsBetweenContracts", "evm", True,
     {"extra_funding_microalgos": 9_000_000}, 300_000, 12, CALLS_BETWEEN_CONTRACTS_EVM,
     id="calls_between_contracts-evm-via-ir", marks=pytest.mark.needs_promotion(
         "by reference the program is 17,947 bytes (15,213 promoted): more than the 16,384 an application holds")),
    pytest.param("evm/calls_between_contracts", "CallsBetweenContracts", "arc4", True,
     {"extra_funding_microalgos": 9_000_000}, 300_000, 12, CALLS_BETWEEN_CONTRACTS_ARC4,
     id="calls_between_contracts-arc4-via-ir"),
    pytest.param("evm/child_creation_and_revert_forms", "ChildCreationAndRevertForms", "evm", True,
     {"extra_funding_microalgos": 9_000_000}, 300_000, 12, CHILD_CREATION_AND_REVERT_FORMS,
     id="child_creation_and_revert_forms-evm-via-ir"),
    pytest.param("evm/precompiles_with_constant_targets", "PrecompilesWithConstantTargets", "evm", True, {}, 80_000, 16,
     PRECOMPILES_WITH_CONSTANT_TARGETS, id="precompiles_with_constant_targets-evm-via-ir"),
)


@pytest.mark.parametrize("fixture, contract, profile, via_ir, deploy, extra_fee, budget_pool, cases", RUNS)
def test_external_call_forms(harness, fixture, contract, profile, via_ir, deploy, extra_fee, budget_pool, cases):
    app = harness.deploy(compile_app(harness, fixture, via_ir, profile), contract, **deploy)
    wrong = []
    for sig, args, kinds, values, *payment in cases:
        try:
            got = dual_call(harness, app, profile, sig, args, kinds, reverts=values is REVERTS, signed=True,
                            extra_fee=extra_fee, budget_pool=budget_pool, payment_wei=payment[0] if payment else 0)
        except Exception as error:  # the harness raises on another outcome than the row's
            got = f"{type(error).__name__}: {error}"[:300]
        if got != values:
            wrong.append((sig, args, got, values))
    assert not wrong, (len(wrong), wrong[:20])
