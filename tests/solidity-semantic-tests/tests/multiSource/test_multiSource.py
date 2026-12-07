"""Tests for the multiSource category."""

from framework import as_int


def test_circular_import(harness):
    app = harness.compile_and_deploy("multiSource/contracts/circular_import.sol")
    # foo() -> 1
    assert as_int(harness.call(app, "foo()").abi_return) == 1

def test_circular_import_2(harness):
    app = harness.compile_and_deploy("multiSource/contracts/circular_import_2.sol")
    # foo() -> 992
    assert as_int(harness.call(app, "foo()").abi_return) == 992

def test_circular_reimport(harness):
    app = harness.compile_and_deploy("multiSource/contracts/circular_reimport.sol")
    # foo() -> 0x60
    assert as_int(harness.call(app, "foo()").abi_return) == 96

def test_circular_reimport_2(harness):
    app = harness.compile_and_deploy("multiSource/contracts/circular_reimport_2.sol")
    # foo() -> 0x2324
    assert as_int(harness.call(app, "foo()").abi_return) == 8996

def test_free_different_interger_types(harness):
    app = harness.compile_and_deploy("multiSource/contracts/free_different_interger_types.sol")
    # foo() -> 24, true
    r = harness.call(app, "foo()")
    assert tuple(r.abi_return) == (24, True)

def test_free_function_resolution_base_contract(harness):
    app = harness.compile_and_deploy("multiSource/contracts/free_function_resolution_base_contract.sol")
    # h() -> 1337
    assert as_int(harness.call(app, "h()").abi_return) == 1337

def test_free_function_resolution_override_virtual(harness):
    app = harness.compile_and_deploy("multiSource/contracts/free_function_resolution_override_virtual.sol")
    # g() -> 1337
    assert as_int(harness.call(app, "g()").abi_return) == 1337

def test_free_function_resolution_override_virtual_super(harness):
    app = harness.compile_and_deploy("multiSource/contracts/free_function_resolution_override_virtual_super.sol")
    # g() -> 1337
    assert as_int(harness.call(app, "g()").abi_return) == 1337

def test_free_function_resolution_override_virtual_transitive(harness):
    app = harness.compile_and_deploy("multiSource/contracts/free_function_resolution_override_virtual_transitive.sol")
    # g() -> 1339
    assert as_int(harness.call(app, "g()").abi_return) == 1339

def test_free_function_transitive_import(harness):
    app = harness.compile_and_deploy("multiSource/contracts/free_function_transitive_import.sol")
    # i() -> 1337
    assert as_int(harness.call(app, "i()").abi_return) == 1337

def test_import_(harness):
    app = harness.compile_and_deploy("multiSource/contracts/import.sol")
    # f(uint256): 1337 -> 1337
    assert as_int(harness.call(app, "f(uint256)", 1337).abi_return) == 1337
    # g(uint256): 1337 -> 1338
    assert as_int(harness.call(app, "g(uint256)", 1337).abi_return) == 1338

def test_import_overloaded_function(harness):
    app = harness.compile_and_deploy("multiSource/contracts/import_overloaded_function.sol")
    # f() -> 1, 2
    r = harness.call(app, "f()")
    assert tuple(as_int(x) for x in r.abi_return) == (1, 2)

def test_imported_free_function_via_alias(harness):
    app = harness.compile_and_deploy("multiSource/contracts/imported_free_function_via_alias.sol")
    # g() -> 61337
    assert as_int(harness.call(app, "g()").abi_return) == 61337

def test_imported_free_function_via_alias_direct_call(harness):
    app = harness.compile_and_deploy("multiSource/contracts/imported_free_function_via_alias_direct_call.sol")
    # h() -> 61337
    assert as_int(harness.call(app, "h()").abi_return) == 61337

def test_reimport_imported_function(harness):
    app = harness.compile_and_deploy("multiSource/contracts/reimport_imported_function.sol")
    # foo() -> 1337
    assert as_int(harness.call(app, "foo()").abi_return) == 1337
