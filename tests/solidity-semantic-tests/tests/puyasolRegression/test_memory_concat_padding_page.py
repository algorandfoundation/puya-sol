"""Padding is a byte-range write even when every allocation is aligned."""
import pytest

from framework import as_bytes, as_int


@pytest.mark.parametrize("via_ir", [False, True], ids=["legacy", "via-ir"])
def test_concat_cleanup_across_page(harness, via_ir):
    app = harness.compile_and_deploy(
        "puyasolRegression/contracts/memory_concat_padding_page.sol", "MemoryConcatPaddingPage",
        via_yul_behavior=via_ir)
    for n in (1920, 1921, 1937, 1951, 1952):
        size, last = harness.call(app, "cleanup(uint256)", n).abi_return
        assert (as_int(size), as_bytes(last)) == (n, b"q")
