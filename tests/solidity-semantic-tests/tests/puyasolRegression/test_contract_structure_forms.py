"""What a contract is assembled from: modifier chains, the order of initializers and constructors in a diamond,
generated getters, super and overloads, modifiers over functions that return references, functions reached only
through initializers, immutables set where they are declared, enum results written in assembly, narrow results left
dirty, a payable entry calling a non-payable function, and the entry a call reaches by its calldata.
Expectations: solc 0.8.38 on an EVM."""
import pytest

from framework.dual import compile_app, dual_call
from framework.evm import replay_expectation_lines, words

REVERTS = None  # in place of results: the call reverts
ADDRESS = ("address",)
BOOL = ("bool",)
BYTES = ("bytes",)
INT256 = ("int256",)
INT8 = ("int8",)
NOTHING = ()
STRING = ("string",)
UINT256 = ("uint256",)
UINT256_ARRAY = ("uint256[]",)
UINT256_BYTES = ("uint256", "bytes")
UINT256_UINT256 = ("uint256", "uint256")
UINT64 = ("uint64",)
UINT8 = ("uint8",)
UINT8_UINT256 = ("uint8", "uint256")

MODIFIER_CHAIN_FORMS_VIA_IR = (  # signature, arguments, result types, results
    ("reset()", (), NOTHING, ()),
    ("stA()", (), UINT256, (11002,)),
    ("stCall()", (), UINT256, (13004,)),
    ("stCond(bool)", (True,), UINT256, (21013,)),
    ("stCond(bool)", (False,), UINT256, (21023,)),
    ("stMap(uint256)", (7,), UINT256, (15006,)),
    ("readAll()", (), ("uint256", "uint256", "uint256", "uint256", "uint256", "uint256"), (21, 202, 23, 204, 15, 106)),
    ("memShared(uint256[])", ([1, 2, 3],), UINT256_UINT256, (99, 2)),
    ("memFresh()", (), UINT256, (5,)),
    ("accum()", (), UINT256, (3,)),  # legacy: 6
    ("accum2()", (), UINT256, (3,)),  # legacy: REVERTS
    ("reset()", (), NOTHING, ()),
    ("argsEachEntry()", (), UINT256, (77877,)),
    ("trace()", (), UINT256, (778778,)),
    ("reset()", (), NOTHING, ()),
    ("sameTwice()", (), UINT256, (135,)),
    ("trace()", (), UINT256, (13542,)),
    ("reset()", (), NOTHING, ()),
    ("looped(uint256)", (5,), UINT256, (44,)),
    ("trace()", (), UINT256, (449,)),
    ("reset()", (), NOTHING, ()),
    ("loopRet(uint256)", (5,), UINT256, (42,)),
    ("trace()", (), UINT256, (12129,)),
    ("reset()", (), NOTHING, ()),
    ("earlyNamed(bool)", (True,), UINT256_UINT256, (0, 0)),
    ("earlyNamed(bool)", (False,), UINT256_UINT256, (11, 12)),
    ("earlyUnnamed(bool)", (True,), UINT256_BYTES, (0, b"")),
    ("earlyUnnamed(bool)", (False,), UINT256_BYTES, (13, bytes.fromhex("aabb"))),
    ("trace()", (), UINT256, (8686,)),
)

MODIFIER_CHAIN_FORMS_LEGACY = (  # signature, arguments, result types, results
    ("reset()", (), NOTHING, ()),
    ("stA()", (), UINT256, (11002,)),
    ("stCall()", (), UINT256, (13004,)),
    ("stCond(bool)", (True,), UINT256, (21013,)),
    ("stCond(bool)", (False,), UINT256, (21023,)),
    ("stMap(uint256)", (7,), UINT256, (15006,)),
    ("readAll()", (), ("uint256", "uint256", "uint256", "uint256", "uint256", "uint256"), (21, 202, 23, 204, 15, 106)),
    ("memShared(uint256[])", ([1, 2, 3],), UINT256_UINT256, (99, 2)),
    ("memFresh()", (), UINT256, (5,)),
    ("accum()", (), UINT256, (6,)),  # via-IR: 3
    ("accum2()", (), UINT256, REVERTS),  # via-IR: 3
    ("reset()", (), NOTHING, ()),
    ("argsEachEntry()", (), UINT256, (77877,)),
    ("trace()", (), UINT256, (778778,)),
    ("reset()", (), NOTHING, ()),
    ("sameTwice()", (), UINT256, (135,)),
    ("trace()", (), UINT256, (13542,)),
    ("reset()", (), NOTHING, ()),
    ("looped(uint256)", (5,), UINT256, (44,)),
    ("trace()", (), UINT256, (449,)),
    ("reset()", (), NOTHING, ()),
    ("loopRet(uint256)", (5,), UINT256, (42,)),
    ("trace()", (), UINT256, (12129,)),
    ("reset()", (), NOTHING, ()),
    ("earlyNamed(bool)", (True,), UINT256_UINT256, (0, 0)),
    ("earlyNamed(bool)", (False,), UINT256_UINT256, (11, 12)),
    ("earlyUnnamed(bool)", (True,), UINT256_BYTES, (0, b"")),
    ("earlyUnnamed(bool)", (False,), UINT256_BYTES, (13, bytes.fromhex("aabb"))),
    ("trace()", (), UINT256, (8686,)),
)

CONSTRUCTOR_SCHEDULE_DIAMOND_VIA_IR = (  # signature, arguments, result types, results
    # another result under legacy
    ("all()", (), UINT256_ARRAY, ((30, 20, 30, 1, 51, 130, 52, 2, 220, 3, 330, 4, 400),)),
    ("vals()", (), ("uint256", "uint256", "uint256", "uint256", "uint256", "uint256", "uint256", "uint256"), (1, 2, 3,
     4, 10, 30, 5, 31)),
    ("ia()", (), UINT256, (30,)),
    ("ib()", (), UINT256, (5,)),
    ("log(uint256)", (0,), UINT256, (30,)),  # legacy: 1
    ("log(uint256)", (99,), UINT256, REVERTS),
)

CONSTRUCTOR_SCHEDULE_DIAMOND_LEGACY = (  # signature, arguments, result types, results
    # another result under via-IR
    ("all()", (), UINT256_ARRAY, ((1, 2, 3, 4, 30, 20, 30, 51, 130, 52, 220, 330, 400),)),
    ("vals()", (), ("uint256", "uint256", "uint256", "uint256", "uint256", "uint256", "uint256", "uint256"), (1, 2, 3,
     4, 10, 30, 5, 31)),
    ("ia()", (), UINT256, (30,)),
    ("ib()", (), UINT256, (5,)),
    ("log(uint256)", (0,), UINT256, (1,)),  # via-IR: 30
    ("log(uint256)", (99,), UINT256, REVERTS),
)

PUBLIC_GETTER_FORMS = (  # signature, arguments, result types, results
    ("init()", (), NOTHING, ()),
    ("C8()", (), UINT8, (5,)),
    ("CNEG()", (), INT8, (-3,)),
    ("CS()", (), STRING, ("abc",)),
    ("CB()", (), BYTES, (bytes.fromhex("0102ff"),)),
    ("CSEL()", (), ("bytes4",), (bytes.fromhex("12345678"),)),
    ("CHASH()", (), ("bytes32",), (words(0x7521d1cadbcfa91eec65aa16715b94ffc1c9654ba57ea2ef1a2127bca1127a83),)),
    ("CEXPR()", (), UINT256, (2**200 + 1,)),
    ("CT()", (), BOOL, (True,)),
    ("CE()", (), UINT8, (2,)),
    ("CADDR()", (), ADDRESS, ("0x0000000000000000000000000000000000001234",)),
    ("CU()", (), UINT64, (9,)),
    ("CMIN()", (), INT256, (-2**255,)),
    ("IM()", (), UINT256, (42,)),
    ("IMNEG()", (), ("int16",), (-7,)),
    ("IME()", (), UINT8, (1,)),
    ("IMB()", (), ("bytes3",), (bytes.fromhex("aabbcc"),)),
    ("o()", (), ("uint256", "(uint128,int64)", "bytes", "string", "bool", "uint8", "address"), (7, (8, -9),
     bytes.fromhex("dead"), "nm", True, 1, "0x000000000000000000000000000000000000beef")),
    ("one()", (), UINT8, (200,)),
    ("blob()", (), BYTES, (bytes.fromhex("0102030405060708090a0b0c0d0e0f101112131415161718191a1b1c1d1e1f2021"),)),
    ("str()", (), STRING, ("hello",)),
    ("narrow()", (), ("int24",), (-8388608,)),
    ("en()", (), UINT8, (2,)),
    ("udvt()", (), UINT64, (2**64 - 1,)),
    ("self()", (), ADDRESS, ("0x0000000000000000000000000000000000000000",)),
    ("os(uint256)", (0,), ("uint256", "(uint128,int64)", "bytes", "string", "bool", "uint8", "address"), (70, (80, -90),
     bytes.fromhex("01"), "zero", False, 2, "0x0000000000000000000000000000000000000000")),
    ("os(uint256)", (1,), ("uint256", "(uint128,int64)", "bytes", "string", "bool", "uint8", "address"), REVERTS),
    ("mo(uint256)", (5,), ("uint256", "(uint128,int64)", "bytes", "string", "bool", "uint8", "address"), (500, (0, -1),
     b"", "five", False, 0, "0x0000000000000000000000000000000000000000")),
    ("mo(uint256)", (6,), ("uint256", "(uint128,int64)", "bytes", "string", "bool", "uint8", "address"), (0, (0, 0),
     b"", "", False, 0, "0x0000000000000000000000000000000000000000")),
    ("nested(address,bytes32)", ("0x0000000000000000000000000000000000000011", words(2)), ("uint128", "int64"), (3,
     -4)),
    ("byName(string)", ("k",), UINT256, (9,)),
    ("byName(string)", ("zz",), UINT256, (0,)),
    ("byBytes(bytes)", (bytes.fromhex("00ff"),), INT8, (-5,)),
    ("byEnum(uint8)", (2,), BOOL, (True,)),
    ("byEnum(uint8)", (3,), BOOL, REVERTS),
    ("byU(uint64)", (3,), ("uint16",), (65535,)),
    ("matrix(uint256,uint256)", (1, 2), UINT256, (6,)),
    ("matrix(uint256,uint256)", (1, 3), UINT256, REVERTS),
    ("matrix(uint256,uint256)", (2, 0), UINT256, REVERTS),
    ("bytesArr(uint256)", (0,), UINT8, (250,)),
    ("bytesArr(uint256)", (2,), UINT8, REVERTS),
)

INHERITANCE_SUPER_AND_OVERLOADS_VIA_IR = (  # signature, arguments, result types, results
    ("f()", (), UINT256, (4321,)),
    ("t()", (), UINT256, (4321,)),
    ("reset()", (), NOTHING, ()),
    ("direct()", (), UINT256, (2100001,)),
    ("t()", (), UINT256, (211,)),  # legacy: 121
    ("reset()", (), NOTHING, ()),
    ("viaZ()", (), UINT256, (321,)),
    ("t()", (), UINT256, (321,)),
    ("reset()", (), NOTHING, ()),
    ("g()", (), UINT256, (77,)),
    ("setH(uint256,uint256)", (3, 9), NOTHING, ()),
    ("h(uint256)", (3,), UINT256, (9,)),
    ("over(uint256)", (5,), UINT256, (21005,)),
    ("over(uint256,uint256)", (5, 6), UINT256, (21022,)),
    ("over(bytes32)", (words(7),), UINT256, (7,)),
    ("t()", (), UINT256, (295629577,)),  # legacy: 295729567
    ("reset()", (), NOTHING, ()),
    ("tagged()", (), UINT256, (6,)),
    ("t()", (), UINT256, (67,)),
    ("callPrivX()", (), UINT256, (100,)),
    ("callPrivY()", (), UINT256, (101,)),
    ("internalCalls()", (), UINT256, (4398,)),
)

INHERITANCE_SUPER_AND_OVERLOADS_LEGACY = (  # signature, arguments, result types, results
    ("f()", (), UINT256, (4321,)),
    ("t()", (), UINT256, (4321,)),
    ("reset()", (), NOTHING, ()),
    ("direct()", (), UINT256, (2100001,)),
    ("t()", (), UINT256, (121,)),  # via-IR: 211
    ("reset()", (), NOTHING, ()),
    ("viaZ()", (), UINT256, (321,)),
    ("t()", (), UINT256, (321,)),
    ("reset()", (), NOTHING, ()),
    ("g()", (), UINT256, (77,)),
    ("setH(uint256,uint256)", (3, 9), NOTHING, ()),
    ("h(uint256)", (3,), UINT256, (9,)),
    ("over(uint256)", (5,), UINT256, (21005,)),
    ("over(uint256,uint256)", (5, 6), UINT256, (21022,)),
    ("over(bytes32)", (words(7),), UINT256, (7,)),
    ("t()", (), UINT256, (295729567,)),  # via-IR: 295629577
    ("reset()", (), NOTHING, ()),
    ("tagged()", (), UINT256, (6,)),
    ("t()", (), UINT256, (67,)),
    ("callPrivX()", (), UINT256, (100,)),
    ("callPrivY()", (), UINT256, (101,)),
    ("internalCalls()", (), UINT256, (4398,)),
)

MODIFIERS_OVER_REFERENCE_RETURNS = (  # signature, arguments, result types, results
    ("setup()", (), NOTHING, ()),
    ("tS(bool)", (True,), UINT256_UINT256, (101, 4)),
    ("tS(bool)", (False,), UINT256_UINT256, (103, 2)),
    ("tArr()", (), UINT256, (410,)),
    ("tBoth(bool)", (True,), UINT256_UINT256, (5, 2)),
    ("tCd(uint256[])", ([5, 6, 7],), UINT256_UINT256, (2, 6)),
    ("tMem()", (), UINT256_UINT256, (3, 42)),
    ("tFn(bool,uint256)", (True, 20), UINT256, (21,)),
    ("tFn(bool,uint256)", (False, 20), UINT256, (40,)),
    ("tTwice(bool)", (True,), UINT256, (101,)),
    ("vals()", (), ("uint256", "uint256", "uint256", "uint256", "uint256", "uint256"), (101, 2, 103, 4, 4, 112)),
)

FUNCTIONS_REACHED_THROUGH_INITIALIZERS_CALLS = (  # signature, arguments, result types, results
    ("call1()", (), UINT256, (42,)),
    ("call2(uint256)", (5,), UINT256, (10,)),
    ("call3()", (), UINT256, (7,)),
    ("t()", (), UINT256, (6,)),
)

FUNCTIONS_REACHED_THROUGH_INITIALIZERS_LINES = (
    # signature (`()`: the calldata has no selector), calldata, returned (None: reverts), payment
    ("()", (bytes.fromhex("12345678"),), ()),  # unknown selector
    ("t()", (), (1116,)),
    ("()", (), (), 3000),  # empty
    ("t()", (), (2236,)),
)

IMMUTABLES_SET_AT_DECLARATION = (  # signature, arguments, result types, results
    ("all()", (), ("uint256", "uint256", "bytes32", "int8", "uint8", "bool"), (21, 70,
     words(0xbd00792fc212d717910ed07d78f426b0ad78131ae0fb11b22b0dddd18dd0a232), -5, 2, True)),
    ("g()", (), BOOL, (True,)),
    ("A()", (), UINT256, (21,)),
    ("B()", (), UINT256, (70,)),
    ("N()", (), INT8, (-5,)),
    ("EN()", (), UINT8, (2,)),
)

ENUM_NAMED_RETURNS_FROM_ASSEMBLY = (  # signature, arguments, result types, results
    ("one()", (), UINT8, REVERTS),
    ("two()", (), UINT8_UINT256, REVERTS),
    ("twoOk()", (), UINT8_UINT256, (2, 1)),
    ("twoExplicit()", (), UINT8_UINT256, REVERTS),
    ("oneMod()", (), UINT8, REVERTS),
    ("twoMod()", (), ("uint256", "uint8"), REVERTS),
)

DIRTY_NARROW_RETURNS = (  # signature, arguments, result types, results
    ("a()", (), UINT8, (255,)),
    ("b()", (), UINT8, (255,)),
    ("c()", (), UINT8, (255,)),
    ("d()", (), UINT256, (256,)),
    ("e()", (), UINT256, (256,)),
    ("f()", (), UINT256, (256,)),
    ("g()", (), INT256, (127,)),
    ("h()", (), ("uint256", "bool"), (9029, True)),
    ("i()", (), BOOL, (True,)),
)

PAYABLE_ENTRY_CALLS_NONPAYABLE = (  # signature, arguments, result types, results, payment
    ("payDirect()", (), UINT256, (1,), 5000),
    ("payVia()", (), UINT256, (2,), 5000),
    ("payVia2()", (), UINT256, (7,), 5000),
    ("setStored()", (), NOTHING, ()),
    ("payStored()", (), UINT256, (8,), 5000),
    ("record()", (), NOTHING, REVERTS, 5000),
    ("record()", (), NOTHING, ()),
    ("count()", (), UINT256, (9,)),
)

ROUTER_RECEIVE_AND_FALLBACK = (
    # signature (`()`: the calldata has no selector), calldata, returned (None: reverts), payment
    ("()", (), ()),  # empty
    ("()", (), (), 5000),  # empty+value
    ("()", (bytes.fromhex("be"),), ()),  # 1 byte
    ("()", (bytes.fromhex("beef01"),), (), 7000),  # 3 bytes+value
    ("()", (bytes.fromhex("12345678"), 9), ()),  # unknown selector
    ("()", (bytes.fromhex("12345678"), 9), (), 3000),  # unknown selector+value
    ("f(uint256)", (41,), (42,)),  # ok
    ("f(uint256)", (41,), None, 1000),  # f+value
    ("f(uint256)", (bytes(20),), None),  # truncated
    ("f(uint256)", (), None),  # no args
    ("f(uint256)", (41, bytes.fromhex("ffff")), (42,)),  # extra data
    ("p()", (), (2500,), 2500),  # p+value
    ("p()", (), (0,)),  # no value
    ("seen()", (), (32, 36, 0x1234567800000000000000000000000000000000000000000000000000000000,
     0x900000000000000000000000000000000000000000000000000000000)),
    ("paid()", (), (17500,)),
    ("marker()", (), (1122223344,)),
)

ROUTER_FALLBACK_ONLY = (  # signature (`()`: the calldata has no selector), calldata, returned (None: reverts), payment
    ("()", (), ()),  # empty
    ("()", (), None, 5000),  # empty+value
    ("()", (bytes.fromhex("be"),), ()),  # 1 byte
    ("()", (bytes.fromhex("beef01"),), None, 7000),  # 3 bytes+value
    ("()", (bytes.fromhex("12345678"), 9), ()),  # unknown selector
    ("()", (bytes.fromhex("12345678"), 9), None, 3000),  # unknown selector+value
    ("f(uint256)", (41,), (42,)),  # ok
    ("f(uint256)", (41,), None, 1000),  # f+value
    ("f(uint256)", (bytes(20),), None),  # truncated
    ("f(uint256)", (), None),  # no args
    ("f(uint256)", (41, bytes.fromhex("ffff")), (42,)),  # extra data
    ("seen()", (), (32, 36, 0x1234567800000000000000000000000000000000000000000000000000000000,
     0x900000000000000000000000000000000000000000000000000000000)),
    ("marker()", (), (22233,)),
)

ROUTER_RECEIVE_ONLY = (  # signature (`()`: the calldata has no selector), calldata, returned (None: reverts), payment
    ("()", (), ()),  # empty
    ("()", (), (), 5000),  # empty+value
    ("()", (bytes.fromhex("be"),), None),  # 1 byte
    ("()", (bytes.fromhex("beef01"),), None, 7000),  # 3 bytes+value
    ("()", (bytes.fromhex("12345678"), 9), None),  # unknown selector
    ("()", (bytes.fromhex("12345678"), 9), None, 3000),  # unknown selector+value
    ("f(uint256)", (41,), (42,)),  # ok
    ("f(uint256)", (41,), None, 1000),  # f+value
    ("f(uint256)", (bytes(20),), None),  # truncated
    ("f(uint256)", (), None),  # no args
    ("f(uint256)", (41, bytes.fromhex("ffff")), (42,)),  # extra data
    ("marker()", (), (1133,)),
)

ROUTER_FALLBACK_RETURNING_BYTES = (
    # signature (`()`: the calldata has no selector), calldata, returned (None: reverts), payment
    ("()", (), (bytes.fromhex("aa00"),)),  # empty
    ("()", (), (bytes.fromhex("aa00"),), 5000),  # empty+value
    ("()", (bytes.fromhex("be"),), (bytes.fromhex("aabe01"),)),  # 1 byte
    ("()", (bytes.fromhex("beef01"),), (bytes.fromhex("aabeef0103"),), 7000),  # 3 bytes+value
    # unknown selector
    ("()", (bytes.fromhex("12345678"), 9),
     (bytes.fromhex("aa12345678000000000000000000000000000000000000000000000000000000000000000924"),)),
    # unknown selector+value
    ("()", (bytes.fromhex("12345678"), 9),
     (bytes.fromhex("aa12345678000000000000000000000000000000000000000000000000000000000000000924"),), 3000),
    ("f(uint256)", (41,), (42,)),  # ok
    ("f(uint256)", (41,), None, 1000),  # f+value
    ("f(uint256)", (bytes(20),), None),  # truncated
    ("f(uint256)", (), None),  # no args
    ("f(uint256)", (41, bytes.fromhex("ffff")), (42,)),  # extra data
    ("marker()", (), (22222233,)),
)

ROUTER_WITHOUT_FALLBACK = (
    # signature (`()`: the calldata has no selector), calldata, returned (None: reverts), payment
    ("()", (), None),  # empty
    ("()", (), None, 5000),  # empty+value
    ("()", (bytes.fromhex("be"),), None),  # 1 byte
    ("()", (bytes.fromhex("beef01"),), None, 7000),  # 3 bytes+value
    ("()", (bytes.fromhex("12345678"), 9), None),  # unknown selector
    ("()", (bytes.fromhex("12345678"), 9), None, 3000),  # unknown selector+value
    ("f(uint256)", (41,), (42,)),  # ok
    ("f(uint256)", (41,), None, 1000),  # f+value
    ("f(uint256)", (bytes(20),), None),  # truncated
    ("f(uint256)", (), None),  # no args
    ("f(uint256)", (41, bytes.fromhex("ffff")), (42,)),  # extra data
    ("marker()", (), (33,)),
)


RUNS = (  # fixture, contract, ABI profile, via-IR, deploy options, calls, calldata lines
    pytest.param("evm/modifier_chain_forms", "ModifierChainForms", "evm", True, {}, MODIFIER_CHAIN_FORMS_VIA_IR, (),
     id="modifier_chain_forms-evm-via-ir"),
    pytest.param("evm/modifier_chain_forms", "ModifierChainForms", "evm", False, {}, MODIFIER_CHAIN_FORMS_LEGACY, (),
     id="modifier_chain_forms-evm-legacy"),
    pytest.param("evm/constructor_schedule_diamond", "ConstructorScheduleDiamond", "evm", True, {},
     CONSTRUCTOR_SCHEDULE_DIAMOND_VIA_IR, (), id="constructor_schedule_diamond-evm-via-ir"),
    pytest.param("evm/constructor_schedule_diamond", "ConstructorScheduleDiamond", "evm", False, {},
     CONSTRUCTOR_SCHEDULE_DIAMOND_LEGACY, (), id="constructor_schedule_diamond-evm-legacy"),
    pytest.param("evm/public_getter_forms", "PublicGetterForms", "evm", True, {}, PUBLIC_GETTER_FORMS, (),
     id="public_getter_forms-evm-via-ir"),
    pytest.param("evm/public_getter_forms", "PublicGetterForms", "evm", False, {}, PUBLIC_GETTER_FORMS, (),
     id="public_getter_forms-evm-legacy"),
    pytest.param("evm/inheritance_super_and_overloads", "InheritanceSuperAndOverloads", "evm", True, {},
     INHERITANCE_SUPER_AND_OVERLOADS_VIA_IR, (), id="inheritance_super_and_overloads-evm-via-ir"),
    pytest.param("evm/inheritance_super_and_overloads", "InheritanceSuperAndOverloads", "evm", False, {},
     INHERITANCE_SUPER_AND_OVERLOADS_LEGACY, (), id="inheritance_super_and_overloads-evm-legacy"),
    pytest.param("evm/inheritance_super_and_overloads", "InheritanceSuperAndOverloads", "arc4", True, {},
     INHERITANCE_SUPER_AND_OVERLOADS_VIA_IR, (), id="inheritance_super_and_overloads-arc4-via-ir"),
    pytest.param("evm/modifiers_over_reference_returns", "ModifiersOverReferenceReturns", "evm", True, {},
     MODIFIERS_OVER_REFERENCE_RETURNS, (), id="modifiers_over_reference_returns-evm-via-ir"),
    pytest.param("evm/modifiers_over_reference_returns", "ModifiersOverReferenceReturns", "evm", False, {},
     MODIFIERS_OVER_REFERENCE_RETURNS, (), id="modifiers_over_reference_returns-evm-legacy"),
    pytest.param("evm/functions_reached_through_initializers", "FunctionsReachedThroughInitializers", "evm", True,
     {"extra_funding_microalgos": 1_000_000}, FUNCTIONS_REACHED_THROUGH_INITIALIZERS_CALLS,
     FUNCTIONS_REACHED_THROUGH_INITIALIZERS_LINES, id="functions_reached_through_initializers-evm-via-ir"),
    pytest.param("evm/immutables_set_at_declaration", "ImmutablesSetAtDeclaration", "evm", True, {},
     IMMUTABLES_SET_AT_DECLARATION, (), id="immutables_set_at_declaration-evm-via-ir"),
    pytest.param("evm/enum_named_returns_from_assembly", "EnumNamedReturnsFromAssembly", "evm", True, {},
     ENUM_NAMED_RETURNS_FROM_ASSEMBLY, (), id="enum_named_returns_from_assembly-evm-via-ir"),
    pytest.param("evm/enum_named_returns_from_assembly", "EnumNamedReturnsFromAssembly", "arc4", True, {},
     ENUM_NAMED_RETURNS_FROM_ASSEMBLY, (), id="enum_named_returns_from_assembly-arc4-via-ir"),
    pytest.param("evm/dirty_narrow_returns", "DirtyNarrowReturns", "evm", True, {}, DIRTY_NARROW_RETURNS, (),
     id="dirty_narrow_returns-evm-via-ir"),
    pytest.param("evm/payable_entry_calls_nonpayable", "PayableEntryCallsNonpayable", "evm", True, {},
     PAYABLE_ENTRY_CALLS_NONPAYABLE, (), id="payable_entry_calls_nonpayable-evm-via-ir"),
    pytest.param("evm/payable_entry_calls_nonpayable", "PayableEntryCallsNonpayable", "arc4", True, {},
     PAYABLE_ENTRY_CALLS_NONPAYABLE, (), id="payable_entry_calls_nonpayable-arc4-via-ir"),
    pytest.param("evm/router_entry_calldata_forms", "Both", "evm", True, {"extra_funding_microalgos": 1_000_000}, (),
     ROUTER_RECEIVE_AND_FALLBACK, id="router_receive_and_fallback-evm-via-ir"),
    pytest.param("evm/router_entry_calldata_forms", "FbOnly", "evm", True, {"extra_funding_microalgos": 1_000_000}, (),
     ROUTER_FALLBACK_ONLY, id="router_fallback_only-evm-via-ir"),
    pytest.param("evm/router_entry_calldata_forms", "RcvOnly", "evm", True, {"extra_funding_microalgos": 1_000_000}, (),
     ROUTER_RECEIVE_ONLY, id="router_receive_only-evm-via-ir"),
    pytest.param("evm/router_entry_calldata_forms", "Echo", "evm", True, {"extra_funding_microalgos": 1_000_000}, (),
     ROUTER_FALLBACK_RETURNING_BYTES, id="router_fallback_returning_bytes-evm-via-ir"),
    pytest.param("evm/router_entry_calldata_forms", "Neither", "evm", True, {"extra_funding_microalgos": 1_000_000}, (),
     ROUTER_WITHOUT_FALLBACK, id="router_without_fallback-evm-via-ir"),
)


@pytest.mark.parametrize("fixture, contract, profile, via_ir, deploy, cases, lines", RUNS)
def test_contract_structure_forms(harness, fixture, contract, profile, via_ir, deploy, cases, lines):
    app = harness.deploy(compile_app(harness, fixture, via_ir, profile), contract, **deploy)
    wrong = []
    for sig, args, kinds, values, *payment in cases:
        try:
            got = dual_call(harness, app, profile, sig, args, kinds, reverts=values is REVERTS, signed=True,
                            payment_wei=payment[0] if payment else 0)
        except Exception as error:  # the harness raises on another outcome than the row's
            got = f"{type(error).__name__}: {error}"[:300]
        if got != values:
            wrong.append((sig, args, got, values))
    assert not wrong, (len(wrong), wrong[:20])
    replay_expectation_lines(harness, app, lines)
