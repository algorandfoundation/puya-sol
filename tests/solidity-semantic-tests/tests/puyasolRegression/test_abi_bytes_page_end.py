"""A `bytes` value copied from calldata or `abi.decode` whose zero word crosses a memory page boundary.

solc's ABI decoder clears a full word after the payload. With `new uint256[](121)` before a 22-byte payload that
word starts at byte 4086, 10 bytes below a 4,096-byte page boundary, and it was written with the writer for words
inside one page ("replacement end 4118 beyond original length: 4096"). Expected values (`msize()` after the
copy) are solc 0.8.38's on py-evm, the same on both pipelines.
"""
from eth_abi import encode

from framework.dual import compile_app, dual_call

DATA = bytes([0x11]) * 22
CASES = (  # signature, payload, n, msize
    ("fromCalldata(bytes,uint256)", DATA, 100, 3456),
    ("fromCalldata(bytes,uint256)", DATA, 121, 4128),
    ("fromCalldata(bytes,uint256)", DATA, 122, 4160),
    ("fromDecode(bytes,uint256)", encode(["bytes"], [DATA]), 100, 3456),
    ("fromDecode(bytes,uint256)", encode(["bytes"], [DATA]), 121, 4128),
    ("fromDecode(bytes,uint256)", encode(["bytes"], [DATA]), 122, 4160),
    ("fromCalldata(bytes,uint256)", bytes([0x33]) * 31, 121, 4128),
    ("fromCalldata(bytes,uint256)", b"", 121, 4096),
)


def test_zero_word_after_a_copied_bytes_value_may_cross_a_page(harness, via_ir, profile):
    app = harness.deploy(compile_app(harness, "abi_bytes_page_end", via_ir, profile), "AbiBytesPageEnd")
    for sig, payload, n, msize in CASES:
        assert dual_call(harness, app, profile, sig, (payload, n)) == (msize,), (sig, len(payload), n)
    assert dual_call(harness, app, profile, "readBack(bytes,uint256)", (DATA, 121), ("bytes", "uint256")) == (DATA, 4128)
