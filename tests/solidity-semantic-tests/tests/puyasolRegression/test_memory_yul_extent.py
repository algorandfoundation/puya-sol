"""Yul offsets derived from a named memory object: inside the allocation
(padding included) they see the object, a static walk into the next object
sees that object, and a read past the last allocation sees fresh memory.
Expected values measured on solc 0.8.26 legacy through the EVM oracle."""
import pytest

from framework import as_int, as_bytes

SOURCE = "puyasolRegression/contracts/memory_yul_extent.sol"
AA_WORD = bytes([0xAA]) + bytes(31)


@pytest.fixture
def app(harness):
    return harness.compile_and_deploy(SOURCE, "MemoryYulExtent")


def test_static_walk_sees_the_next_object(harness, app):
    assert as_int(harness.call(app, "structNeighbour()").abi_return) == 1


def test_extent_addition_cannot_wrap(harness, app):
    assert as_int(harness.call(app, "wrappedDisplacement()").abi_return) == 7


def test_padding_reads_zero_inside_the_allocation(harness, app):
    assert as_bytes(harness.call(app, "paddingRead()").abi_return) == AA_WORD
    assert as_bytes(harness.call(app, "arenaBytes(uint256)", 33).abi_return) == AA_WORD
    assert as_int(harness.call(app, "arenaArray(uint256)", 1).abi_return) == 5


def test_signature_split_shape(harness, app):
    sig = bytes(range(1, 66))
    r, s, v = harness.call(app, "ecdsaShape(bytes)", sig).abi_return
    assert (as_bytes(r), as_bytes(s), as_int(v)) == (sig[:32], sig[32:64], 65)


def test_padding_write_keeps_the_length(harness, app):
    assert as_int(harness.call(app, "paddingWriteZero()").abi_return) == 17
    assert as_int(harness.call(app, "paddingWriteNonzero()").abi_return) == 255


def test_past_the_last_allocation_reads_fresh_memory(harness, app):
    assert as_bytes(harness.call(app, "pastAllocation()").abi_return) == bytes(32)
    assert as_bytes(harness.call(app, "arenaBytes(uint256)", 1).abi_return) == bytes(32)
    assert as_int(harness.call(app, "arenaArray(uint256)", 0).abi_return) == 0
