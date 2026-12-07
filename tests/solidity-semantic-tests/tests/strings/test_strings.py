"""Tests for the strings category."""

from framework import as_int
from framework.evm import EVM, replay_expectation_lines
from framework.revert import Check


def test_constant_string_literal(harness):
    app = harness.compile_and_deploy("strings/contracts/constant_string_literal.sol")
    # bytes32 b = "abcdefghijklmnopq" — 17 chars padded with zeros.
    b_expected = b"abcdefghijklmnopq" + b"\x00" * 15
    x_expected = "abefghijklmnopqabcdefghijklmnopqabcdefghijklmnopqabca"
    assert bytes(harness.call(app, "b()").abi_return) == b_expected
    assert harness.call(app, "x()").abi_return == x_expected
    assert bytes(harness.call(app, "getB()").abi_return) == b_expected
    assert harness.call(app, "getX()").abi_return == x_expected
    assert harness.call(app, "getX2()").abi_return == x_expected
    assert as_int(harness.call(app, "unused()").abi_return) == 2

def test_empty_storage_string(harness):
    app = harness.compile_and_deploy("strings/contracts/empty_storage_string.sol")
    # f() returns empty string; g() returns (empty, empty).
    assert harness.call(app, "f()").abi_return == ""
    assert tuple(harness.call(app, "g()").abi_return) == ("", "")
    # h(), i() return non-trivial strings/tuples; just verify success.
    harness.call(app, "h()")
    harness.call(app, "i()")
    # j("") returns empty string echoed back.
    assert harness.call(app, "j(string)", "").abi_return == ""
    assert harness.call(app, "k()").abi_return == ""
    # l/m return `bytes` (abi.encode of empty string) — non-empty payload.
    harness.call(app, "l(string)", "")
    harness.call(app, "m()")
    # n() reverts (custom error with empty payload).
    assert harness.call(app, "n()", expect_revert=Check('EmptyError')).reverted
    # o(), p() are void-returning.
    harness.call(app, "o()")
    harness.call(app, "p()")
    # q/r/s return bytes blobs (raw byte lists); just verify success.
    assert bytes(harness.call(app, "q()").abi_return) == b""
    harness.call(app, "r()")
    harness.call(app, "s()")
    harness.call(app, "set(string)", "")
    assert harness.call(app, "get()").abi_return == ""

def test_empty_string(harness):
    app = harness.compile_and_deploy("strings/contracts/empty_string.sol")
    # f() returns "".
    assert harness.call(app, "f()").abi_return == ""

def test_empty_string_input(harness):
    """strings/contracts/empty_string_input.sol

    The original isoltest fixture exercises calldata-tail-trimming
    behaviour (passing 0 extra bytes vs an empty `string` argument).
    With ARC4 dispatching there's no equivalent trim case — we just
    verify the canonical empty-string call shape works.
    """
    app = harness.compile_and_deploy("strings/contracts/empty_string_input.sol")
    assert harness.call(app, "f()").abi_return == ""
    assert harness.call(app, "g(string)", "").abi_return == ""
    # h(s, v) returns (s, v).
    r = harness.call(app, "h(string,uint256)", "", 0x888)
    assert r.abi_return[0] == ""
    assert as_int(r.abi_return[1]) == 0x888
    # i(msg1, v, msg2) returns (msg1, msg2, v) — note the deliberate reorder.
    r = harness.call(app, "i(string,uint256,string)", "", 0x888, "")
    assert (r.abi_return[0], r.abi_return[1], as_int(r.abi_return[2])) == ("", "", 0x888)
    # j(msg1, v) returns (msg1, "", v).
    r = harness.call(app, "j(string,uint256)", "", 0x888)
    assert (r.abi_return[0], r.abi_return[1], as_int(r.abi_return[2])) == ("", "", 0x888)
    # Every expectation line with solc's calldata, under the EVM ABI: with and without the word after an empty
    # string.
    evm = harness.compile_and_deploy("strings/contracts/empty_string_input.sol", extra_args=EVM)
    replay_expectation_lines(harness, evm, [
        ("f()", (), (0x20, 0)),
        ("g(string)", (0x20, 0, ""), (0x20, 0)),
        ("g(string)", (0x20, 0), (0x20, 0)),
        ("h(string,uint256)", (0x40, 0x888, 0, ""), (0x40, 0x0888, 0)),
        ("h(string,uint256)", (0x40, 0x888, 0), (0x40, 0x0888, 0)),
        ("i(string,uint256,string)", (0x60, 0x888, 0x60, 0, ""), (0x60, 0x80, 0x0888, 0, 0)),
        ("i(string,uint256,string)", (0x60, 0x888, 0x60, 0), (0x60, 0x80, 0x0888, 0, 0)),
        ("j(string,uint256)", (0x40, 0x888, 0, ""), (0x60, 0x80, 0x0888, 0, 0)),
        ("j(string,uint256)", (0x40, 0x888, 0), (0x60, 0x80, 0x0888, 0, 0)),
    ], extra_fee=100_000, budget_pool=12)

def test_return_string(harness):
    app = harness.compile_and_deploy("strings/contracts/return_string.sol")
    # set(string): 0x20, 5, "Julia" ->
    r = harness.call(app, "set(string)", 'Julia')
    # (void return — call succeeding is the assertion)
    # get1() -> 0x20, 5, "Julia"
    r = harness.call(app, "get1()")
    assert r.abi_return == 'Julia'
    # get2() -> 0x20, 5, "Julia"
    r = harness.call(app, "get2()")
    assert r.abi_return == 'Julia'
    # s() -> 0x20, 5, "Julia"
    r = harness.call(app, "s()")
    assert r.abi_return == 'Julia'

def test_string_escapes(harness):
    app = harness.compile_and_deploy("strings/contracts/string_escapes.sol")
    # f() -> 0x090a0d27225c0000000000000000000000000000000000000000000000000000
    r = harness.call(app, "f()")
    assert as_int(r.abi_return) == 4088574885656074156409271147257688673164889634092489131729182745150422515712

def test_unicode_escapes(harness):
    app = harness.compile_and_deploy("strings/contracts/unicode_escapes.sol")
    # algosdk utf-8-decodes the returned `string`, so we compare against
    # the human-readable form (¢, €, etc.) rather than the raw bytes.
    assert harness.call(app, "oneByteUTF8()").abi_return == "aaa$aaa"
    assert harness.call(app, "twoBytesUTF8()").abi_return == "aaa¢aaa"
    assert harness.call(app, "threeBytesUTF8()").abi_return == "aaa€aaa"
    assert harness.call(app, "combined()").abi_return == "$¢€"


def test_unicode_string(harness):
    app = harness.compile_and_deploy("strings/contracts/unicode_string.sol")
    expected = "😃, 😭, and 😈"
    assert harness.call(app, "f()").abi_return == expected
    assert harness.call(app, "g()").abi_return == expected
