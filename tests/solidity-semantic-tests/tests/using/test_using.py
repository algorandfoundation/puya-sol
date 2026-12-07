"""Tests for the using category."""
import pytest

from framework import as_int
from framework.call import UnexpectedRevert


def test_calldata_memory_copy(harness):
    app = harness.compile_and_deploy("using/contracts/calldata_memory_copy.sol")
    assert as_int(harness.call(app, "f(uint256[])", [1, 2, 8]).abi_return) == 11

def test_free_function_braces(harness):
    app = harness.compile_and_deploy("using/contracts/free_function_braces.sol")
    # f(uint256): 10 -> 10
    assert as_int(harness.call(app, "f(uint256)", 10).abi_return) == 10
    # g(uint256): 10 -> 0
    assert as_int(harness.call(app, "g(uint256)", 10).abi_return) == 0
    # f(uint256): 256 -> 0x0100
    assert as_int(harness.call(app, "f(uint256)", 256).abi_return) == 256
    # g(uint256): 256 -> 0
    assert as_int(harness.call(app, "g(uint256)", 256).abi_return) == 0

def test_free_function_multi(harness):
    app = harness.compile_and_deploy("using/contracts/free_function_multi.sol")
    # f(uint256): 10 -> 10
    assert as_int(harness.call(app, "f(uint256)", 10).abi_return) == 10
    # g(uint256): 10 -> 0
    assert as_int(harness.call(app, "g(uint256)", 10).abi_return) == 0
    # f(uint256): 256 -> 0x0100
    assert as_int(harness.call(app, "f(uint256)", 256).abi_return) == 256
    # g(uint256): 256 -> 0
    assert as_int(harness.call(app, "g(uint256)", 256).abi_return) == 0

def test_free_functions_individual(harness):
    app = harness.compile_and_deploy("using/contracts/free_functions_individual.sol")
    # f(uint256): 10 -> 10
    assert as_int(harness.call(app, "f(uint256)", 10).abi_return) == 10
    # g(uint256): 10 -> 0
    assert as_int(harness.call(app, "g(uint256)", 10).abi_return) == 0
    # f(uint256): 256 -> 0x0100
    assert as_int(harness.call(app, "f(uint256)", 256).abi_return) == 256
    # g(uint256): 256 -> 0
    assert as_int(harness.call(app, "g(uint256)", 256).abi_return) == 0

def test_imported_functions(harness):
    app = harness.compile_and_deploy("using/contracts/imported_functions.sol")
    # f(uint256): 5 -> 12
    assert as_int(harness.call(app, "f(uint256)", 5).abi_return) == 12
    # f(uint256): 10 -> 0x16
    assert as_int(harness.call(app, "f(uint256)", 10).abi_return) == 22

def test_library_functions_inside_contract(harness):
    app = harness.compile_and_deploy("using/contracts/library_functions_inside_contract.sol")
    # f() -> 1
    assert as_int(harness.call(app, "f()").abi_return) == 1
    # g() -> 2
    assert as_int(harness.call(app, "g()").abi_return) == 2
    # h() -> 3
    assert as_int(harness.call(app, "h()").abi_return) == 3

@pytest.mark.xfail(strict=True, reason="EVM_DIVERGENCE: a call through an interface value holding `this` "
                   "aborts (\"attempt to self-call\"); documented, not emulated (user decision 2026-10-17)", raises=UnexpectedRevert)
def test_library_on_interface(harness):
    app = harness.compile_and_deploy('using/contracts/library_on_interface.sol')
    assert as_int(harness.call(app, 'x()').abi_return) == 7

def test_library_through_module(harness):
    app = harness.compile_and_deploy("using/contracts/library_through_module.sol")
    # f(uint256): 5 -> 5
    assert as_int(harness.call(app, "f(uint256)", 5).abi_return) == 5
    # f(uint256): 10 -> 10
    assert as_int(harness.call(app, "f(uint256)", 10).abi_return) == 10
    # g(uint256): 5 -> 1
    assert as_int(harness.call(app, "g(uint256)", 5).abi_return) == 1
    # g(uint256): 10 -> 1
    assert as_int(harness.call(app, "g(uint256)", 10).abi_return) == 1

def test_module_renamed(harness):
    app = harness.compile_and_deploy("using/contracts/module_renamed.sol")
    # test(uint256,uint256): 1, 1 -> 9, 3
    r = harness.call(app, "test(uint256,uint256)", 1, 1)
    assert tuple(as_int(x) for x in r.abi_return) == (9, 3)

def test_private_library_function(harness):
    app = harness.compile_and_deploy('using/contracts/private_library_function.sol')
    assert as_int(harness.call(app, 'f()').abi_return) == 2

def test_recursive_import(harness):
    app = harness.compile_and_deploy('using/contracts/recursive_import.sol')
    assert as_int(harness.call(app, 'f()').abi_return) == 11

def test_using_global_all_the_types(harness):
    app = harness.compile_and_deploy("using/contracts/using_global_all_the_types.sol")
    # f() -> 1, 7, 9
    r = harness.call(app, "f()")
    assert tuple(as_int(x) for x in r.abi_return) == (1, 7, 9)

def test_using_global_for_global(harness):
    app = harness.compile_and_deploy("using/contracts/using_global_for_global.sol")
    # f(uint256): 100 -> 111
    assert as_int(harness.call(app, "f(uint256)", 100).abi_return) == 111

def test_using_global_invisible(harness):
    app = harness.compile_and_deploy("using/contracts/using_global_invisible.sol")
    # test() -> 3
    assert as_int(harness.call(app, "test()").abi_return) == 3

def test_using_global_library(harness):
    app = harness.compile_and_deploy("using/contracts/using_global_library.sol")
    # f() -> 2, 1
    r = harness.call(app, "f()")
    assert tuple(as_int(x) for x in r.abi_return) == (2, 1)
