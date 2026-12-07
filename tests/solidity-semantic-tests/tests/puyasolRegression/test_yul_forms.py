"""Inline assembly beyond single builtins: control flow and Yul functions, access to Solidity variables of every
type, and calls to the precompiles.
Expectations: solc 0.8.38 on an EVM."""
import pytest

from framework.dual import compile_app
from framework.evm import evm_call, replay_expectation_lines, words

REVERTS = None  # in place of results: the call reverts
ADDRESS_UINT256 = ("address", "uint256")
BOOL_UINT256 = ("bool", "uint256")
BYTES4_UINT256 = ("bytes4", "uint256")
INT16_UINT256_INT256 = ("int16", "uint256", "int256")
UINT256 = ("uint256",)
UINT256_BYTES32 = ("uint256", "bytes32")
UINT256_INT256 = ("uint256", "int256")
UINT256_UINT256 = ("uint256", "uint256")
UINT256_UINT256_UINT256 = ("uint256", "uint256", "uint256")
UINT8 = ("uint8",)
UINT8_UINT256 = ("uint8", "uint256")

YUL_CONTROL_FLOW_AND_FUNCTIONS_CALLS = (  # signature, arguments, result types, results
    ("loop1(uint256)", (0,), UINT256, (0,)),
    ("loop1(uint256)", (1,), UINT256, (0,)),
    ("loop1(uint256)", (5,), UINT256, (7,)),
    ("loop1(uint256)", (8,), UINT256, (12,)),
    ("loop1(uint256)", (12,), UINT256, (12,)),
    ("loop2(uint256)", (0,), UINT256, (0,)),
    ("loop2(uint256)", (1,), UINT256, (100,)),
    ("loop2(uint256)", (3,), UINT256, (319,)),
    ("loop2(uint256)", (6,), UINT256, (347,)),
    ("sw(uint256)", (0,), UINT256, (10,)),
    ("sw(uint256)", (1,), UINT256, (11,)),
    ("sw(uint256)", (2,), UINT256, (12,)),
    ("sw(uint256)", (3,), UINT256, (99,)),
    ("sw(uint256)", (0x6100000000000000000000000000000000000000000000000000000000000000,), UINT256, (13,)),
    ("sw(uint256)", (2**256 - 1,), UINT256, (14,)),
    ("sw(uint256)", (2**64,), UINT256, (15,)),
    ("sw(uint256)", (97,), UINT256, (99,)),
    ("sw2(uint256,uint256)", (0, 0), UINT256, (110111,)),
    ("sw2(uint256,uint256)", (1, 65), UINT256, (111122,)),
    ("sw2(uint256,uint256)", (5, 321), UINT256, (111122,)),
    ("sw2(uint256,uint256)", (2**256 - 1, 1), UINT256, (110121,)),
    ("rec(uint256)", (0,), UINT256_UINT256, (8005000000, 2)),
    ("rec(uint256)", (1,), UINT256_UINT256, (8005000001, 2)),
    ("rec(uint256)", (2,), UINT256_UINT256, (8005000001, 4)),
    ("rec(uint256)", (7,), UINT256_UINT256, (8005000013, 5061)),
    ("order()", (), UINT256, (21012003,)),
    ("order2(uint256)", (0,), UINT256, (70012,)),
    ("order2(uint256)", (9,), UINT256, (909079012,)),
    ("loop3(uint256)", (0,), UINT256, (1,)),
    ("loop3(uint256)", (1,), UINT256, (101002,)),
    ("loop3(uint256)", (4,), UINT256, (204005,)),
    ("loop3(uint256)", (7,), UINT256, (407008,)),
    ("halt(uint256)", (0,), UINT256, (1006,)),
    ("slot1()", (), UINT256, (1,)),
    ("halt(uint256)", (1,), UINT256, (4660,)),
    ("slot1()", (), UINT256, (2,)),
)

# The calls from the first one that returns no data, as calldata lines: those compare the returned bytes.
YUL_CONTROL_FLOW_AND_FUNCTIONS_LINES = (  # signature, calldata, returned (None: reverts)
    ("halt(uint256)", (2,), ()),  # the assembly stops: no return data
    ("slot1()", (), (3,)),
    ("halt(uint256)", (3,), None),
    ("slot1()", (), (3,)),
    ("halt(uint256)", (4,), None),
    ("slot1()", (), (3,)),
    ("scopes(uint256)", (0,), (1770615,)),
    ("scopes(uint256)", (1,), (4010615,)),
    ("scopes(uint256)", (5,), (16010615,)),
    ("conds(uint256,bytes32,address,bool,uint8)", (0, 0, 0, 0, 0), (1100000,)),
    ("conds(uint256,bytes32,address,bool,uint8)", (1, 1, 1, 1, 1), (1111111,)),
    ("conds(uint256,bytes32,address,bool,uint8)", (9, 2**248, 2**159, 0, 255), (1010111,)),
    ("conds(uint256,bytes32,address,bool,uint8)", (0, 1, 0, 1, 0), (1101010,)),
    ("typed(uint256,uint256)", (0, 0), (0xf1223fb95866d0e5037a04274635c66d5b7f91cd9f7cebe4fde878af347ab3a7,)),
    ("typed(uint256,uint256)", (1, 2), (0xc0cf55873f4de49584ed9b39ca3d8a53cc10e49c033c5349244d3129cc2eed2a,)),
    ("typed(uint256,uint256)", (2, 1), (0xf2223fb95866d0e5037a04274635c66d5b7f91cd9f7cebe4fde878af347ab3bc,)),
    ("typed(uint256,uint256)", (2**256 - 1, 2**256 - 2),
     (0xf3c65f18a7992f1afc85fbd8b9ca3992a4806e3260831404fde878af347ab3d8,)),
    ("typed(uint256,uint256)", (2**255, 2**255 - 1),
     (0x72223fba5866d0e5037a04274635c66d5b7f91cd9f7cebe4fde878af347ab066,)),
    ("typed(uint256,uint256)", (68, 69), (0xc0cf55873f4de49584ed9b39ca3d8a53cc10e49c033c5349244d3129cc2eef62,)),
    ("typed(uint256,uint256)", (7, 0), (0xf2223fb95866d0e5037a04274635c66d5b7f91cd9f7cebe4fde878af347ab3b4,)),
)

YUL_ACCESS_TO_SOLIDITY_VARIABLES = (  # signature, arguments, result types, results
    ("narrow(uint256)", (0,), UINT8_UINT256, (0, 0)),
    ("narrow(uint256)", (255,), UINT8_UINT256, (255, 255)),
    ("narrow(uint256)", (511,), UINT8_UINT256, (255, 511)),
    ("narrow(uint256)", (2**256 - 1,), UINT8_UINT256, (255, 2**256 - 1)),
    ("signedLocal(int8)", (-1,), UINT256_INT256, (2**256 - 1, -1)),
    ("signedLocal(int8)", (-128,), UINT256_INT256, (2**256 - 128, -128)),
    ("signedLocal(int8)", (127,), UINT256_INT256, (127, 127)),
    ("signedLocal(int8)", (0,), UINT256_INT256, (0, 0)),
    ("boolLocal(uint256)", (0,), BOOL_UINT256, (False, 0)),
    ("boolLocal(uint256)", (1,), BOOL_UINT256, (True, 1)),
    ("boolLocal(uint256)", (2,), BOOL_UINT256, (True, 2)),
    ("boolLocal(uint256)", (2**256 - 1,), BOOL_UINT256, (True, 2**256 - 1)),
    ("bytes4Local(bytes4)", (bytes.fromhex("12345678"),), ("uint256", "bytes4"),
     (0x1234567800000000000000000000000000000000000000000000000000000000, bytes.fromhex("12345678"))),
    ("setBytes4(uint256)", (0x1234567800000000000000000000000000000000000000000000000000000000,), BYTES4_UINT256,
     (bytes.fromhex("12345678"), 0x1234567800000000000000000000000000000000000000000000000000000000)),
    ("setBytes4(uint256)", (2**256 - 1,), BYTES4_UINT256, (bytes.fromhex("ffffffff"), 2**256 - 1)),
    ("setBytes4(uint256)", (305419896,), BYTES4_UINT256, (bytes(4), 305419896)),
    ("addrLocal(address)", ("0x00112233445566778899AABbCCdDeeFf00112233",), UINT256,
     (0x112233445566778899aabbccddeeff00112233,)),
    ("setAddr(uint256)", (2**256 - 1,), ADDRESS_UINT256, ("0xffffffffffffffffffffffffffffffffffffffff", 2**256 - 1)),
    ("setAddr(uint256)", (2**160,), ADDRESS_UINT256, ("0x0000000000000000000000000000000000000000", 2**160)),
    ("setAddr(uint256)", (4660,), ADDRESS_UINT256, ("0x0000000000000000000000000000000000001234", 4660)),
    ("setEnum(uint256)", (0,), UINT256, (0,)),
    ("enumRead(uint256)", (0,), UINT8, (0,)),
    ("setEnum(uint256)", (2,), UINT256, (2,)),
    ("enumRead(uint256)", (2,), UINT8, (2,)),
    ("setEnum(uint256)", (3,), UINT256, (3,)),
    ("enumRead(uint256)", (3,), UINT8, REVERTS),
    ("setEnum(uint256)", (2**256 - 1,), UINT256, (2**256 - 1,)),
    ("enumRead(uint256)", (2**256 - 1,), UINT8, REVERTS),
    ("int256Local(int256)", (-1,), UINT256_INT256, (2**256 - 1, 1)),
    ("int256Local(int256)", (5,), UINT256_INT256, (5, -5)),
    ("int256Local(int256)", (-2**255,), UINT256_INT256, (2**255, -2**255)),
    ("int16Set(uint256)", (32767,), INT16_UINT256_INT256, (32767, 32767, 32767)),
    ("int16Set(uint256)", (32768,), INT16_UINT256_INT256, (-32768, 32768, -32768)),
    ("int16Set(uint256)", (65535,), INT16_UINT256_INT256, (-1, 65535, -1)),
    ("int16Set(uint256)", (98304,), INT16_UINT256_INT256, (-32768, 98304, -32768)),
    ("int16Set(uint256)", (2**256 - 1,), INT16_UINT256_INT256, (-1, 2**256 - 1, -1)),
    ("multiBlock(uint256)", (20,), UINT256, (43,)),
    ("copyKeep()", (), ("uint256", "uint8"), (511, 255)),
    ("arrPtr()", (), UINT256_UINT256_UINT256, (5, 2, 421)),
    ("bytesPtr()", (), ("uint256", "uint256", "uint256", "bytes32"),
     (0x102030000000000000000000000000000000000000000000000000000000000, 3, 2,
     words(0x22ae6da6b482f9b1b19b0b897c3fd43884180a1c5ee361e1107a1bc635649dda))),
    ("cdb(bytes,uint256)",
     (bytes.fromhex("0102030405060708090a0b0c0d0e0f101112131415161718191a1b1c1d1e1f202122232425262728"), 0),
     ("uint256", "uint256", "uint256", "bytes32"), (100, 40,
     0x102030405060708090a0b0c0d0e0f101112131415161718191a1b1c1d1e1f20,
     words(0x254f7053ca44dff7a0dd909507138035852be93f533e5c737463ccd67e6fe67e))),
    ("cdb(bytes,uint256)",
     (bytes.fromhex("0102030405060708090a0b0c0d0e0f101112131415161718191a1b1c1d1e1f202122232425262728"), 1),
     ("uint256", "uint256", "uint256", "bytes32"), (100, 40,
     0x102030405060708090a0b0c0d0e0f101112131415161718191a1b1c1d1e1f20,
     words(0x25072aa6bcf821882ba20d8214bf30d0f2b32273317972ee7794111fa6ac9ed2))),
    ("cdb(bytes,uint256)",
     (bytes.fromhex("0102030405060708090a0b0c0d0e0f101112131415161718191a1b1c1d1e1f202122232425262728"), 3),
     ("uint256", "uint256", "uint256", "bytes32"), (100, 40,
     0x102030405060708090a0b0c0d0e0f101112131415161718191a1b1c1d1e1f20,
     words(0x87fb98e545bd772c01ffe0321104be283419f2925932a082b59b9ee7575c89d5))),
    ("sc((uint256,uint256),uint256[2])", ((11, 22), [33, 44]), ("uint256", "uint256", "uint256", "uint256"), (4, 22, 68,
     44)),
    ("cda(uint256[])", ([1, 2, 3, 2**256 - 1],), UINT256_UINT256_UINT256, (68, 4, 5)),
    ("typedA(uint256,uint256)", (0, 0), UINT256, (0xb0000125d284f8f939c04650c8c547eac192898217535176fd7f228f99377d31,)),
    ("typedA(uint256,uint256)", (1, 2), UINT256, (0x7e7f8aa7b96c0ca9bb33dd634ccd0bd13223dc507b12b8db23e3db0a30ebb7b1,)),
    ("typedA(uint256,uint256)", (2, 1), UINT256, (0x55b181ff3f848b13a52092484bb1b528f7623dfe65bdf6888b37b86d7657b38e,)),
    ("typedA(uint256,uint256)", (2**256 - 1, 2**256 - 2), UINT256,
     (0x5755a15d8eb6e9499e2c89f9bf46284e40631a6326c41ea88b37b86d7657b3ab,)),
    ("typedA(uint256,uint256)", (68, 69), UINT256,
     (0x7e7f8aa7b96c0ca9bb33dd634ccd0bd13223dc507b12b8db23e3db0a30ebb9e9,)),
    ("typedA(uint256,uint256)", (7, 0), UINT256, (0x55b181ff3f848b13a52092484bb1b528f7623dfe65bdf6888b37b86d7657b386,)),
    ("typedB(uint256,uint256)", (1, 2), UINT256, (0xd283f80000000000000000000000000000000000000000000000000000000000,)),
    ("typedC(uint256,uint256)", (1, 2), UINT256, (0x16e8e50000000000000000000000000000000000000000000000000000000000,)),
    ("typedD(uint256,uint256)", (1, 2), UINT256, (0xc5258d3400000000000000000000000000000000000000000000000000000000,)),
    ("typedB(uint256,uint256)", (2, 1), UINT256, (0x9fd283f800000000000000000000000000000000000000000000000000000000,)),
    ("typedC(uint256,uint256)", (2, 1), UINT256, (0x7616e8e500000000000000000000000000000000000000000000000000000000,)),
    ("typedD(uint256,uint256)", (2, 1), UINT256, (0xc5258d3400000000000000000000000000000000000000000000000000000000,)),
)

YUL_CALLS_TO_PRECOMPILES = (  # signature, arguments, result types, results
    ("idc(uint256)", (4660,), UINT256_UINT256_UINT256, (1, 32, 4660)),
    ("idr(uint256,uint256)", (1193046, 4660), UINT256_UINT256_UINT256, (1, 0, 21845)),
    ("idf(uint256)", (17185,), UINT256_UINT256, (1, 17185)),
    ("sha(uint256)", (7,), UINT256_BYTES32, (1,
     words(0x48428bdb7ddd829410d6bbb924fdeb3a3d7e88c2577bffae073b990c6f061d08))),
    ("ecr(bytes32,uint256,bytes32,bytes32)", (words(0x456e9aea5e197a1f1af7a3e85a3212fa4049a3ba34c2289b4c860fc0b0c64ef3),
     28, words(0x9242685bf161793cc25603c231bc2f568eb630ea16aa137d2664ac8038825608),
     words(0x4f8ae3bd7535248d0bd448298cc2e2071e56992d0774dc340c368ae950852ada)), UINT256_UINT256_UINT256, (1, 32,
     0x7156526fbd7a3c72969b54f64e42c10fbb768c8a)),
    ("ecr(bytes32,uint256,bytes32,bytes32)", (words(0x456e9aea5e197a1f1af7a3e85a3212fa4049a3ba34c2289b4c860fc0b0c64ef3),
     27, words(0x9242685bf161793cc25603c231bc2f568eb630ea16aa137d2664ac8038825608),
     words(0x4f8ae3bd7535248d0bd448298cc2e2071e56992d0774dc340c368ae950852ada)), UINT256_UINT256_UINT256, (1, 32,
     0xe077fd3c958303e36309b9ee20ae9d3d59817232)),
    ("ecr(bytes32,uint256,bytes32,bytes32)", (words(0x456e9aea5e197a1f1af7a3e85a3212fa4049a3ba34c2289b4c860fc0b0c64ef3),
     29, words(0x9242685bf161793cc25603c231bc2f568eb630ea16aa137d2664ac8038825608),
     words(0x4f8ae3bd7535248d0bd448298cc2e2071e56992d0774dc340c368ae950852ada)), UINT256_UINT256_UINT256, (1, 0,
     39321)),
    ("ecr(bytes32,uint256,bytes32,bytes32)", (words(0x456e9aea5e197a1f1af7a3e85a3212fa4049a3ba34c2289b4c860fc0b0c64ef3),
     2**200 + 28, words(0x9242685bf161793cc25603c231bc2f568eb630ea16aa137d2664ac8038825608),
     words(0x4f8ae3bd7535248d0bd448298cc2e2071e56992d0774dc340c368ae950852ada)), UINT256_UINT256_UINT256, (1, 0,
     39321)),
    ("ecr(bytes32,uint256,bytes32,bytes32)", (words(0x456e9aea5e197a1f1af7a3e85a3212fa4049a3ba34c2289b4c860fc0b0c64ef3),
     28, bytes(32), words(0x4f8ae3bd7535248d0bd448298cc2e2071e56992d0774dc340c368ae950852ada)), UINT256_UINT256_UINT256,
     (1, 0, 39321)),
    ("ecr(bytes32,uint256,bytes32,bytes32)", (words(0x456e9aea5e197a1f1af7a3e85a3212fa4049a3ba34c2289b4c860fc0b0c64ef3),
     28, words(0x9242685bf161793cc25603c231bc2f568eb630ea16aa137d2664ac8038825608), words(2**256 - 1)),
     UINT256_UINT256_UINT256, (1, 0, 39321)),
    ("modexp(uint256,uint256,uint256)", (3, 5, 7), UINT256_UINT256, (1, 5)),
    ("modexp(uint256,uint256,uint256)", (2**256 - 1, 2**256 - 1, 2**256 - 3), UINT256_UINT256, (1,
     0xa4af1c13278ab24e0a9032b050931d2b08d3d4ff48cfc737451f6f9b33bf4720)),
    ("modexp(uint256,uint256,uint256)", (2, 0, 1), UINT256_UINT256, (1, 0)),
    ("modexp(uint256,uint256,uint256)", (0, 0, 5), UINT256_UINT256, (1, 1)),
    ("modexp(uint256,uint256,uint256)", (9, 9, 0), UINT256_UINT256, (1, 0)),
    ("modexp(uint256,uint256,uint256)", (5, 2**70 + 3, 2**255 - 19), UINT256_UINT256, (1,
     0x488985a4e09c1ea8d2ba3ae54b39d186c88ac8e708bc7c73d02cd9aab979f7e8)),
    ("part(uint256,uint256,uint256)", (4369, 33, 96), ("uint256", "uint256", "uint256", "uint256"), (4369, 2**256 - 1,
     2**256 - 1, 33)),
    ("part(uint256,uint256,uint256)", (4369, 64, 16), ("uint256", "uint256", "uint256", "uint256"), (2**128 - 1,
     2**256 - 1, 2**256 - 1, 64)),
    ("part(uint256,uint256,uint256)", (4369, 0, 64), ("uint256", "uint256", "uint256", "uint256"), (2**256 - 1,
     2**256 - 1, 2**256 - 1, 0)),
    ("part(uint256,uint256,uint256)", (4369, 64, 0), ("uint256", "uint256", "uint256", "uint256"), (2**256 - 1,
     2**256 - 1, 2**256 - 1, 64)),
    ("callv(uint256)", (77,), UINT256_UINT256, (1, 77)),
    ("nested(uint256)", (5,), UINT256, (0x96de8fc8c256fa1e1556d41af431cace7dca68707c78dd88c3acab8b17164c41,)),
    ("memfold(uint256)", (11259375,), UINT256_BYTES32, (11259375,
     words(0x538d0220478d294d5978dc9631f908ab0449df44cc0d048559e7b34efdb0005f))),
)


RUNS = (  # fixture, contract, calls, calldata lines
    pytest.param("evm/yul_control_flow_and_functions", "YulControlFlowAndFunctions",
     YUL_CONTROL_FLOW_AND_FUNCTIONS_CALLS, YUL_CONTROL_FLOW_AND_FUNCTIONS_LINES,
     id="yul_control_flow_and_functions-evm-via-ir"),
    pytest.param("evm/yul_access_to_solidity_variables", "YulAccessToSolidityVariables",
     YUL_ACCESS_TO_SOLIDITY_VARIABLES, (), id="yul_access_to_solidity_variables-evm-via-ir"),
    pytest.param("evm/yul_calls_to_precompiles", "YulCallsToPrecompiles", YUL_CALLS_TO_PRECOMPILES, (),
     id="yul_calls_to_precompiles-evm-via-ir"),
)


@pytest.mark.parametrize("fixture, contract, cases, lines", RUNS)
def test_yul_forms(harness, fixture, contract, cases, lines):
    app = harness.deploy(compile_app(harness, fixture, True, "evm"), contract)
    wrong = []
    for sig, args, kinds, values in cases:
        try:
            got = evm_call(harness, app, sig, args, kinds, reverts=values is REVERTS, extra_fee=100_000)
        except Exception as error:  # the harness raises on another outcome than the row's
            got = f"{type(error).__name__}: {error}"[:300]
        if got != values:
            wrong.append((sig, args, got, values))
    assert not wrong, (len(wrong), wrong[:20])
    replay_expectation_lines(harness, app, lines, extra_fee=100_000)
