"""Yul reaching an unnamed bytes/string through free-memory-pointer
arithmetic sees the object; scratch-only Yul leaves frame values alone.
Expected values measured on solc 0.8.26 legacy through the EVM oracle."""
import pytest

from framework import as_int, as_bytes

SOURCE = "puyasolRegression/contracts/memory_yul_unnamed_bytes.sol"


@pytest.fixture
def app(harness):
    return harness.compile_and_deploy(SOURCE, "MemoryYulUnnamedBytes")


def test_walk_to_unnamed_bytes(harness, app):
    length, first = harness.call(app, "walkToBytes(uint256)", 77).abi_return
    assert (as_int(length), as_int(first)) == (64, 77)


def test_walk_to_unnamed_string(harness, app):
    length, head = harness.call(app, "walkToString()").abi_return
    assert as_int(length) == 5
    assert as_bytes(head) == b"hello" + bytes(27)


def test_write_through_walk(harness, app):
    assert as_int(harness.call(app, "writeThroughWalk()").abi_return) == 42


def test_scratch_only_keeps_values(harness, app):
    total, digest = harness.call(app, "scratchOnly(uint256)", 5).abi_return
    assert as_int(total) == 37
    assert as_bytes(digest).hex() == (
        "bcdda56b5d08466ec462cbbe0adfa57cb0a15fcc8940ef68f702f21b787bc935")
