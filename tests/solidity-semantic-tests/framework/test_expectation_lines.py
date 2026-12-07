"""The bytes of a solc expectation line, the replay's judgement of a line and the values a call gives under each ABI
profile, without a node."""
import pytest

from framework.call import Result
from framework.dual import dual_call
from framework.evm import (RETURN_PREFIX, evm_call_events, expectation_lines, replay_expectation_lines, signature_types,
                           words)
from framework.values import evm_selector, rpad


def test_words_are_the_bytes_an_expectation_line_lists():
    assert words() == b""
    assert words(1, 0x20) == (1).to_bytes(32, "big") + (32).to_bytes(32, "big")
    assert words(-2) == (2**256 - 2).to_bytes(32, "big")
    assert words("") == bytes(32)
    assert words("ab", "h\0") == b"ab" + bytes(30) + b"h" + bytes(31)
    assert words(bytes.fromhex("4200ef")) == b"\x42\x00\xef"
    assert words(rpad(bytes.fromhex("4200ef"))) == b"\x42\x00\xef" + bytes(29)
    with pytest.raises(AssertionError):
        words("a" * 33)


class Answers:
    """Stands for the harness: records the calls and answers them in order."""

    def __init__(self, *results):
        self.results, self.sent = list(results), []

    def call_raw(self, app, selector, **options):
        self.sent.append((selector, options))
        return self.results.pop(0)

    def call_bare(self, app, **options):
        return self.call_raw(app, None, **options)

    def call(self, app, signature, *arguments, **options):
        return self.call_raw(app, signature, arguments=arguments, **options)


def test_lines_go_out_as_written_and_are_judged_by_outcome_and_returned_bytes():
    reverted = Result(reverted=True, fail_message="logic eval error: assert failed pc=7")
    harness = Answers(reverted, Result(logs=[b"an event", RETURN_PREFIX + words(7)]),
                      Result(logs=[RETURN_PREFIX + words(1)]), Result(), Result(logs=[RETURN_PREFIX]))
    replay_expectation_lines(harness, None, [
        ("f(uint256[])", (0x20, 1), None),
        ("g()", (), (7,)),
        ("pay()", (bytes.fromhex("4200"),), (1,), 5),
        ("()", (), ()),
        ("()", (bytes.fromhex("12345678"), 9), ()),
    ], budget_pool=12)
    selectors, options = zip(*harness.sent)
    assert selectors == (evm_selector("f(uint256[])"), evm_selector("g()"), evm_selector("pay()"), None,
                         bytes.fromhex("12345678"))
    assert [sent.get("extra_args") for sent in options] == [(words(0x20, 1),), (b"",), (b"\x42\x00",), None,
                                                            (words(9),)]
    assert [sent["payment_wei"] for sent in options] == [0, 0, 5, 0, 0]
    assert all(sent["allow_revert"] and sent["extra_fee"] == 40_000 and sent["budget_pool"] == 12 for sent in options)

    out_of_budget = Result(reverted=True, fail_message="logic eval error: dynamic cost budget exceeded")
    harness = Answers(Result(logs=[RETURN_PREFIX + bytes(32)]), Result(logs=[RETURN_PREFIX + bytes(32)]),
                      reverted, out_of_budget)
    with pytest.raises(AssertionError, match="4 of 4 lines differ from solc") as failure:
        replay_expectation_lines(harness, None, [("g()", (), (7,)), ("h()", (), None), ("g()", (), (7,)),
                                                 ("h()", (), None)])
    assert "g(): (): returns " + bytes(32).hex() in str(failure.value) and "h(): (): succeeds" in str(failure.value)
    assert "g(): (): fails (revert" in str(failure.value) and "another reason than the program" in str(failure.value)


def test_parameter_types_are_split_outside_tuples():
    assert signature_types("f()") == []
    assert signature_types("f(uint256,bytes)") == ["uint256", "bytes"]
    assert signature_types("g(uint8[],(uint256,(bool,bytes))[2],string)") == [
        "uint8[]", "(uint256,(bool,bytes))[2]", "string"]
    assert signature_types("(uint8,int16,bool)") == ["uint8", "int16", "bool"]


def test_an_arc4_result_takes_the_form_of_the_evm_decoding():
    kinds = ("int16", "string", "bytes4", "uint256[]", "(uint8,int16,bool)[2]", "bytes")
    harness = Answers(Result(abi_return=[2**256 - 2, "ab", [1, 2, 3, 4], [5, 6], [[7, 2**256 - 1, True], [8, 9, False]],
                                         b"xy"]))
    assert dual_call(harness, None, "arc4", "f()", (), kinds, signed=True) == (
        -2, "ab", b"\x01\x02\x03\x04", (5, 6), ((7, -1, 1), (8, 9, 0)), b"xy")
    assert harness.sent == [("f()", {"arguments": (), "extra_fee": 40_000, "expect_revert": False})]


def test_the_events_of_an_evm_call_are_its_logs_without_the_return_record():
    harness = Answers(Result(logs=[words(1, 2), words(3), RETURN_PREFIX + words(7)]), Result(logs=[words(4)]))
    assert evm_call_events(harness, None, "f(uint256)", (5,)) == ((7,), (words(1, 2), words(3)))
    assert evm_call_events(harness, None, "g()", returns=()) == ((), (words(4),))
    assert harness.sent[0][1]["extra_args"] == (words(5),)


def test_expectation_lines_of_a_test_file():
    source = """contract C {}
// ====
// compileViaYul: true
// ----
// setUp() ->
// f() -> 22, 0x16, true, false
// g(bytes): 0x20, 3, "abc" -> 3, left(0x6162), hex"4200ef", -1
// gas irOptimized: 12345
// h((uint256,bytes)[]): 1 -> FAILURE, hex"4e487b71", 0x11
// k() -> FAILURE
"""
    assert expectation_lines(source) == [
        ("setUp()", (), ()),
        ("f()", (), (22, 22, 1, 0)),
        ("g(bytes)", (32, 3, "abc"), (3, rpad(bytes.fromhex("6162")), bytes.fromhex("4200ef"), -1)),
        ("h((uint256,bytes)[])", (1,), None),
        ("k()", (), None),
    ]
    assert expectation_lines("contract C {}\n") == []


@pytest.mark.parametrize("line", [
    "// f(), 1 ether -> 1",            # a payment
    "// ~ emit E(uint256): 1",          # an event
    "// library: L",                    # a library to deploy
    "// f() -> one",                    # not a value
    "// balance -> 3",                  # not a call
])
def test_an_expectation_line_of_another_kind_is_refused(line):
    with pytest.raises(ValueError):
        expectation_lines("contract C {}\n// ----\n" + line + "\n")
