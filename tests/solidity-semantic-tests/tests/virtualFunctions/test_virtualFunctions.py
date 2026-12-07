"""Tests for the virtualFunctions category."""

from framework import as_int


def test_internal_virtual_function_calls(harness):
    app = harness.compile_and_deploy("virtualFunctions/contracts/internal_virtual_function_calls.sol")
    # f() -> 2
    assert as_int(harness.call(app, "f()").abi_return) == 2

def test_internal_virtual_function_calls_through_dispatch(harness):
    app = harness.compile_and_deploy("virtualFunctions/contracts/internal_virtual_function_calls_through_dispatch.sol")
    # h() -> 2
    assert as_int(harness.call(app, "h()").abi_return) == 2

def test_virtual_function_calls(harness):
    app = harness.compile_and_deploy("virtualFunctions/contracts/virtual_function_calls.sol")
    # g() -> 2
    assert as_int(harness.call(app, "g()").abi_return) == 2
    # f() -> 2
    assert as_int(harness.call(app, "f()").abi_return) == 2

def test_virtual_function_usage_in_constructor_arguments(harness):
    app = harness.compile_and_deploy("virtualFunctions/contracts/virtual_function_usage_in_constructor_arguments.sol")
    # getA() -> 2
    assert as_int(harness.call(app, "getA()").abi_return) == 2

def test_virtual_override_changing_mutability_internal(harness):
    app = harness.compile_and_deploy("virtualFunctions/contracts/virtual_override_changing_mutability_internal.sol")
    # run() ->
    harness.call(app, "run()")
    # (void return — call succeeding is the assertion)

def test_virtual_override_changing_mutability_public(harness):
    app = harness.compile_and_deploy("virtualFunctions/contracts/virtual_override_changing_mutability_public.sol")
    # run() ->
    harness.call(app, "run()")
    # (void return — call succeeding is the assertion)
