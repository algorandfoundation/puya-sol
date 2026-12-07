"""Under the EVM profile an address is solc's 160-bit field wherever it is stored. A whole-array read of address[],
address[2] or address[5] takes the low 160 bits of each word; a whole-array copy, from storage, memory (also with
the elements left dirty by assembly) or calldata, stores each word as those bits with zeros above; an element's
write, push, pop and delete, a struct member's write, a struct copy and a legacy `delete` of a struct keep the upper
96 bits of the word. The words are set by assembly first, in declared and in hashed pages. Each call runs on its
own deployment. Expectations: solc 0.8.38 (1835d247) on py-evm, legacy and via-IR."""

import pytest

from framework.dual import compile_app
from framework.evm import evm_call


def word(hex_text):
    return bytes.fromhex(hex_text.rjust(64, "0"))


FULL = b"\xff" * 32
ZERO = bytes(32)
KEPT_ZERO = b"\xff" * 12 + bytes(20)
A = "0x" + "00" * 18 + "1234"
B = "0x" + "00" * 18 + "5678"
W1234, W5678 = word("1234"), word("5678")
KEPT_1234, KEPT_5678 = b"\xff" * 12 + word("1234")[12:], b"\xff" * 12 + word("5678")[12:]
LOW_11 = bytes(12) + b"\x11" * 20
MIXED = b"\xaa" * 12 + b"\x11" * 20
LOW_FF = bytes(12) + b"\xff" * 20
B32 = ("bytes32",)

# (signature, arguments, result types, legacy result, via-IR result)
CASES = [
    ("wholeReads()", (), ("bool", "bool", "bool", "bytes32"),
     (True, True, True, word("0325d2875351b141a028c5f7350ee4a4ef967adb4ea616fe12b2c3e2206a5f6b")), None),
    ("wholeCopies()", (), B32 * 7, (LOW_11,) * 6 + (MIXED,), None),
    ("wholeWrites()", (), B32 * 7, (W1234, W5678, ZERO, W1234, W5678, LOW_FF, W1234), None),
    ("calldataWrite(address[])", ([A, B],), B32 * 2, (W1234, W5678), None),
    ("elementWrites()", (), B32 * 4, (KEPT_1234, KEPT_5678, KEPT_ZERO, KEPT_ZERO), None),
    ("structReads()", (), ("bool", "bool"), (True, True), None),
    ("structWrites()", (), B32 * 5, (KEPT_1234, KEPT_5678, word("09"), b"\xff" * 12 + b"\x11" * 20, word("07")), None),
    ("structDelete()", (), B32 * 2, (KEPT_ZERO, ZERO), (ZERO, ZERO)),
    ("hashedWrites()", (), B32 * 5 + ("bool",), (KEPT_1234, KEPT_ZERO, W1234, W5678, ZERO, True),
     (KEPT_1234, ZERO, W1234, W5678, ZERO, True)),
    ("rangeWrites()", (), B32 * 3, (W5678, W1234, W1234), None),
]


@pytest.mark.parametrize("case", CASES, ids=[case[0].split("(")[0] for case in CASES])
def test_an_address_is_a_160_bit_field(harness, via_ir, case):
    signature, arguments, types, legacy, via_ir_result = case
    app = harness.deploy(compile_app(harness, "evm/address_word_spans", via_ir, "evm"), "AddressWordSpans",
                         fund_wei=5_000_000)
    expected = via_ir_result if via_ir and via_ir_result is not None else legacy
    assert evm_call(harness, app, signature, arguments, types, budget_pool=16) == expected
