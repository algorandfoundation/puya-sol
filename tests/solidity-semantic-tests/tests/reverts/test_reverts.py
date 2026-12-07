"""Tests for the reverts category."""
import pytest

from framework import as_int
from framework.revert import Check, Panic, RawRevert
from framework.call import UnexpectedRevert


def test_assert_require(harness):
    app = harness.compile_and_deploy("reverts/contracts/assert_require.sol")
    # f() -> FAILURE, hex"4e487b71", 0x01
    harness.call(app, "f()", expect_revert=Panic(0x01))
    # g(bool): false -> FAILURE, hex"4e487b71", 0x01
    harness.call(app, "g(bool)", False, expect_revert=Panic(0x01))
    # g(bool): true -> true
    r = harness.call(app, "g(bool)", True)
    assert bool(as_int(r.abi_return)) is True
    # h(bool): false -> FAILURE
    harness.call(app, "h(bool)", False, expect_revert=RawRevert(b""))
    # h(bool): true -> true
    r = harness.call(app, "h(bool)", True)
    assert bool(as_int(r.abi_return)) is True

def test_error_struct(harness):
    app = harness.compile_and_deploy("reverts/contracts/error_struct.sol")
    # f() -> FAILURE, hex"f8a8fd6d"
    harness.call(app, "f()", expect_revert=Check('test'))
    # g(uint256): 7 -> 7
    assert as_int(harness.call(app, "g(uint256)", 7).abi_return) == 7

def test_invalid_enum_as_external_arg(harness):
    app = harness.compile_and_deploy("reverts/contracts/invalid_enum_as_external_arg.sol")
    # test() -> FAILURE, hex"4e487b71", 0x21 # should throw #
    harness.call(app, "test()", expect_revert=Panic(0x21))

def test_invalid_enum_as_external_ret(harness):
    app = harness.compile_and_deploy("reverts/contracts/invalid_enum_as_external_ret.sol")
    # test_return() -> FAILURE, hex"4e487b71", 33 # both should throw #
    harness.call(app, "test_return()", expect_revert=Panic(0x21))
    # test_inline_assignment() -> FAILURE, hex"4e487b71", 33
    harness.call(app, "test_inline_assignment()", expect_revert=Panic(0x21))
    # test_assignment() -> FAILURE, hex"4e487b71", 33
    harness.call(app, "test_assignment()", expect_revert=Panic(0x21))

def test_invalid_enum_compared(harness):
    app = harness.compile_and_deploy("reverts/contracts/invalid_enum_compared.sol")
    # test_eq_ok() -> 1
    assert as_int(harness.call(app, "test_eq_ok()").abi_return) == 1
    # test_eq() -> FAILURE, hex"4e487b71", 33 # both should throw #
    harness.call(app, "test_eq()", expect_revert=Panic(0x21))
    # test_neq() -> FAILURE, hex"4e487b71", 33
    harness.call(app, "test_neq()", expect_revert=Panic(0x21))

def test_invalid_enum_stored(harness):
    app = harness.compile_and_deploy("reverts/contracts/invalid_enum_stored.sol")
    # test_store_ok() -> 1
    assert as_int(harness.call(app, "test_store_ok()").abi_return) == 1
    # x() -> 0
    assert as_int(harness.call(app, "x()").abi_return) == 0
    # test_store() -> FAILURE, hex"4e487b71", 33 # should throw #
    harness.call(app, "test_store()", expect_revert=Panic(0x21))

def test_invalid_instruction(harness):
    app = harness.compile_and_deploy("reverts/contracts/invalid_instruction.sol")
    # f() -> FAILURE
    harness.call(app, "f()", expect_revert=Check('invalid'))

def test_revert(harness):
    app = harness.compile_and_deploy("reverts/contracts/revert.sol")
    # f() -> FAILURE
    harness.call(app, "f()", expect_revert=RawRevert(b""))
    # a() -> 42
    assert as_int(harness.call(app, "a()").abi_return) == 42
    # g() -> FAILURE
    harness.call(app, "g()", expect_revert=RawRevert(b""))
    # a() -> 42
    assert as_int(harness.call(app, "a()").abi_return) == 42

@pytest.mark.xfail(strict=True, reason="by design (docs/src/content/docs/evm/, self-calls): Yul `call` to address() is an "
    "inner call to self, which the AVM rejects, and a failing call cannot return 0 (it aborts the transaction).", raises=UnexpectedRevert)
def test_revert_return_area(harness):
    app = harness.compile_and_deploy('reverts/contracts/revert_return_area.sol')
    r = harness.call(app, 'f()')
    assert tuple(as_int(x) for x in r.abi_return) == (0x00, 0x08c379a000000000000000000000000000000000000000000000000000000000,)

def test_simple_throw(harness):
    app = harness.compile_and_deploy("reverts/contracts/simple_throw.sol")
    # f(uint256): 11 -> 21
    assert as_int(harness.call(app, "f(uint256)", 11).abi_return) == 21
    # f(uint256): 1 -> FAILURE
    harness.call(app, "f(uint256)", 1, expect_revert=RawRevert(b""))
