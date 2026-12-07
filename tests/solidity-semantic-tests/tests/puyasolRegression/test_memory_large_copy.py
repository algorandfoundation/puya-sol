"""Arena copies may span many AVM values, including overlapping regions."""
import pytest

from framework import as_bytes, as_int
from framework.revert import Check, Trap


@pytest.fixture
def app(harness):
    return harness.compile_and_deploy(
        "puyasolRegression/contracts/memory_large_copy.sol", "MemoryLargeCopy")


@pytest.mark.parametrize("dst,src", [(1, 0), (0, 1), (0, 0), (700, 0), (0, 700)])
def test_large_overlapping_copy(harness, app, dst, src):
    indexes = [0, 31, 32, 4064, 4095, 4096, 4991, 5000]
    expected = bytes((src + i) // 32 % 256 if (src + i) % 32 == 31 else 0 for i in indexes)
    actual = harness.call(app, "overlap(uint256,uint256,uint256)", dst, src, 5001).abi_return
    assert as_bytes(actual) == expected


def test_empty_copy_does_not_dereference(harness, app):
    assert as_int(harness.call(app, "empty()").abi_return) == 42
    # Also exercise a runtime zero length, where narrowing cannot be folded
    # away at compile time with the literal-zero branch.
    maximum = (1 << 256) - 1
    assert as_int(harness.call(app, "outOfBounds(uint256,uint256,uint256)",
                               maximum, maximum, 0).abi_return) == 42


OFFSET = Check("EVM offset exceeds AVM uint64 range")


# A range just past the modeled memory traps on the scratch slot number, not at a named check.
@pytest.mark.parametrize("dst,src,count,reason", [(1 << 255, 0, 1, OFFSET), (0, 1 << 255, 1, OFFSET),
                                                  (0, 0, 1 << 255, OFFSET),
                                                  (32760, 0, 32, Trap("invalid scratch index 258"))])
def test_copy_rejects_out_of_arena_ranges(harness, app, dst, src, count, reason):
    harness.call(app, "outOfBounds(uint256,uint256,uint256)", dst, src, count, expect_revert=reason)
