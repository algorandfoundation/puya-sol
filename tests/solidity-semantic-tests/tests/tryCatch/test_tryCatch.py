"""Tests for the tryCatch category.

By design (docs/src/content/docs/evm/, try/catch): a catch clause is unreachable on AVM — a failing
inner call aborts the whole transaction. Success paths are asserted as on EVM; a call that
takes a catch clause on EVM is asserted to revert here.
"""
import hashlib

import pytest

from framework import as_int, as_bytes
from framework.revert import Check, ErrorString, Panic, RawRevert
from framework.call import UnexpectedRevert

CATCH_UNREACHABLE = ("by design (docs/src/content/docs/evm/, try/catch): each value-returning call takes a catch clause, which is "
                     "unreachable on AVM — the failing inner call aborts the whole transaction")


def _catch_reverts(harness, app, sig, *args, reason):
    """A call whose EVM result comes from a catch clause aborts on AVM (by design), with the callee's `reason`."""
    assert harness.call(app, sig, *args, expect_revert=reason).reverted


def test_assert_(harness):
    app = harness.compile_and_deploy("tryCatch/contracts/assert.sol")
    assert as_int(harness.call(app, "f(bool)", True).abi_return) == 1
    _catch_reverts(harness, app, "f(bool)", False, reason=Panic(0x01))  # EVM: 2

def test_assert_pre_byzantium(harness):
    app = harness.compile_and_deploy("tryCatch/contracts/assert_pre_byzantium.sol", evm_version='spuriousDragon')
    assert as_int(harness.call(app, "f(bool)", True).abi_return) == 1
    _catch_reverts(harness, app, "f(bool)", False, reason=Panic(0x01))  # EVM: 2

def test_create(harness):
    app = harness.compile_and_deploy("tryCatch/contracts/create.sol")
    _catch_reverts(harness, app, "f()", reason=ErrorString('test message.'))  # EVM: false, "test message."
    created, txt = harness.call(app, "g()").abi_return
    assert (created, txt) == (True, "success")

@pytest.mark.xfail(strict=True, reason=CATCH_UNREACHABLE, raises=UnexpectedRevert)
def test_invalid_error_encoding(harness):
    app = harness.compile_and_deploy("tryCatch/contracts/invalid_error_encoding.sol")
    for sig, expected in (("f1()", 2), ("f1a()", 2), ("f1c()", 2), ("f2()", 2), ("f2a()", 2), ("f2c()", 1),
                          ("f3()", 2), ("f3a()", 2), ("f3c()", 1), ("f4()", 1), ("f4a()", 1), ("f4b()", 1),
                          ("f4c()", 1)):
        assert as_int(harness.call(app, sig).abi_return) == expected
    # solc's payloads, which the program reverts with too
    word = lambda n: n.to_bytes(32, "big")
    for sig, data in (("f1b()", bytes.fromhex("12345678") + word(0) + word(0) + bytes(32)),
                      ("f2b()", bytes.fromhex("08c379a0") + word(0x100) + word(0) + bytes(32)),
                      ("f3b()", bytes.fromhex("08c379a0") + word(0x20) + word(48) + bytes(32))):
        harness.call(app, sig, expect_revert=RawRevert(data))

def test_lowLevel(harness):
    app = harness.compile_and_deploy("tryCatch/contracts/lowLevel.sol")
    x, y, txt = harness.call(app, "f(bool)", True).abi_return
    assert (as_int(x), as_int(y), as_bytes(txt)) == (1, 2, b"")
    _catch_reverts(harness, app, "f(bool)", False, reason=ErrorString('message'))  # EVM: 0, 0, Error("message") payload

@pytest.mark.xfail(strict=True, reason=CATCH_UNREACHABLE, raises=UnexpectedRevert)
def test_malformed_error(harness):
    app = harness.compile_and_deploy("tryCatch/contracts/malformed_error.sol")
    for sig in ("a()", "b()", "b2()"):
        assert as_int(harness.call(app, sig).abi_return) == 0
    assert tuple(as_int(x) for x in harness.call(app, "b3()").abi_return) == (32, 0)
    assert harness.call(app, "c()").abi_return == 'abcdefg'
    assert harness.call(app, "d()").abi_return == 'abcdefg'

@pytest.mark.xfail(strict=True, reason=CATCH_UNREACHABLE, raises=UnexpectedRevert)
def test_malformed_panic(harness):
    app = harness.compile_and_deploy("tryCatch/contracts/malformed_panic.sol")
    for sig, expected in (("a()", 0), ("b()", 0), ("c()", 0x43), ("d()", 0x43)):
        assert as_int(harness.call(app, sig).abi_return) == expected

@pytest.mark.xfail(strict=True, reason=CATCH_UNREACHABLE, raises=UnexpectedRevert)
def test_malformed_panic_2(harness):
    app = harness.compile_and_deploy("tryCatch/contracts/malformed_panic_2.sol")
    assert harness.call(app, "a()", expect_revert=Check('revert')).reverted
    assert harness.call(app, "b()", expect_revert=Check('revert')).reverted
    assert as_int(harness.call(app, "c()").abi_return) == 0x43
    assert as_int(harness.call(app, "d()").abi_return) == 0x43

@pytest.mark.xfail(strict=True, reason=CATCH_UNREACHABLE, raises=UnexpectedRevert)
def test_malformed_panic_3(harness):
    app = harness.compile_and_deploy("tryCatch/contracts/malformed_panic_3.sol")
    assert harness.call(app, "a()", expect_revert=Check('revert')).reverted
    assert harness.call(app, "b()", expect_revert=Check('revert')).reverted
    assert as_int(harness.call(app, "c()").abi_return) == 0x43
    assert as_int(harness.call(app, "d()").abi_return) == 0x43

@pytest.mark.xfail(strict=True, reason=CATCH_UNREACHABLE, raises=UnexpectedRevert)
def test_malformed_panic_4(harness):
    app = harness.compile_and_deploy("tryCatch/contracts/malformed_panic_4.sol")
    for sig, expected in (("a()", 0), ("b()", 0), ("c()", 0x43)):
        assert as_int(harness.call(app, sig).abi_return) == expected

def test_nested(harness):
    app = harness.compile_and_deploy("tryCatch/contracts/nested.sol")
    x, y, txt = harness.call(app, "f(bool,bool)", True, True).abi_return
    assert (as_int(x), as_int(y), as_bytes(txt)) == (1, 2, b"success")
    for cond1, cond2 in ((True, False), (False, True), (False, False)):
        _catch_reverts(harness, app, "f(bool,bool)", cond1, cond2, reason=ErrorString('failure'))  # EVM: 12 / 99, "failure"

def test_panic(harness):
    app = harness.compile_and_deploy("tryCatch/contracts/panic.sol")
    r = harness.call(app, "onlyPanic(bool,uint256,uint256)", True, 7, 6)
    assert tuple(as_int(x) for x in r.abi_return) == (1, 0)
    _catch_reverts(harness, app, "onlyPanic(bool,uint256,uint256)", True, 6, 7, reason=Panic(0x11))  # EVM: 0, 0x11
    # No matching catch clause: the Error is re-thrown, on EVM too.
    _catch_reverts(harness, app, "onlyPanic(bool,uint256,uint256)", False, 7, 6, reason=ErrorString('failure'))
    _catch_reverts(harness, app, "onlyPanic(bool,uint256,uint256)", False, 6, 7, reason=ErrorString('failure'))
    r, code, msg = harness.call(app, "panicAndError(bool,uint256,uint256)", True, 7, 6).abi_return
    assert (as_int(r), as_int(code), msg) == (1, 0, "")
    _catch_reverts(harness, app, "panicAndError(bool,uint256,uint256)", True, 6, 7, reason=Panic(0x11))  # EVM: 0, 0x11, ""
    _catch_reverts(harness, app, "panicAndError(bool,uint256,uint256)", False, 7, 6, reason=ErrorString('failure'))  # EVM: 0, 0, "failure"
    _catch_reverts(harness, app, "panicAndError(bool,uint256,uint256)", False, 6, 7, reason=ErrorString('failure'))  # EVM: 0, 0, "failure"

def test_require(harness):
    app = harness.compile_and_deploy("tryCatch/contracts/require.sol")
    assert as_int(harness.call(app, "f(bool)", True).abi_return) == 1
    _catch_reverts(harness, app, "f(bool)", False, reason=RawRevert(b""))  # EVM: 2

def test_require_pre_byzantium(harness):
    app = harness.compile_and_deploy("tryCatch/contracts/require_pre_byzantium.sol", evm_version='spuriousDragon')
    assert as_int(harness.call(app, "f(bool)", True).abi_return) == 1
    _catch_reverts(harness, app, "f(bool)", False, reason=RawRevert(b""))  # EVM: 2

def test_return_function(harness):
    app = harness.compile_and_deploy("tryCatch/contracts/return_function.sol")
    # EVM: 0x1, 0x1234946644cd0000000000000000, 9. The external function pointer is
    # address 0x1234 (application 0x1234) ++ the ARC4 selector of fun() (docs/src/content/docs/evm/).
    selector = hashlib.new("sha512_256", b"fun()void").digest()[:4]
    pointer = (0x1234 << 32) | int.from_bytes(selector, "big")
    assert tuple(as_int(x) for x in harness.call(app, "f()").abi_return) == (1, pointer, 9)

def test_simple(harness):
    app = harness.compile_and_deploy("tryCatch/contracts/simple.sol")
    assert tuple(as_int(x) for x in harness.call(app, "f(bool)", True).abi_return) == (1, 2)
    _catch_reverts(harness, app, "f(bool)", False, reason=RawRevert(b""))  # EVM: 9, 10

def test_simple_notuple(harness):
    app = harness.compile_and_deploy("tryCatch/contracts/simple_notuple.sol")
    assert as_int(harness.call(app, "f(bool)", True).abi_return) == 13
    _catch_reverts(harness, app, "f(bool)", False, reason=RawRevert(b""))  # EVM: 9

def test_structured(harness):
    app = harness.compile_and_deploy("tryCatch/contracts/structured.sol")
    x, y, txt = harness.call(app, "f(bool)", True).abi_return
    assert (as_int(x), as_int(y), txt) == (1, 2, "success")
    _catch_reverts(harness, app, "f(bool)", False, reason=ErrorString('message'))  # EVM: 0, 0, "message"

def test_structuredAndLowLevel(harness):
    app = harness.compile_and_deploy("tryCatch/contracts/structuredAndLowLevel.sol")
    x, y, txt = harness.call(app, "f(bool)", True).abi_return
    assert (as_int(x), as_int(y), as_bytes(txt)) == (1, 2, b"success")
    _catch_reverts(harness, app, "f(bool)", False, reason=ErrorString('message longer than 32 bytes 32 bytes 32 bytes 32 bytes 32 bytes 32 bytes 32 bytes'))  # EVM: 99, 0, the 82-byte message

def test_try_catch_library_call(harness):
    app = harness.compile_and_deploy("tryCatch/contracts/try_catch_library_call.sol")
    for sig, expected in (("f(bool)", 8), ("g(bool)", 9)):
        x, message = harness.call(app, sig, True).abi_return
        assert (as_int(x), message) == (expected, "")
        _catch_reverts(harness, app, sig, False, reason=ErrorString('failure'))  # EVM: 18 / 19, "failure"
