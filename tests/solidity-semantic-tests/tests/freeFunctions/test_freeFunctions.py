"""Tests for the freeFunctions category."""
import pytest

from framework import as_int
from framework.compile import CompileError


def test_easy(harness):
    app = harness.compile_and_deploy("freeFunctions/contracts/easy.sol")
    # f(uint256): 7 -> 9
    assert as_int(harness.call(app, "f(uint256)", 7).abi_return) == 9

def test_free_namesake_contract_function(harness):
    # f() -> FAILURE on EVM: C.f calls itself before doing anything (unconditional
    # infinite recursion). Puya cannot encode a callsub to its own first instruction
    # ("jump 'callsub' to start of same instruction cannot be encoded").
    with pytest.raises(CompileError, match="puya exited"):
        harness.compile_and_deploy("freeFunctions/contracts/free_namesake_contract_function.sol")

def test_free_runtimecode(harness):
    # By design, a compile error: type(C).runtimeCode: EVM bytecode does not describe the AVM application.
    with pytest.raises(CompileError, match=r"type\(C\)\.runtimeCode"):
        harness.compile_and_deploy("freeFunctions/contracts/free_runtimecode.sol")

def test_import_(harness):
    app = harness.compile_and_deploy("freeFunctions/contracts/import.sol")
    # f(uint256): 7 -> 7, 8
    r = harness.call(app, "f(uint256)", 7)
    assert tuple(as_int(x) for x in r.abi_return) == (7, 8)

def test_libraries_from_free(harness):
    app = harness.compile_and_deploy("freeFunctions/contracts/libraries_from_free.sol")
    # f() -> 7, 8
    r = harness.call(app, "f()")
    assert tuple(as_int(x) for x in r.abi_return) == (7, 8)

def test_new_operator(harness):
    app = harness.compile_and_deploy("freeFunctions/contracts/new_operator.sol")
    # f() -> 2
    assert as_int(harness.call(app, "f()").abi_return) == 2

def test_overloads(harness):
    app = harness.compile_and_deploy("freeFunctions/contracts/overloads.sol")
    # g() -> 2, 3
    r = harness.call(app, "g()")
    assert tuple(as_int(x) for x in r.abi_return) == (2, 3)

def test_recursion(harness):
    app = harness.compile_and_deploy("freeFunctions/contracts/recursion.sol")
    # g(uint256,uint256): 0, 0 -> 1
    assert as_int(harness.call(app, "g(uint256,uint256)", 0, 0).abi_return) == 1
    # g(uint256,uint256): 0, 1 -> 0x00
    assert as_int(harness.call(app, "g(uint256,uint256)", 0, 1).abi_return) == 0
    # g(uint256,uint256): 1, 0 -> 1
    assert as_int(harness.call(app, "g(uint256,uint256)", 1, 0).abi_return) == 1
    # g(uint256,uint256): 2, 3 -> 8
    assert as_int(harness.call(app, "g(uint256,uint256)", 2, 3).abi_return) == 8
    # g(uint256,uint256): 3, 10 -> 59049
    assert as_int(harness.call(app, "g(uint256,uint256)", 3, 10).abi_return) == 59049
    # g(uint256,uint256): 2, 255 -> -57896044618658097711785492504343953926634992332820282019728792003956564819968
    r = harness.call(app, "g(uint256,uint256)", 2, 255)
    assert as_int(r.abi_return) in (-57896044618658097711785492504343953926634992332820282019728792003956564819968, 57896044618658097711785492504343953926634992332820282019728792003956564819968)

def test_storage_calldata_refs(harness):
    app = harness.compile_and_deploy("freeFunctions/contracts/storage_calldata_refs.sol")
    r = harness.call(app, "f(uint256,uint256[])", 7, [8, 9, 10])
    assert tuple(as_int(x) for x in r.abi_return) == (7, 9)
