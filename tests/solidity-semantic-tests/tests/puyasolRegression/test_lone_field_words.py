"""A value narrower than its word that has the word to itself (bool, uint64, int8, bytes4, uint128, an enum, a
mapping's uint64 or bool) keeps the word's other bytes on a typed write, an update and a delete, in a declared page
and in a hashed one; a cleared mapping entry reads back as zero. Assembly sets every byte of the words first.
Expectations: solc 0.8.38 (1835d247) on py-evm, legacy and via-IR (the same in both)."""

import pytest

from framework.dual import compile_app, dual_call


def kept(low_hex, size):
    """A word whose low `size` bytes are `low_hex` and whose other bytes are 0xff."""
    return b"\xff" * (32 - size) + bytes.fromhex(low_hex.rjust(2 * size, "0"))


B32 = ("bytes32",)
CASES = [
    ("writes()", B32 * 6, (kept("01", 1), kept("07", 8), kept("fe", 1), kept("01020304", 4), kept("05", 16),
                           kept("02", 1))),
    ("updates()", B32 * 3, (kept("07", 8), kept("ff", 1), kept("03", 16))),
    ("deletes()", B32 * 5, (kept("00", 1), kept("00", 8), kept("00", 4), kept("00", 16), kept("00", 1))),
    ("hashed()", B32 * 3 + ("bool",), (kept("09", 8), bytes(31) + b"\x01", bytes(32), True)),
]


@pytest.mark.parametrize("case", CASES, ids=[case[0][:-2] for case in CASES])
def test_a_lone_field_keeps_its_word(harness, via_ir, profile, case):
    signature, types, expected = case
    app = harness.deploy(compile_app(harness, "lone_field_words", via_ir, profile), "LoneFieldWords",
                         fund_wei=2_000_000)
    assert dual_call(harness, app, profile, signature, (), types) == expected
