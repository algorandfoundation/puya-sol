"""Tests for the modifiers category."""

from framework import as_int
from framework.revert import ErrorString


def test_access_through_contract_name(harness):
    app = harness.compile_and_deploy("modifiers/contracts/access_through_contract_name.sol")
    # x() -> 7
    assert as_int(harness.call(app, "x()").abi_return) == 7
    # f() -> 9
    assert as_int(harness.call(app, "f()").abi_return) == 9
    # x() -> 2
    assert as_int(harness.call(app, "x()").abi_return) == 2
    # g() -> 0x0a
    assert as_int(harness.call(app, "g()").abi_return) == 10
    # x() -> 1
    assert as_int(harness.call(app, "x()").abi_return) == 1
    # f() -> 9
    assert as_int(harness.call(app, "f()").abi_return) == 9
    # x() -> 2
    assert as_int(harness.call(app, "x()").abi_return) == 2

def test_access_through_module_name(harness):
    app = harness.compile_and_deploy('modifiers/contracts/access_through_module_name.sol')
    assert as_int(harness.call(app, 'x()').abi_return) == 0x00
    r = harness.call(app, 'f()')
    assert tuple(as_int(x) for x in r.abi_return) == (1, 9,)
    assert as_int(harness.call(app, 'x()').abi_return) == 3
    r = harness.call(app, 'g()')
    assert tuple(as_int(x) for x in r.abi_return) == (1, 0x0a,)
    assert as_int(harness.call(app, 'x()').abi_return) == 4
    r = harness.call(app, 'f()')
    assert tuple(as_int(x) for x in r.abi_return) == (1, 9,)
    assert as_int(harness.call(app, 'x()').abi_return) == 3

def test_break_in_modifier(harness):
    app = harness.compile_and_deploy("modifiers/contracts/break_in_modifier.sol")
    # x() -> 0
    assert as_int(harness.call(app, "x()").abi_return) == 0
    # f() ->
    harness.call(app, "f()")
    # (void return — call succeeding is the assertion)
    # x() -> 2
    assert as_int(harness.call(app, "x()").abi_return) == 2

def test_continue_in_modifier(harness):
    app = harness.compile_and_deploy("modifiers/contracts/continue_in_modifier.sol")
    # x() -> 0
    assert as_int(harness.call(app, "x()").abi_return) == 0
    # f() ->
    harness.call(app, "f()")
    # (void return — call succeeding is the assertion)
    # x() -> 5
    assert as_int(harness.call(app, "x()").abi_return) == 5

def test_evaluation_order(harness):
    app = harness.compile_and_deploy("modifiers/contracts/evaluation_order.sol")
    # query() -> 0x20, 7, 4, 2, 6, 1, 3, 5, 7
    r = harness.call(app, "query()")
    assert [as_int(x) for x in r.abi_return] == [4, 2, 6, 1, 3, 5, 7]

def test_function_modifier(harness):
    app = harness.compile_and_deploy("modifiers/contracts/function_modifier.sol")
    # getOne() -> 0
    assert as_int(harness.call(app, "getOne()").abi_return) == 0
    # getOne(), 1 wei -> 1
    assert as_int(harness.call(app, "getOne()", payment_wei=1).abi_return) == 1

def test_function_modifier_calling_functions_in_creation_context(harness):
    app = harness.compile_and_deploy("modifiers/contracts/function_modifier_calling_functions_in_creation_context.sol")
    # getData() -> 0x4300
    assert as_int(harness.call(app, "getData()").abi_return) == 17152

def test_function_modifier_empty(harness):
    app = harness.compile_and_deploy("modifiers/contracts/function_modifier_empty.sol")
    # f() -> false
    r = harness.call(app, "f()")
    assert bool(as_int(r.abi_return)) is False

def test_function_modifier_for_constructor(harness):
    app = harness.compile_and_deploy("modifiers/contracts/function_modifier_for_constructor.sol")
    # getData() -> 6
    assert as_int(harness.call(app, "getData()").abi_return) == 6

def test_function_modifier_library(harness):
    app = harness.compile_and_deploy("modifiers/contracts/function_modifier_library.sol")
    # f() -> 0x202
    assert as_int(harness.call(app, "f()").abi_return) == 514

def test_function_modifier_library_inheritance(harness):
    app = harness.compile_and_deploy("modifiers/contracts/function_modifier_library_inheritance.sol")
    # f() -> 0x202
    assert as_int(harness.call(app, "f()").abi_return) == 514

def test_function_modifier_local_variables(harness):
    app = harness.compile_and_deploy("modifiers/contracts/function_modifier_local_variables.sol")
    # f(bool): true -> 0
    assert as_int(harness.call(app, "f(bool)", True).abi_return) == 0
    # f(bool): false -> 3
    assert as_int(harness.call(app, "f(bool)", False).abi_return) == 3

def test_function_modifier_loop(harness):
    app = harness.compile_and_deploy("modifiers/contracts/function_modifier_loop.sol")
    # f() -> 10
    assert as_int(harness.call(app, "f()").abi_return) == 10

def test_function_modifier_loop_viair(harness):
    """Solc via-IR passes the same return input to every looped placeholder."""
    app = harness.compile_and_deploy("modifiers/contracts/function_modifier_loop_viair.sol", via_yul_behavior=True)
    # Matches this upstream fixture's f() -> 1 expectation.
    assert as_int(harness.call(app, "f()").abi_return) == 1

def test_function_modifier_multi_invocation(harness):
    app = harness.compile_and_deploy("modifiers/contracts/function_modifier_multi_invocation.sol")
    # f(bool): false -> 1
    assert as_int(harness.call(app, "f(bool)", False).abi_return) == 1
    # f(bool): true -> 2
    assert as_int(harness.call(app, "f(bool)", True).abi_return) == 2

def test_function_modifier_multi_invocation_viair(harness):
    """Solc via-IR captures outputs separately from the next placeholder's inputs."""
    app = harness.compile_and_deploy("modifiers/contracts/function_modifier_multi_invocation_viair.sol", via_yul_behavior=True)
    # f(bool): false -> 1  (only the second `_;` runs)
    assert as_int(harness.call(app, "f(bool)", False).abi_return) == 1
    # f(bool): true -> 1  (both `_;` run with the original return input)
    assert as_int(harness.call(app, "f(bool)", True).abi_return) == 1

def test_function_modifier_multi_with_return(harness):
    app = harness.compile_and_deploy("modifiers/contracts/function_modifier_multi_with_return.sol")
    # f(bool): false -> 1
    assert as_int(harness.call(app, "f(bool)", False).abi_return) == 1
    # f(bool): true -> 2
    assert as_int(harness.call(app, "f(bool)", True).abi_return) == 2

def test_function_modifier_multiple_times(harness):
    app = harness.compile_and_deploy("modifiers/contracts/function_modifier_multiple_times.sol")
    # f(uint256): 3 -> 10
    assert as_int(harness.call(app, "f(uint256)", 3).abi_return) == 10
    # a() -> 10
    assert as_int(harness.call(app, "a()").abi_return) == 10

def test_function_modifier_multiple_times_local_vars(harness):
    app = harness.compile_and_deploy("modifiers/contracts/function_modifier_multiple_times_local_vars.sol")
    # f(uint256): 3 -> 10
    assert as_int(harness.call(app, "f(uint256)", 3).abi_return) == 10
    # a() -> 0
    assert as_int(harness.call(app, "a()").abi_return) == 0

def test_function_modifier_overriding(harness):
    app = harness.compile_and_deploy("modifiers/contracts/function_modifier_overriding.sol")
    # f() -> false
    r = harness.call(app, "f()")
    assert bool(as_int(r.abi_return)) is False

def test_function_modifier_return_reference(harness):
    app = harness.compile_and_deploy("modifiers/contracts/function_modifier_return_reference.sol")
    # f() -> 2, 3
    r = harness.call(app, "f()")
    assert tuple(as_int(x) for x in r.abi_return) == (2, 3)

def test_function_return_parameter(harness):
    app = harness.compile_and_deploy("modifiers/contracts/function_return_parameter.sol")
    # f(uint8): 5 -> 0x00
    assert as_int(harness.call(app, "f(uint8)", 5).abi_return) == 0

def test_function_return_parameter_complex(harness):
    app = harness.compile_and_deploy("modifiers/contracts/function_return_parameter_complex.sol")
    # f() -> 0x10, 0x20, 0x40
    r = harness.call(app, "f()")
    assert tuple(as_int(x) for x in r.abi_return) == (16, 32, 64)
    # x() -> 1
    assert as_int(harness.call(app, "x()").abi_return) == 1
    # shouldFail(uint256): 1 -> FAILURE, hex"08c379a0", 0x20, 13, "a is not zero"
    harness.call(app, "shouldFail(uint256)", 1, expect_revert=ErrorString('a is not zero'))
    # shouldFail(uint256): 0 -> FAILURE, hex"08c379a0", 0x20, 13, "b is not zero"
    harness.call(app, "shouldFail(uint256)", 0, expect_revert=ErrorString('b is not zero'))
    # x() -> 1
    assert as_int(harness.call(app, "x()").abi_return) == 1
    # g() -> 5
    assert as_int(harness.call(app, "g()").abi_return) == 5
    # x() -> 5
    assert as_int(harness.call(app, "x()").abi_return) == 5

def test_modifer_recursive(harness):
    app = harness.compile_and_deploy("modifiers/contracts/modifer_recursive.sol")
    # called() -> 0x00
    assert as_int(harness.call(app, "called()").abi_return) == 0
    # f(uint256): 5 -> 0x0100000000
    assert as_int(harness.call(app, "f(uint256)", 5).abi_return) == 4294967296
    # called() -> 6
    assert as_int(harness.call(app, "called()").abi_return) == 6

def test_modifier_in_constructor_ice(harness):
    app = harness.compile_and_deploy("modifiers/contracts/modifier_in_constructor_ice.sol")
    # constructor-only test — deployment succeeding is the assertion

def test_modifier_init_return(harness):
    app = harness.compile_and_deploy("modifiers/contracts/modifier_init_return.sol")
    # f(uint256): 9 -> 0x00, 0x00, 0x00, 0x00, 0x00
    r = harness.call(app, "f(uint256)", 9)
    assert [as_int(x) for x in r.abi_return] == [0, 0, 0, 0, 0]
    # f(uint256): 10 -> 0x00, 0x00, 3, 0x00, 0x00
    r = harness.call(app, "f(uint256)", 10)
    assert [as_int(x) for x in r.abi_return] == [0, 0, 3, 0, 0]

def test_modifiers_in_construction_context(harness):
    app = harness.compile_and_deploy("modifiers/contracts/modifiers_in_construction_context.sol")
    # constructor-only test — deployment succeeding is the assertion

def test_return_does_not_skip_modifier(harness):
    app = harness.compile_and_deploy("modifiers/contracts/return_does_not_skip_modifier.sol")
    # x() -> 0
    assert as_int(harness.call(app, "x()").abi_return) == 0
    # f() -> 2
    assert as_int(harness.call(app, "f()").abi_return) == 2
    # x() -> 9
    assert as_int(harness.call(app, "x()").abi_return) == 9

def test_return_in_modifier(harness):
    app = harness.compile_and_deploy("modifiers/contracts/return_in_modifier.sol")
    # x() -> 0
    assert as_int(harness.call(app, "x()").abi_return) == 0
    # f() ->
    harness.call(app, "f()")
    # (void return — call succeeding is the assertion)
    # x() -> 4
    assert as_int(harness.call(app, "x()").abi_return) == 4

def test_stacked_return_with_modifiers(harness):
    app = harness.compile_and_deploy('modifiers/contracts/stacked_return_with_modifiers.sol')
    assert as_int(harness.call(app, 'x()').abi_return) == 0
    assert as_int(harness.call(app, 'f()').abi_return) == 42
    assert as_int(harness.call(app, 'x()').abi_return) == 4

def test_transient_state_variable_value_type(harness):
    app = harness.compile_and_deploy("modifiers/contracts/transient_state_variable_value_type.sol")
    # f() -> 100
    assert as_int(harness.call(app, "f()").abi_return) == 100
