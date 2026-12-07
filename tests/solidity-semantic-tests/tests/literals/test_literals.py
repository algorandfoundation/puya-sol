"""Tests for the literals category."""

from framework import as_int
from framework.revert import Panic


def test_denominations(harness):
    app = harness.compile_and_deploy("literals/contracts/denominations.sol")
    # f() -> 1000000001000000001
    assert as_int(harness.call(app, "f()").abi_return) == 1000000001000000001

def test_denominations_in_array_sizes(harness):
    app = harness.compile_and_deploy("literals/contracts/denominations_in_array_sizes.sol")
    # lengths() -> 2, 2000000000, 2000000000000000000, 2, 120, 7200, 172800, 1209600
    r = harness.call(app, "lengths()")
    assert tuple(as_int(x) for x in r.abi_return) == (
        2, 2000000000, 2000000000000000000, 2, 120, 7200, 172800, 1209600)

def test_escape(harness):
    app = harness.compile_and_deploy("literals/contracts/escape.sol")
    # f() returns (length, b[0], b[1]) for "\\\\" (2-byte string with 2 backslashes).
    r = harness.call(app, "f()")
    assert as_int(r.abi_return[0]) == 2
    assert bytes(r.abi_return[1]) == b"\\"
    assert bytes(r.abi_return[2]) == b"\\"

def test_ether(harness):
    app = harness.compile_and_deploy("literals/contracts/ether.sol")
    # f() -> 1000000000000000000
    assert as_int(harness.call(app, "f()").abi_return) == 1000000000000000000

def test_fractional_denominations(harness):
    app = harness.compile_and_deploy("literals/contracts/fractional_denominations.sol")
    # g() -> 1500000000
    assert as_int(harness.call(app, "g()").abi_return) == 1500000000
    # e() -> 1500000000000000000
    assert as_int(harness.call(app, "e()").abi_return) == 1500000000000000000
    # m() -> 90
    assert as_int(harness.call(app, "m()").abi_return) == 90
    # h() -> 5400
    assert as_int(harness.call(app, "h()").abi_return) == 5400
    # d() -> 129600
    assert as_int(harness.call(app, "d()").abi_return) == 129600
    # w() -> 907200
    assert as_int(harness.call(app, "w()").abi_return) == 907200

def test_gwei(harness):
    app = harness.compile_and_deploy("literals/contracts/gwei.sol")
    # f() -> 1000000000
    assert as_int(harness.call(app, "f()").abi_return) == 1000000000

def test_hex_string_with_non_printable_characters(harness):
    app = harness.compile_and_deploy("literals/contracts/hex_string_with_non_printable_characters.sol")
    # f() -> 0x000102030405060708090a0b0c0d0e0f101112131415161718191a1b1c1d1e1f
    r = harness.call(app, "f()")
    assert as_int(r.abi_return) == 1780731860627700044960722568376592200742329637303199754547598369979440671

def test_hex_string_with_underscore(harness):
    app = harness.compile_and_deploy("literals/contracts/hex_string_with_underscore.sol")
    # f() -> 32, 5, left(0x123456789A)
    r = harness.call(app, "f()")
    assert bytes(r.abi_return) == bytes.fromhex("123456789a")

def test_scientific_notation(harness):
    app = harness.compile_and_deploy("literals/contracts/scientific_notation.sol")
    # f() -> 20000000000
    assert as_int(harness.call(app, "f()").abi_return) == 20000000000
    # g() -> 2
    assert as_int(harness.call(app, "g()").abi_return) == 2
    # h() -> 25
    assert as_int(harness.call(app, "h()").abi_return) == 25
    # i() -> -20000000000
    r = harness.call(app, "i()")
    assert as_int(r.abi_return) in (-20000000000, 115792089237316195423570985008687907853269984665640564039457584007893129639936)
    # j() -> -2
    r = harness.call(app, "j()")
    assert as_int(r.abi_return) in (-2, 115792089237316195423570985008687907853269984665640564039457584007913129639934)
    # k() -> -25
    r = harness.call(app, "k()")
    assert as_int(r.abi_return) in (-25, 115792089237316195423570985008687907853269984665640564039457584007913129639911)

def test_ternary_operator_with_literal_types_overflow(harness):
    app = harness.compile_and_deploy("literals/contracts/ternary_operator_with_literal_types_overflow.sol")
    # g() -> FAILURE, hex"4e487b71", 0x11
    harness.call(app, "g()", expect_revert=Panic(0x11))
    # h() -> FAILURE, hex"4e487b71", 0x11
    harness.call(app, "h()", expect_revert=Panic(0x11))

def test_wei(harness):
    app = harness.compile_and_deploy("literals/contracts/wei.sol")
    # f() -> 1
    assert as_int(harness.call(app, "f()").abi_return) == 1
