"""Full arena extent and free-memory pointer validation."""
import pytest

from framework import as_int
from framework.revert import Check, Panic


@pytest.fixture
def app(harness):
    artifacts = harness.compile(
        "puyasolRegression/contracts/memory_allocation_bounds.sol",
    )
    return harness.deploy(artifacts, "MemoryAllocationBounds")


def test_complete_allocation_must_fit(harness, app):
    # Five 4096-byte pages, minus the initial 128 bytes and the bytes header.
    assert as_int(harness.call(app, "one(uint256)", 20320).abi_return) == 20320
    assert harness.call(app, "one(uint256)", 20321, expect_revert=Panic(0x41)).reverted
    assert as_int(harness.call(app, "two(uint256)", 10000).abi_return) == 20000
    assert harness.call(app, "two(uint256)", 10208, expect_revert=Panic(0x41)).reverted


def test_free_memory_pointer_high_bits_are_not_truncated(harness, app):
    assert harness.call(app, "forgedPointer()", expect_revert=Check('EVM free-memory pointer exceeds uint64')).reverted
