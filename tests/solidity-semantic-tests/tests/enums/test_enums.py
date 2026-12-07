"""Tests for the enums category."""

from framework import as_int
from framework.revert import Panic, RawRevert


def test_constructing_enums_from_ints(harness):
    app = harness.compile_and_deploy("enums/contracts/constructing_enums_from_ints.sol")
    # test() -> 1
    assert as_int(harness.call(app, "test()").abi_return) == 1

def test_enum_explicit_overflow(harness):
    app = harness.compile_and_deploy("enums/contracts/enum_explicit_overflow.sol")
    # getChoiceExp(uint256): 2 -> 2
    assert as_int(harness.call(app, "getChoiceExp(uint256)", 2).abi_return) == 2
    # getChoiceExp(uint256): 3 -> FAILURE, hex"4e487b71", 0x21 # These should throw #
    harness.call(app, "getChoiceExp(uint256)", 3, expect_revert=Panic(0x21))
    # getChoiceFromSigned(int256): -1 -> FAILURE, hex"4e487b71", 0x21
    harness.call(app, "getChoiceFromSigned(int256)", 0xffffffffffffffffffffffffffffffffffffffffffffffffffffffffffffffff, expect_revert=Panic(0x21))
    # getChoiceFromMax() -> FAILURE, hex"4e487b71", 0x21
    harness.call(app, "getChoiceFromMax()", expect_revert=Panic(0x21))
    # getChoiceExp(uint256): 2 -> 2 # These should work #
    assert as_int(harness.call(app, "getChoiceExp(uint256)", 2).abi_return) == 2
    # getChoiceExp(uint256): 0 -> 0
    assert as_int(harness.call(app, "getChoiceExp(uint256)", 0).abi_return) == 0

def test_enum_explicit_overflow_homestead(harness):
    app = harness.compile_and_deploy("enums/contracts/enum_explicit_overflow_homestead.sol", evm_version='spuriousDragon')
    # getChoiceExp(uint256): 3 -> FAILURE # These should throw #
    harness.call(app, "getChoiceExp(uint256)", 3, expect_revert=Panic(0x21))
    # getChoiceFromSigned(int256): -1 -> FAILURE
    harness.call(app, "getChoiceFromSigned(int256)", 0xffffffffffffffffffffffffffffffffffffffffffffffffffffffffffffffff, expect_revert=Panic(0x21))
    # getChoiceFromMax() -> FAILURE
    harness.call(app, "getChoiceFromMax()", expect_revert=Panic(0x21))
    # getChoiceExp(uint256): 2 -> 2 # These should work #
    assert as_int(harness.call(app, "getChoiceExp(uint256)", 2).abi_return) == 2
    # getChoiceExp(uint256): 0 -> 0
    assert as_int(harness.call(app, "getChoiceExp(uint256)", 0).abi_return) == 0

def test_enum_referencing(harness):
    app = harness.compile_and_deploy("enums/contracts/enum_referencing.sol")
    # f() -> 3
    assert as_int(harness.call(app, "f()").abi_return) == 3
    # g() -> 3
    assert as_int(harness.call(app, "g()").abi_return) == 3
    # f() -> 3
    assert as_int(harness.call(app, "f()").abi_return) == 3
    # g() -> 3
    assert as_int(harness.call(app, "g()").abi_return) == 3
    # h() -> 1
    assert as_int(harness.call(app, "h()").abi_return) == 1
    # x() -> 1
    assert as_int(harness.call(app, "x()").abi_return) == 1
    # y() -> 3
    assert as_int(harness.call(app, "y()").abi_return) == 3

def test_enum_with_256_members(harness):
    app = harness.compile_and_deploy("enums/contracts/enum_with_256_members.sol")
    # getMinMax() -> 0, 255
    r = harness.call(app, "getMinMax()")
    assert tuple(as_int(x) for x in r.abi_return) == (0, 255)
    # intToEnum(uint8): 0 -> 0
    assert as_int(harness.call(app, "intToEnum(uint8)", 0).abi_return) == 0
    # intToEnum(uint8): 255 -> 255
    assert as_int(harness.call(app, "intToEnum(uint8)", 255).abi_return) == 255
    # enumToInt(uint8): 0 -> 0
    assert as_int(harness.call(app, "enumToInt(uint8)", 0).abi_return) == 0
    # enumToInt(uint8): 255 -> 255
    assert as_int(harness.call(app, "enumToInt(uint8)", 255).abi_return) == 255
    # enumToInt(uint8): 256 -> FAILURE
    harness.call(app, "enumToInt(uint8)", 256, expect_revert=RawRevert(b""))
    assert as_int(harness.call(
        app, "decodeEnum(bytes)", (0).to_bytes(32, "big")).abi_return) == 0
    assert as_int(harness.call(
        app, "decodeEnum(bytes)", (255).to_bytes(32, "big")).abi_return) == 255

def test_invalid_enum_logged(harness):
    app = harness.compile_and_deploy("enums/contracts/invalid_enum_logged.sol")
    # test_log_ok() -> 1
    assert as_int(harness.call(app, "test_log_ok()").abi_return) == 1
    # test_log() -> FAILURE, hex"4e487b71", 0x21
    harness.call(app, "test_log()", expect_revert=Panic(0x21))

def test_minmax(harness):
    app = harness.compile_and_deploy("enums/contracts/minmax.sol")
    # min() -> 0
    assert as_int(harness.call(app, "min()").abi_return) == 0
    # max() -> 3
    assert as_int(harness.call(app, "max()").abi_return) == 3

def test_using_contract_enums_with_explicit_contract_name(harness):
    app = harness.compile_and_deploy("enums/contracts/using_contract_enums_with_explicit_contract_name.sol")
    # answer() -> 1
    assert as_int(harness.call(app, "answer()").abi_return) == 1

def test_using_enums(harness):
    app = harness.compile_and_deploy("enums/contracts/using_enums.sol")
    # getChoice() -> 2
    assert as_int(harness.call(app, "getChoice()").abi_return) == 2

def test_using_inherited_enum(harness):
    app = harness.compile_and_deploy("enums/contracts/using_inherited_enum.sol")
    # answer() -> 1
    assert as_int(harness.call(app, "answer()").abi_return) == 1

def test_using_inherited_enum_excplicitly(harness):
    app = harness.compile_and_deploy("enums/contracts/using_inherited_enum_excplicitly.sol")
    # answer() -> 1
    assert as_int(harness.call(app, "answer()").abi_return) == 1


def test_enum_side_effect_once(harness):
    """enums/contracts/enum_side_effect_once.sol

    CUSTOM regression guard (NOT vendored). A side-effecting enum value used in
    an `emit E(f())` or a direct `return f()` must evaluate once. Both sites
    reference the value twice (range-assert 0x21 + the field/return) and ran
    f() twice before the fix (makeEvalOnce wrap in SolEmitStatement /
    SolExpressionStatement).
    """
    app = harness.compile_and_deploy("enums/contracts/enum_side_effect_once.sol")
    assert as_int(harness.call(app, "emitOnce()").abi_return) == 1
    assert tuple(as_int(x) for x in harness.call(app, "retOnce()").abi_return) == (1, 1)
    harness.call(app, "retDirect()")
    assert as_int(harness.call(app, "cnt()").abi_return) == 1
