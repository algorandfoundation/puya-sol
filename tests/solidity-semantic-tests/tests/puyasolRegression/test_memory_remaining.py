"""Return identity, dirty defaults, and byte accesses at scratch page edges."""
import pytest

from framework import as_bytes, as_int


def test_tuple_return_sharing(harness):
    app = harness.deploy(harness.compile(
        "puyasolRegression/contracts/memory_return_sharing.sol"), "MemoryReturnSharing")
    for method in ("explicitAlias()", "namedAlias()", "forwardedAlias()", "mixedAlias()", "discardedAlias()"):
        assert as_int(harness.call(app, method).abi_return) == 9, method


@pytest.mark.parametrize("via_ir", [False, True])
def test_dirty_allocation_defaults(harness, via_ir):
    app = harness.deploy(harness.compile(
        "puyasolRegression/contracts/memory_dirty_defaults.sol",
        extra_args=["--codegen", "via-ir" if via_ir else "legacy"]), "MemoryDirtyDefaults")
    for length, index in ((32, 0), (5000, 3935), (5000, 4999)):
        assert as_int(harness.call(app, "bytesZero(uint256,uint256)", length, index).abi_return) == 0
    padding = bytes(32) if via_ir else b"\x00" + b"\xff" * 31
    assert as_bytes(harness.call(app, "bytesPadding()").abi_return) == padding
    assert as_int(harness.call(app, "wideArray()").abi_return) == 0
    assert harness.call(app, "wideStruct()").abi_return


def test_byte_reads_at_page_and_arena_edges(harness):
    app = harness.deploy(harness.compile(
        "puyasolRegression/contracts/memory_byte_edges.sol"), "MemoryByteEdges")
    for length, index in ((4000, 3935), (5000, 3934), (5000, 3935), (5000, 3936), (20320, 20319)):
        assert as_int(harness.call(app, "edge(uint256,uint256)", length, index).abi_return) == 43
    assert as_bytes(harness.call(app, "fixedBytesArray(uint256,uint256)", 130, 129).abi_return) == b"\x2a"
