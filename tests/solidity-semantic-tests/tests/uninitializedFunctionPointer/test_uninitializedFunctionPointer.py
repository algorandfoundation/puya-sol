"""Tests for the uninitializedFunctionPointer category."""
import pytest

from framework import as_int
from framework.revert import Panic
from framework.call import UnexpectedRevert


def test_invalidInConstructor(harness):
    app = harness.compile_and_deploy("uninitializedFunctionPointer/contracts/invalidInConstructor.sol")
    # f() -> FAILURE, hex"4e487b71", 0x51
    harness.call(app, "f()", expect_revert=Panic(0x51))

def test_invalidStoredInConstructor(harness):
    app = harness.compile_and_deploy("uninitializedFunctionPointer/contracts/invalidStoredInConstructor.sol")
    # f() -> FAILURE, hex"4e487b71", 0x51
    harness.call(app, "f()", expect_revert=Panic(0x51))

def test_store2(harness):
    app = harness.compile_and_deploy("uninitializedFunctionPointer/contracts/store2.sol")
    # run() -> FAILURE, hex"4e487b71", 0x51
    harness.call(app, "run()", expect_revert=Panic(0x51))

def test_storeInConstructor(harness):
    app = harness.compile_and_deploy("uninitializedFunctionPointer/contracts/storeInConstructor.sol")
    # f() -> FAILURE, hex"4e487b71", 0x51
    harness.call(app, "f()", expect_revert=Panic(0x51))
    # f() -> FAILURE, hex"4e487b71", 0x51
    harness.call(app, "f()", expect_revert=Panic(0x51))

@pytest.mark.xfail(reason="ACCEPTED LIMIT (legacy-codegen artifact; fixture is compileViaYul:false-only): asserts the LEGACY EVM codegen's NONZERO panic-tag value for an uninitialized internal function pointer. Our uninitialized internal fn ptrs are zero — matching solc's viaIR semantics, under which solc itself does not run this fixture.", strict=True, raises=UnexpectedRevert)
def test_uninitialized_internal_storage_function_legacy(harness):
    app = harness.compile_and_deploy('uninitializedFunctionPointer/contracts/uninitialized_internal_storage_function_legacy.sol')
    r = harness.call(app, 'f()')
    assert r.abi_return is True

def test_uninitialized_internal_storage_function_via_yul(harness):
    app = harness.compile_and_deploy("uninitializedFunctionPointer/contracts/uninitialized_internal_storage_function_via_yul.sol", via_yul_behavior=True)
    # f() -> true
    r = harness.call(app, "f()")
    assert bool(as_int(r.abi_return)) is True
