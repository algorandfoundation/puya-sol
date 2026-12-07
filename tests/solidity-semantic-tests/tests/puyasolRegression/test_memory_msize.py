"""MSIZE counts accessed memory, independently of allocation and backing pages."""
import pytest

from framework import as_int


@pytest.fixture(params=[False, True], ids=["legacy", "via-ir"])
def app(harness, request):
    return harness.compile_and_deploy(
        "puyasolRegression/contracts/memory_msize.sol", "MemoryMsize",
        via_yul_behavior=request.param), request.param


def test_word_byte_reads_and_evaluation_order(harness, app):
    deployed, _ = app
    assert tuple(map(as_int, harness.call(deployed, "initial()").abi_return)) == (96, 128)
    assert tuple(map(as_int, harness.call(deployed, "movePointer(uint256)", 8192).abi_return)) == (96, 8192)
    for offset in (0, 96, 128, 129, 4095):
        for operation in range(3):
            width = 1 if operation == 2 else 32
            expected = max(96, (offset + width + 31) // 32 * 32)
            assert as_int(harness.call(deployed, "access(uint256,uint256)", offset, operation).abi_return) == expected
    for method in ("internalRead", "highWater"):
        assert as_int(harness.call(deployed, method + "(uint256)", 4095).abi_return) == 4128
    assert tuple(map(as_int, harness.call(deployed, "evaluationOrder(uint256)", 4095).abi_return)) == (96, 4128)
    # A self-call runs in a copy with its own memory: the callee's growth
    # does not reach the caller.
    inside, after = map(as_int, harness.call(deployed, "selfStatic()").abi_return)
    assert inside == 4128 and after < 4128


def test_ranges_copies_and_zero_lengths(harness, app):
    deployed, _ = app
    huge = 2**256 - 1
    for method in ("hashRange", "calldataRange"):
        for offset, length, expected in ((200, 33, 256), (4095, 2, 4128), (huge, 0, 96)):
            assert as_int(harness.call(deployed, method + "(uint256,uint256)", offset, length).abi_return) == expected
    for dest, source, length, expected in ((128, 8000, 32, 8032), (8000, 128, 32, 8032), (huge, huge, 0, 96)):
        assert as_int(harness.call(deployed, "copy(uint256,uint256,uint256)", dest, source, length).abi_return) == expected
    for args, expected in [((512, 1, 4096, 200), 4320), ((512, 0, 4096, 200), 4320), ((huge, 0, huge, 0), 96)]:
        assert as_int(harness.call(deployed, "identity(uint256,uint256,uint256,uint256)", *args).abi_return) == expected


def test_high_level_allocations_and_byte_access(harness, app):
    deployed, via_ir = app
    for kind in range(3):
        for length in (0, 1, 31, 32, 33):
            expected = 160 + ((length + 31) // 32 * 32 if kind == 0 else length * 32)
            assert tuple(map(as_int, harness.call(deployed, "allocate(uint256,uint256)", length, kind).abi_return)) == (expected, expected)
    for write in (False, True):
        for offset in (4096, 4097):
            for index in (0, 1, 31, 32):
                expected = (offset + 32 + index + (1 if write else 32) + 31) // 32 * 32
                assert as_int(harness.call(deployed, "forged(uint256,uint256,bool)", offset, index, write).abi_return) == expected * 256


def test_encoding_and_calldata_memory_extent(harness, app):
    deployed, via_ir = app
    for kind, (size, free) in enumerate(((192, 192), (192, 161), (224, 196), (224, 163))):
        if via_ir:
            free = (free + 31) // 32 * 32
        assert tuple(map(as_int, harness.call(deployed, "encode(uint256,uint256)", 55, kind).abi_return)) == (size, free)
    assert as_int(harness.call(deployed, "decodeBytes()").abi_return) == 352
    for length in (0, 1, 31, 32, 33):
        free = 160 + (length + 31) // 32 * 32
        expected = (160 + length + 32 + 31) // 32 * 32
        for method in ("argument", "copyArgument"):
            assert tuple(map(as_int, harness.call(deployed, method + "(bytes)", b"x" * length).abi_return)) == (expected, free)
