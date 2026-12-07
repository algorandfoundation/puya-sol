"""Concat retains pointer values, live contents, solc tail writes and placement."""
import pytest

from framework import as_bytes, as_int


@pytest.mark.parametrize("via_ir", [False, True], ids=["legacy", "via-ir"])
def test_concat_tail_and_reference_semantics(harness, via_ir):
    app = harness.compile_and_deploy(
        "puyasolRegression/contracts/memory_concat_edges.sol", "MemoryConcatEdges",
        via_yul_behavior=via_ir)
    for dynamic_ in (False, True):
        assert as_int(harness.call(app, "dirtyTail(bool)", dynamic_).abi_return) == (0 if dynamic_ else 65535)
    assert tuple(map(as_bytes, harness.call(app, "rebind()").abi_return)) == (b"abcd", b"cd")


@pytest.mark.parametrize("via_ir", [False, True], ids=["legacy", "via-ir"])
def test_concat_invalidates_word_alignment(harness, via_ir):
    app = harness.compile_and_deploy(
        "puyasolRegression/contracts/memory_concat_page.sol", "MemoryConcatPage",
        via_yul_behavior=via_ir)
    size, last, prefix, a_size = harness.call(app, "pageCrossingHeader()").abi_return
    assert (as_int(size), as_bytes(last), as_bytes(prefix), as_int(a_size)) == (33, b"q", b"\x03", 3872)
