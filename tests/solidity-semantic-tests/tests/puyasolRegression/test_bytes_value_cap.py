"""A memory `bytes` around the AVM value cap (4,096 bytes), stored and read back.

The storage writer pads the last chunk and images a page at a time; neither intermediate may exceed one AVM value
when the payload fits in one, and a shorter store must clear the data words the longer one left. Lengths: the last
whole-chunk length below the cap, the first length padded to a full 128 chunks, the cap itself and one past it
(the arena copy path), then back down to a long, a short and an empty value. After every store: the stored length,
the bytes at 0, n / 2 and n - 1, and the data words 0, 126, 127 and 128 read through solc's slot arithmetic; the
keccak256 of the whole value only up to the cap, since a longer value is beyond one AVM value. Expectations are
Solidity's: solc's bytes layout (short form below 32 bytes, else the data words at keccak256(slot), cleared on a
shrink) and the pattern itself.
"""
import pytest

from framework import as_bytes, as_int
from framework.call import UnexpectedRevert
from framework.values import keccak256

SOURCE = "puyasolRegression/contracts/bytes_value_cap.sol"
MODES = [
    pytest.param({}, id="via-ir"),
    pytest.param({"via_yul_behavior": False}, id="legacy"),
    pytest.param({"extra_args": ["--no-memory-promotion"]}, id="no-promotion"),
]
LENGTHS = [4064, 4065, 4095, 4096, 4097, 4064, 31, 0]
WORDS = [0, 126, 127, 128]
CAP = 4096


def pattern(n):
    b = bytearray(n)
    if n:
        b[0] = 0x11
        b[n // 2] = 0x33
        b[n - 1] = 0x22
    return bytes(b)


def probes(n):
    b = pattern(n)
    return bytes([b[0], b[n // 2], b[n - 1]]) if n else bytes(3)


def word(n, i):
    """Data word i of the long form; zero in the short form and past the value."""
    b = pattern(n)
    return b[32 * i:32 * i + 32].ljust(32, b"\0") if n >= 32 and 32 * i < n else bytes(32)


@pytest.mark.parametrize("mode", MODES)
@pytest.mark.parametrize("which", ["Direct", "Member"])
def test_bytes_around_the_value_cap(harness, mode, which):
    app = harness.deploy(harness.compile(SOURCE, **mode), "BytesValueCap", extra_funding_microalgos=20_000_000)
    for n in LENGTHS:
        try:
            length, got = harness.call(app, f"store{which}(uint256)", n, extra_fee=100_000, budget_pool=8).abi_return
        except UnexpectedRevert as revert:
            pytest.fail(f"store{which} with {n} bytes: {revert}")
        assert (as_int(length), as_bytes(got)) == (n, probes(n)), (which, n)
        stored = harness.call(app, f"words{which}(uint256[])", WORDS, extra_fee=100_000, budget_pool=4).abi_return
        assert [as_bytes(w) for w in stored] == [word(n, i) for i in WORDS], (which, n)
        if n <= CAP:
            digest = harness.call(app, f"digest{which}()", extra_fee=100_000, budget_pool=8).abi_return
            assert as_bytes(digest) == keccak256(pattern(n)), (which, n)
