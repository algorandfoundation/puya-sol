"""Tests for the deployedCodeExclusion category."""
import pytest

from framework import as_int
from framework.compile import CompileError


def test_bound_function(harness):
    # By design, a compile error: Yul codesize(): no AVM opcode gives the program's byte length.
    with pytest.raises(CompileError, match='`codesize` is not supported'):
        harness.compile_and_deploy("deployedCodeExclusion/contracts/bound_function.sol")

def test_library_function(harness):
    # By design, a compile error: Yul codesize(): no AVM opcode gives the program's byte length.
    with pytest.raises(CompileError, match='`codesize` is not supported'):
        harness.compile_and_deploy("deployedCodeExclusion/contracts/library_function.sol")

def test_library_function_deployed(harness):
    app = harness.compile_and_deploy("deployedCodeExclusion/contracts/library_function_deployed.sol")
    # test() -> true
    r = harness.call(app, "test()")
    assert bool(as_int(r.abi_return)) is True

def test_module_function(harness):
    # By design, a compile error: Yul codesize(): no AVM opcode gives the program's byte length.
    with pytest.raises(CompileError, match='`codesize` is not supported'):
        harness.compile_and_deploy("deployedCodeExclusion/contracts/module_function.sol")

def test_module_function_deployed(harness):
    app = harness.compile_and_deploy("deployedCodeExclusion/contracts/module_function_deployed.sol")
    # test() -> true
    r = harness.call(app, "test()")
    assert bool(as_int(r.abi_return)) is True

def test_static_base_function(harness):
    # By design, a compile error: Yul codesize(): no AVM opcode gives the program's byte length.
    with pytest.raises(CompileError, match='`codesize` is not supported'):
        harness.compile_and_deploy("deployedCodeExclusion/contracts/static_base_function.sol")

def test_static_base_function_deployed(harness):
    app = harness.compile_and_deploy("deployedCodeExclusion/contracts/static_base_function_deployed.sol")
    # test() -> true
    r = harness.call(app, "test()")
    assert bool(as_int(r.abi_return)) is True

def test_subassembly_deduplication(harness):
    # By design, a compile error: type(C).creationCode: EVM bytecode does not describe the AVM application.
    # The source also uses `codesize`; which of the two errors is printed first is not part of the claim.
    with pytest.raises(CompileError) as failure:
        harness.compile_and_deploy('deployedCodeExclusion/contracts/subassembly_deduplication.sol')
    assert "type(C).creationCode" in failure.value.stderr + failure.value.stdout

def test_super_function(harness):
    # By design, a compile error: Yul codesize(): no AVM opcode gives the program's byte length.
    with pytest.raises(CompileError, match='`codesize` is not supported'):
        harness.compile_and_deploy("deployedCodeExclusion/contracts/super_function.sol")

def test_super_function_deployed(harness):
    app = harness.compile_and_deploy("deployedCodeExclusion/contracts/super_function_deployed.sol")
    # test() -> true
    r = harness.call(app, "test()")
    assert bool(as_int(r.abi_return)) is True

def test_virtual_function(harness):
    # By design, a compile error: Yul codesize(): no AVM opcode gives the program's byte length.
    with pytest.raises(CompileError, match='`codesize` is not supported'):
        harness.compile_and_deploy("deployedCodeExclusion/contracts/virtual_function.sol")

def test_virtual_function_deployed(harness):
    app = harness.compile_and_deploy("deployedCodeExclusion/contracts/virtual_function_deployed.sol")
    # test() -> true
    r = harness.call(app, "test()")
    assert bool(as_int(r.abi_return)) is True
