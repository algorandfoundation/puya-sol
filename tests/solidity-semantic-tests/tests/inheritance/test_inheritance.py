"""Tests for the inheritance category."""
import pytest

from framework import as_int
from framework.compile import CompileError
from framework.revert import Panic


def test_access_base_storage(harness):
    app = harness.compile_and_deploy("inheritance/contracts/access_base_storage.sol")
    # setData(uint256,uint256): 1, 2 -> true
    r = harness.call(app, "setData(uint256,uint256)", 1, 2)
    assert bool(as_int(r.abi_return)) is True
    # getViaBase() -> 1
    assert as_int(harness.call(app, "getViaBase()").abi_return) == 1
    # getViaDerived() -> 1, 2
    r = harness.call(app, "getViaDerived()")
    assert tuple(as_int(x) for x in r.abi_return) == (1, 2)

def test_address_overload_resolution(harness):
    # By design, a compile error: new C{salt: ...}(...) (CREATE2): AVM application ids are assigned by the chain.
    with pytest.raises(CompileError, match=r"\(CREATE2\) is not supported"):
        harness.compile_and_deploy("inheritance/contracts/address_overload_resolution.sol")

def test_base_access_to_function_type_variables(harness):
    app = harness.compile_and_deploy("inheritance/contracts/base_access_to_function_type_variables.sol")
    # g() -> 2
    assert as_int(harness.call(app, "g()").abi_return) == 2
    # h() -> FAILURE, hex"4e487b71", 0x51
    harness.call(app, "h()", expect_revert=Panic(0x51))
    # set() ->
    harness.call(app, "set()")
    # (void return — call succeeding is the assertion)
    # h() -> 2
    assert as_int(harness.call(app, "h()").abi_return) == 2

def test_constructor_inheritance_init_order(harness):
    app = harness.compile_and_deploy("inheritance/contracts/constructor_inheritance_init_order.sol", via_yul_behavior=True)
    # y() -> 42
    assert as_int(harness.call(app, "y()").abi_return) == 42

def test_constructor_inheritance_init_order_2(harness):
    app = harness.compile_and_deploy("inheritance/contracts/constructor_inheritance_init_order_2.sol")
    # y() -> 42
    assert as_int(harness.call(app, "y()").abi_return) == 42

def test_constructor_inheritance_init_order_3_legacy(harness):
    app = harness.compile_and_deploy("inheritance/contracts/constructor_inheritance_init_order_3_legacy.sol")
    # x() -> 4
    assert as_int(harness.call(app, "x()").abi_return) == 4

def test_constructor_inheritance_init_order_3_viaIR(harness):
    app = harness.compile_and_deploy("inheritance/contracts/constructor_inheritance_init_order_3_viaIR.sol", via_yul_behavior=True)
    # x() -> 2
    assert as_int(harness.call(app, "x()").abi_return) == 2

def test_constructor_with_params(harness):
    app = harness.compile_and_deploy("inheritance/contracts/constructor_with_params.sol", ctor_args=[2, 0])
    # i() -> 2
    assert as_int(harness.call(app, "i()").abi_return) == 2
    # k() -> 0
    assert as_int(harness.call(app, "k()").abi_return) == 0

def test_constructor_with_params_diamond_inheritance(harness):
    app = harness.compile_and_deploy("inheritance/contracts/constructor_with_params_diamond_inheritance.sol", ctor_args=[2, 0])
    # i() -> 2
    assert as_int(harness.call(app, "i()").abi_return) == 2
    # j() -> 2
    assert as_int(harness.call(app, "j()").abi_return) == 2
    # k() -> 1
    assert as_int(harness.call(app, "k()").abi_return) == 1

def test_constructor_with_params_inheritance(harness):
    app = harness.compile_and_deploy("inheritance/contracts/constructor_with_params_inheritance.sol", ctor_args=[2, 0])
    # i() -> 2
    assert as_int(harness.call(app, "i()").abi_return) == 2
    # k() -> 1
    assert as_int(harness.call(app, "k()").abi_return) == 1

def test_constructor_with_params_inheritance_2(harness):
    app = harness.compile_and_deploy("inheritance/contracts/constructor_with_params_inheritance_2.sol")
    # i() -> 2
    assert as_int(harness.call(app, "i()").abi_return) == 2
    # k() -> 1
    assert as_int(harness.call(app, "k()").abi_return) == 1

def test_derived_overload_base_function_direct(harness):
    app = harness.compile_and_deploy("inheritance/contracts/derived_overload_base_function_direct.sol")
    # g() -> 2
    assert as_int(harness.call(app, "g()").abi_return) == 2

def test_derived_overload_base_function_indirect(harness):
    app = harness.compile_and_deploy("inheritance/contracts/derived_overload_base_function_indirect.sol")
    # g() -> 10
    assert as_int(harness.call(app, "g()").abi_return) == 10
    # h() -> 2
    assert as_int(harness.call(app, "h()").abi_return) == 2

def test_explicit_base_class(harness):
    app = harness.compile_and_deploy("inheritance/contracts/explicit_base_class.sol")
    # g() -> 3
    assert as_int(harness.call(app, "g()").abi_return) == 3
    # f() -> 1
    assert as_int(harness.call(app, "f()").abi_return) == 1

def test_inherited_constant_state_var(harness):
    app = harness.compile_and_deploy("inheritance/contracts/inherited_constant_state_var.sol")
    # f() -> 7
    assert as_int(harness.call(app, "f()").abi_return) == 7

def test_inherited_function(harness):
    app = harness.compile_and_deploy("inheritance/contracts/inherited_function.sol")
    # g() -> 1
    assert as_int(harness.call(app, "g()").abi_return) == 1

def test_inherited_function_calldata_calldata_interface(harness):
    app = harness.compile_and_deploy("inheritance/contracts/inherited_function_calldata_calldata_interface.sol")
    # g() does `new A()` then `I(a).f(new uint256[](2))` → 42
    assert as_int(harness.call(app, "g()", extra_fee=5000).abi_return) == 42

def test_inherited_function_calldata_memory(harness):
    app = harness.compile_and_deploy("inheritance/contracts/inherited_function_calldata_memory.sol")
    # g() -> 23
    assert as_int(harness.call(app, "g()").abi_return) == 23

def test_inherited_function_calldata_memory_interface(harness):
    app = harness.compile_and_deploy("inheritance/contracts/inherited_function_calldata_memory_interface.sol")
    # g() does `new A()` then `I(a).f(new uint256[](2))` → 42
    assert as_int(harness.call(app, "g()", extra_fee=5000).abi_return) == 42

def test_inherited_function_from_a_library(harness):
    app = harness.compile_and_deploy("inheritance/contracts/inherited_function_from_a_library.sol")
    # g() -> 1
    assert as_int(harness.call(app, "g()").abi_return) == 1

def test_inherited_function_through_dispatch(harness):
    app = harness.compile_and_deploy("inheritance/contracts/inherited_function_through_dispatch.sol")
    # g() -> 1
    assert as_int(harness.call(app, "g()").abi_return) == 1

def test_interface_inheritance_conversions(harness):
    app = harness.compile_and_deploy("inheritance/contracts/interface_inheritance_conversions.sol")
    # convertParent() -> 1
    assert as_int(harness.call(app, "convertParent()").abi_return) == 1
    # convertSubA() -> 1, 2
    r = harness.call(app, "convertSubA()")
    assert tuple(as_int(x) for x in r.abi_return) == (1, 2)
    # convertSubB() -> 1, 3
    r = harness.call(app, "convertSubB()")
    assert tuple(as_int(x) for x in r.abi_return) == (1, 3)

def test_member_notation_ctor(harness):
    # By design, a compile error: new C{salt: ...}(...) (CREATE2): AVM application ids are assigned by the chain.
    with pytest.raises(CompileError, match=r"\(CREATE2\) is not supported"):
        harness.compile_and_deploy("inheritance/contracts/member_notation_ctor.sol")

def test_overloaded_function_call_resolve_to_first(harness):
    app = harness.compile_and_deploy("inheritance/contracts/overloaded_function_call_resolve_to_first.sol")
    # g() -> 3
    assert as_int(harness.call(app, "g()").abi_return) == 3

def test_overloaded_function_call_resolve_to_second(harness):
    app = harness.compile_and_deploy("inheritance/contracts/overloaded_function_call_resolve_to_second.sol")
    # g() -> 10
    assert as_int(harness.call(app, "g()").abi_return) == 10

def test_overloaded_function_call_with_if_else(harness):
    app = harness.compile_and_deploy("inheritance/contracts/overloaded_function_call_with_if_else.sol")
    # g(bool): true -> 3
    assert as_int(harness.call(app, "g(bool)", True).abi_return) == 3
    # g(bool): false -> 10
    assert as_int(harness.call(app, "g(bool)", False).abi_return) == 10

def test_pass_dynamic_arguments_to_the_base(harness):
    app = harness.compile_and_deploy("inheritance/contracts/pass_dynamic_arguments_to_the_base.sol")
    # m_i() -> 4
    assert as_int(harness.call(app, "m_i()").abi_return) == 4

def test_pass_dynamic_arguments_to_the_base_base(harness):
    app = harness.compile_and_deploy("inheritance/contracts/pass_dynamic_arguments_to_the_base_base.sol")
    # m_i() -> 4
    assert as_int(harness.call(app, "m_i()").abi_return) == 4

def test_pass_dynamic_arguments_to_the_base_base_with_gap(harness):
    app = harness.compile_and_deploy("inheritance/contracts/pass_dynamic_arguments_to_the_base_base_with_gap.sol")
    # m_i() -> 4
    assert as_int(harness.call(app, "m_i()").abi_return) == 4

def test_state_variables_init_order(harness):
    app = harness.compile_and_deploy("inheritance/contracts/state_variables_init_order.sol")
    # x() -> 1
    assert as_int(harness.call(app, "x()").abi_return) == 1

def test_state_variables_init_order_2(harness):
    app = harness.compile_and_deploy("inheritance/contracts/state_variables_init_order_2.sol")
    # z() -> 1
    assert as_int(harness.call(app, "z()").abi_return) == 1

def test_state_variables_init_order_3(harness):
    app = harness.compile_and_deploy("inheritance/contracts/state_variables_init_order_3.sol", via_yul_behavior=True)
    # a() -> 17
    assert as_int(harness.call(app, "a()").abi_return) == 17
    # b() -> 42
    assert as_int(harness.call(app, "b()").abi_return) == 42
    # c() -> 51
    assert as_int(harness.call(app, "c()").abi_return) == 51
    # b_a() -> 17
    assert as_int(harness.call(app, "b_a()").abi_return) == 17
    # b_b() -> 42
    assert as_int(harness.call(app, "b_b()").abi_return) == 42
    # b_c() -> 51
    assert as_int(harness.call(app, "b_c()").abi_return) == 51
    # d() -> 23
    assert as_int(harness.call(app, "d()").abi_return) == 23
    # e() -> 42
    assert as_int(harness.call(app, "e()").abi_return) == 42

def test_super_in_constructor(harness):
    app = harness.compile_and_deploy("inheritance/contracts/super_in_constructor.sol")
    # f() -> 15
    assert as_int(harness.call(app, "f()").abi_return) == 15

def test_super_in_constructor_assignment(harness):
    app = harness.compile_and_deploy("inheritance/contracts/super_in_constructor_assignment.sol")
    # f() -> 15
    assert as_int(harness.call(app, "f()").abi_return) == 15

def test_super_overload(harness):
    app = harness.compile_and_deploy("inheritance/contracts/super_overload.sol")
    # g() -> 10
    assert as_int(harness.call(app, "g()").abi_return) == 10
    # h() -> 2
    assert as_int(harness.call(app, "h()").abi_return) == 2

def test_transient_storage_state_variable(harness):
    app = harness.compile_and_deploy("inheritance/contracts/transient_storage_state_variable.sol")
    # f() -> 1, 2, 3, 4
    r = harness.call(app, "f()")
    assert tuple(as_int(x) for x in r.abi_return) == (1, 2, 3, 4)

def test_transient_storage_state_variable_abstract_contract(harness):
    app = harness.compile_and_deploy("inheritance/contracts/transient_storage_state_variable_abstract_contract.sol")
    # f() -> 1, 1, 2, 2
    r = harness.call(app, "f()")
    assert tuple(as_int(x) for x in r.abi_return) == (1, 1, 2, 2)

def test_value_for_constructor(harness):
    app = harness.compile_and_deploy(
        "inheritance/contracts/value_for_constructor.sol", fund_wei=22,
    )
    assert harness.call(app, "getFlag()").abi_return is True
    assert bytes(harness.call(app, "getName()").abi_return) == b"abc"
    # Main forwards 10 wei to child Helper at construction; verify the call
    # succeeds and balances are consistent (child MBR-dependent on AVM).
    r = harness.call(app, "getBalances()")
    me, them = as_int(r.abi_return[0]), as_int(r.abi_return[1])
    # Ctor-forwarded 10 wei should be observable somewhere; accept either side.
    assert (me + them) >= app.balance_baseline + 10
