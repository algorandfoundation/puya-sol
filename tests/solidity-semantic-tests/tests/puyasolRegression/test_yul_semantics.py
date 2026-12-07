"""Yul semantics: msize after a constant-range read, far constant calldataload, halt region
types in a Yul function, byte-wise constant shifts and signextend, comparison words, function-pointer
assignment. Expectations: solc 0.8.37 on the EVM, legacy and via-IR (identical)."""
from framework import as_int
from framework.revert import Panic

CONTRACTS = "puyasolRegression/contracts/"
FIXTURE = CONTRACTS + "yul_semantics.sol"
X = 0x80112233445566778899aabbccddeeff00112233445566778899aabbccdd81fe
Y = 0x7f00000000000000000000000000000000000000000000000000000000017f01


def ints(result):
    return [as_int(v) for v in result.abi_return]


def test_constant_range_read_grows_msize(harness, via_ir):
    app = harness.compile_and_deploy(FIXTURE, "YulMsize", via_yul_behavior=via_ir)
    assert as_int(harness.call(app, "grow()").abi_return) == 0x320


def test_far_constant_calldataload_is_zero(harness, via_ir):
    app = harness.compile_and_deploy(FIXTURE, "YulCalldataFar", via_yul_behavior=via_ir)
    assert as_int(harness.call(app, "far()").abi_return) == 0


def test_halt_region_word_offset_uint64_size(harness, via_ir):
    app = harness.compile_and_deploy(FIXTURE, "YulHaltRegion", via_yul_behavior=via_ir)
    assert as_int(harness.call(app, "fin()").abi_return) == 42
    assert as_int(harness.call(app, "fin2()").abi_return) == 43


def test_byte_shifts_signextend_and_comparison_words(harness, via_ir):
    app = harness.compile_and_deploy(FIXTURE, "YulWordOps", via_yul_behavior=via_ir)
    assert ints(harness.call(app, "shifts(uint256)", X)) == [
        0xccdd81fe << 224, X >> 96, (X << 8) % 2**256, 0x80]
    assert ints(harness.call(app, "shifts(uint256)", Y)) == [
        0x17f01 << 224, Y >> 96, (Y << 8) % 2**256, 0x7f]
    assert ints(harness.call(app, "sext(uint256)", X)) == [
        2**256 - 2, 2**256 - 0x10000 + 0x81fe, X - (0x80 << 248)]
    assert ints(harness.call(app, "sext(uint256)", Y)) == [0x01, 0x7f01, 0x17f01]
    assert [as_int(harness.call(app, "cmp(uint256,uint256)", x, 2).abi_return) for x in (1, 2, 3)] == [11, 0, 1]


PANIC_51 = bytes.fromhex("4e487b71") + (0x51).to_bytes(32, "big")


def test_function_pointer_assembly_assignment(harness, via_ir):
    """Yul assigns an internal function pointer from a word: a stashed pointer round-trips, a Yul function swaps
    two, and a word naming no function reverts at the call (solc: Panic(0x51) via IR, an invalid jump in legacy;
    puya-sol logs the Panic in both)."""
    app = harness.compile_and_deploy(CONTRACTS + "yul_function_pointer_assign.sol", "YulFunctionPointerAssign",
                                     via_yul_behavior=via_ir)
    assert [as_int(harness.call(app, "roundTrip(bool,uint256)", s, 7).abi_return) for s in (False, True)] == [14, 49]
    assert [as_int(harness.call(app, "swapped(bool)", s).abi_return) for s in (False, True)] == [910, 625]
    for word in (0, 0xffff, 2**64 + 1, 2**256 - 1):
        result = harness.call(app, "forged(uint256)", word, expect_revert=Panic(0x51))
        assert result.revert_data == PANIC_51, (hex(word), result.revert_data.hex())
