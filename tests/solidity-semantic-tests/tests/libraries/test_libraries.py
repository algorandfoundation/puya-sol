"""Tests for the libraries category."""

from algosdk import encoding
from framework import as_int
from framework.revert import Check, Panic


def test_attached_internal_library_function_accepting_calldata(harness):
    app = harness.compile_and_deploy("libraries/contracts/attached_internal_library_function_accepting_calldata.sol")
    # Returns two bytes1 values = first char of "abcd" = b"a".
    r = harness.call(app, "f(bytes)", b"abcd")
    assert [bytes(x) for x in r.abi_return] == [b"a", b"a"]

def test_attached_internal_library_function_returning_calldata(harness):
    app = harness.compile_and_deploy("libraries/contracts/attached_internal_library_function_returning_calldata.sol")
    r = harness.call(app, "f(bytes)", b"abcd")
    assert [bytes(x) for x in r.abi_return] == [b"a", b"a"]

def test_attached_public_library_function_accepting_calldata_sol(harness):
    app = harness.compile_and_deploy("libraries/contracts/attached_public_library_function_accepting_calldata.sol.sol")
    r = harness.call(app, "f(bytes)", b"abcd")
    assert [bytes(x) for x in r.abi_return] == [b"a", b"a"]

def test_attached_public_library_function_returning_calldata(harness):
    app = harness.compile_and_deploy("libraries/contracts/attached_public_library_function_returning_calldata.sol")
    r = harness.call(app, "f(bytes)", b"abcd")
    assert [bytes(x) for x in r.abi_return] == [b"a", b"a"]

def test_external_call_with_function_pointer_parameter(harness):
    app = harness.compile_and_deploy("libraries/contracts/external_call_with_function_pointer_parameter.sol")
    assert as_int(harness.call(app, "g(uint256)", 4, extra_fee=5000).abi_return) == 16

def test_external_call_with_storage_array_parameter(harness):
    app = harness.compile_and_deploy("libraries/contracts/external_call_with_storage_array_parameter.sol")
    # g(uint256): 4 -> 16
    assert as_int(harness.call(app, "g(uint256)", 4).abi_return) == 16

def test_external_call_with_storage_mapping_parameter(harness):
    app = harness.compile_and_deploy("libraries/contracts/external_call_with_storage_mapping_parameter.sol")
    # g(uint256): 4 -> 16
    assert as_int(harness.call(app, "g(uint256)", 4).abi_return) == 16

def test_internal_call_attached_with_parentheses(harness):
    app = harness.compile_and_deploy("libraries/contracts/internal_call_attached_with_parentheses.sol")
    # f() -> 0x0a
    assert as_int(harness.call(app, "f()").abi_return) == 10

def test_internal_call_unattached_with_parentheses(harness):
    app = harness.compile_and_deploy("libraries/contracts/internal_call_unattached_with_parentheses.sol")
    # foo() -> 3
    assert as_int(harness.call(app, "foo()").abi_return) == 3

def test_internal_library_function(harness):
    app = harness.compile_and_deploy("libraries/contracts/internal_library_function.sol")
    # f() -> 2
    assert as_int(harness.call(app, "f()").abi_return) == 2

def test_internal_library_function_attached_to_address(harness):
    app = harness.compile_and_deploy("libraries/contracts/internal_library_function_attached_to_address.sol")
    addr_a = encoding.encode_address((97434929227759267208256849212272652248082393770).to_bytes(32, "big"))
    zero = encoding.encode_address(b"\x00" * 32)
    # foo(a, a) -> true (same address)
    r = harness.call(app, "foo(address,address)", addr_a, addr_a)
    assert bool(as_int(r.abi_return)) is True
    # foo(a, 0) -> false (different addresses)
    r = harness.call(app, "foo(address,address)", addr_a, zero)
    assert bool(as_int(r.abi_return)) is False

def test_internal_library_function_attached_to_address_named_send_transfer(harness):
    app = harness.compile_and_deploy("libraries/contracts/internal_library_function_attached_to_address_named_send_transfer.sol")
    # useTransfer(address): 0x111122223333444455556666777788889999aAaa ->
    r = harness.call(app, "useTransfer(address)", encoding.encode_address((97434929227759267208256849212272652248082393770).to_bytes(32, "big")))
    # (void return — call succeeding is the assertion)
    # useSend(address): 0x111122223333444455556666777788889999aAaa ->
    harness.call(app, "useSend(address)", encoding.encode_address((97434929227759267208256849212272652248082393770).to_bytes(32, "big")))
    # (void return — call succeeding is the assertion)

def test_internal_library_function_attached_to_array_named_pop_push(harness):
    app = harness.compile_and_deploy("libraries/contracts/internal_library_function_attached_to_array_named_pop_push.sol")
    # test() ->
    harness.call(app, "test()")
    # (void return — call succeeding is the assertion)

def test_internal_library_function_attached_to_bool(harness):
    app = harness.compile_and_deploy("libraries/contracts/internal_library_function_attached_to_bool.sol")
    # foo(bool,bool): true, true -> false
    r = harness.call(app, "foo(bool,bool)", True, True)
    assert bool(as_int(r.abi_return)) is False
    # foo(bool,bool): true, false -> true
    r = harness.call(app, "foo(bool,bool)", True, False)
    assert bool(as_int(r.abi_return)) is True
    # foo(bool,bool): false, true -> true
    r = harness.call(app, "foo(bool,bool)", False, True)
    assert bool(as_int(r.abi_return)) is True
    # foo(bool,bool): false, false -> false
    r = harness.call(app, "foo(bool,bool)", False, False)
    assert bool(as_int(r.abi_return)) is False

def test_internal_library_function_attached_to_contract(harness):
    app = harness.compile_and_deploy("libraries/contracts/internal_library_function_attached_to_contract.sol")
    # test() -> 42
    assert as_int(harness.call(app, "test()").abi_return) == 42

def test_internal_library_function_attached_to_dynamic_array(harness):
    app = harness.compile_and_deploy("libraries/contracts/internal_library_function_attached_to_dynamic_array.sol")
    # secondItem() -> 0x22
    assert as_int(harness.call(app, "secondItem()").abi_return) == 34

def test_internal_library_function_attached_to_enum(harness):
    app = harness.compile_and_deploy("libraries/contracts/internal_library_function_attached_to_enum.sol")
    # equalsA(uint256): 0 -> true
    r = harness.call(app, "equalsA(uint256)", 0)
    assert bool(as_int(r.abi_return)) is True
    # equalsA(uint256): 1 -> false
    r = harness.call(app, "equalsA(uint256)", 1)
    assert bool(as_int(r.abi_return)) is False

def test_internal_library_function_attached_to_external_function_type(harness):
    app = harness.compile_and_deploy(
        "libraries/contracts/internal_library_function_attached_to_external_function_type.sol",
        postinit_inner_txns=4,
    )
    assert as_int(harness.call(app, "test(uint256)", 5, extra_fee=5000).abi_return) == 10

def test_internal_library_function_attached_to_fixed_array(harness):
    app = harness.compile_and_deploy("libraries/contracts/internal_library_function_attached_to_fixed_array.sol")
    # secondItem() -> 0x22
    assert as_int(harness.call(app, "secondItem()").abi_return) == 34

def test_internal_library_function_attached_to_fixed_bytes(harness):
    app = harness.compile_and_deploy("libraries/contracts/internal_library_function_attached_to_fixed_bytes.sol")
    # sum(bytes2, bytes2) returns bytes2 = OR of the two args.
    r = harness.call(app, "sum(bytes2,bytes2)", b"\x11\x00", b"\x00\x22")
    assert bytes(r.abi_return) == b"\x11\x22"

def test_internal_library_function_attached_to_integer(harness):
    app = harness.compile_and_deploy("libraries/contracts/internal_library_function_attached_to_integer.sol")
    # foo(uint256,uint256): 8, 42 -> 50
    assert as_int(harness.call(app, "foo(uint256,uint256)", 8, 42).abi_return) == 50

def test_internal_library_function_attached_to_interface(harness):
    app = harness.compile_and_deploy("libraries/contracts/internal_library_function_attached_to_interface.sol")
    # test() -> 42
    assert as_int(harness.call(app, "test()").abi_return) == 42

def test_internal_library_function_attached_to_internal_function_type(harness):
    app = harness.compile_and_deploy("libraries/contracts/internal_library_function_attached_to_internal_function_type.sol")
    assert as_int(harness.call(app, "test(uint256)", 5).abi_return) == 10

def test_internal_library_function_attached_to_internal_function_type_named_selector(harness):
    app = harness.compile_and_deploy("libraries/contracts/internal_library_function_attached_to_internal_function_type_named_selector.sol")
    assert as_int(harness.call(app, "test(uint256)", 5).abi_return) == 10

def test_internal_library_function_attached_to_literal(harness):
    app = harness.compile_and_deploy("libraries/contracts/internal_library_function_attached_to_literal.sol")
    assert as_int(harness.call(app, "double42()").abi_return) == 84
    # doubleABC() returns bytes "abcabc" — algosdk decodes as list[int].
    assert bytes(harness.call(app, "doubleABC()").abi_return) == b"abcabc"

def test_internal_library_function_attached_to_mapping(harness):
    app = harness.compile_and_deploy("libraries/contracts/internal_library_function_attached_to_mapping.sol")
    # mapValue(uint256): 42 -> 0x24
    assert as_int(harness.call(app, "mapValue(uint256)", 42).abi_return) == 36

def test_internal_library_function_attached_to_string_accepting_memory(harness):
    app = harness.compile_and_deploy("libraries/contracts/internal_library_function_attached_to_string_accepting_memory.sol")
    # secondChar() -> 98
    assert as_int(harness.call(app, "secondChar()").abi_return) == 98

def test_internal_library_function_attached_to_string_accepting_storage(harness):
    app = harness.compile_and_deploy("libraries/contracts/internal_library_function_attached_to_string_accepting_storage.sol")
    # test(string): 0x20, 3, "def" -> 0x40, 0x80, 3, "def", 3, "def"
    r = harness.call(app, "test(string)", 'def')
    assert tuple(r.abi_return) == ("def", "def")

def test_internal_library_function_attached_to_struct(harness):
    app = harness.compile_and_deploy("libraries/contracts/internal_library_function_attached_to_struct.sol")
    # f() -> 2
    assert as_int(harness.call(app, "f()").abi_return) == 2

def test_internal_library_function_calling_private(harness):
    app = harness.compile_and_deploy("libraries/contracts/internal_library_function_calling_private.sol")
    # f() -> 2
    assert as_int(harness.call(app, "f()").abi_return) == 2

def test_internal_library_function_pointer(harness):
    app = harness.compile_and_deploy("libraries/contracts/internal_library_function_pointer.sol")
    # g() -> 66
    assert as_int(harness.call(app, "g()").abi_return) == 66

def test_internal_library_function_return_var_size(harness):
    app = harness.compile_and_deploy("libraries/contracts/internal_library_function_return_var_size.sol")
    # f() -> 2
    assert as_int(harness.call(app, "f()").abi_return) == 2

def test_internal_types_in_library(harness):
    app = harness.compile_and_deploy("libraries/contracts/internal_types_in_library.sol")
    # f() -> 4, 0x11
    r = harness.call(app, "f()")
    assert tuple(as_int(x) for x in r.abi_return) == (4, 17)

# `address(L).delegatecall` needs L deployed as its own application:
# --delegatable links TMPL_LIB_<L> to its app id (solc links library
# addresses the same way) and runs L's code in a transient copy against
# the caller's storage. A state-changing library function reverts unless
# delegated (solc's library call guard).
DELEGATABLE = ["--delegatable", "--delegate-calls", "--evm-calldata-routes"]


def deploy_with_library(harness, sol_path, library="L", contract="C", library_contract=None):
    artifacts = harness.compile(sol_path, extra_args=DELEGATABLE)
    lib = harness.deploy(artifacts, library_contract or library)
    return harness.deploy(artifacts, contract, template_values={f"TMPL_LIB_{library}": lib.app_id})


def check_library_address(harness, app):
    r = harness.call(app, "addr()")
    assert r.abi_return is False
    for sig in ("g(uint256)", "h(uint256)", "i(uint256)", "j(uint256)"):
        for v in (1, 2, 4):
            r = harness.call(app, sig, v)
            assert as_int(r.abi_return) == v * v, (sig, v)
    for v in (1, 2, 4):
        assert harness.call(app, "k(uint256)", v, expect_revert=Check('library function called without delegatecall')).reverted


def test_library_address(harness):
    check_library_address(harness, deploy_with_library(harness, 'libraries/contracts/library_address.sol'))

def test_library_address_homestead(harness):
    """libraries/contracts/library_address_homestead.sol

    By design (docs/src/content/docs/evm/, low-level call outcome): a FAILING delegatecall aborts the
    whole transaction instead of returning false.
    """
    app = deploy_with_library(harness, 'libraries/contracts/library_address_homestead.sol')
    for a, b, ok in ((1, 1, True), (1, 2, False), (2, 3, False), (2, 4, True)):
        if ok:
            assert harness.call(app, "g(uint256,uint256)", a, b).abi_return is True
        else:
            assert harness.call(app, "g(uint256,uint256)", a, b, expect_revert=Panic(0x01)).reverted

def test_library_address_via_module(harness):
    check_library_address(harness, deploy_with_library(harness, 'libraries/contracts/library_address_via_module.sol'))

def test_library_call_in_homestead(harness):
    app = harness.compile_and_deploy("libraries/contracts/library_call_in_homestead.sol")
    # f() stores msg.sender into state — the library call delegates, so
    # the sender is the test runner's account, not a fixed EVM address.
    harness.call(app, "f()")
    r = harness.call(app, "sender()")
    assert r.abi_return == harness.localnet.account.address

def test_library_delegatecall_guard_pure(harness):
    app = deploy_with_library(harness, 'libraries/contracts/library_delegatecall_guard_pure.sol')
    assert as_int(harness.call(app, "f()").abi_return) == 23
    for sig, expected in (("g()", 23), ("h()", 23)):
        r = harness.call(app, sig)
        assert r.abi_return[0] is True and as_int(r.abi_return[1]) == expected, sig

def test_library_delegatecall_guard_view_needed(harness):
    app = deploy_with_library(harness, 'libraries/contracts/library_delegatecall_guard_view_needed.sol')
    assert as_int(harness.call(app, "f()").abi_return) == 1
    for sig, expected in (("g()", 1), ("h()", 0)):
        r = harness.call(app, sig)
        assert r.abi_return[0] is True and as_int(r.abi_return[1]) == expected, sig

def test_library_delegatecall_guard_view_not_needed(harness):
    app = deploy_with_library(harness, 'libraries/contracts/library_delegatecall_guard_view_not_needed.sol')
    assert as_int(harness.call(app, "f()").abi_return) == 84
    for sig, expected in (("g()", 84), ("h()", 84)):
        r = harness.call(app, sig)
        assert r.abi_return[0] is True and as_int(r.abi_return[1]) == expected, sig

def test_library_delegatecall_guard_view_staticcall(harness):
    app = deploy_with_library(harness, 'libraries/contracts/library_delegatecall_guard_view_staticcall.sol')
    assert as_int(harness.call(app, "f()").abi_return) == 42
    for sig in ("g()", "h()"):
        r = harness.call(app, sig)
        assert r.abi_return[0] is True and as_int(r.abi_return[1]) == 42, sig

def test_library_enum_as_an_expression(harness):
    app = harness.compile_and_deploy("libraries/contracts/library_enum_as_an_expression.sol")
    # f() -> 1
    assert as_int(harness.call(app, "f()").abi_return) == 1

def test_library_function_selectors(harness):
    app = deploy_with_library(harness, 'libraries/contracts/library_function_selectors.sol')
    for sig, value in (('f()', 7), ('g()', 42), ('h()', 23)):
        r = harness.call(app, sig)
        assert r.abi_return[0] is False and r.abi_return[1] is True and as_int(r.abi_return[2]) == value, (sig, r.abi_return)

def test_library_function_selectors_struct(harness):
    app = deploy_with_library(harness, 'libraries/contracts/library_function_selectors_struct.sol')
    for sig, value in (('f()', 42), ('g()', 23)):
        r = harness.call(app, sig)
        assert r.abi_return[0] is False and r.abi_return[1] is True and as_int(r.abi_return[2]) == value, (sig, r.abi_return)

def test_library_references_preserve(harness):
    # ctor `new A()` + `new B()` performs two child-app deployments, each
    # with their own create-txn + funding payment — needs extra inner-txn
    # fee budget on the __postInit call.
    app = harness.compile_and_deploy(
        "libraries/contracts/library_references_preserve.sol",
        postinit_inner_txns=8,
    )
    # aSum() -> 4
    assert as_int(harness.call(app, "aSum()").abi_return) == 4
    # bSum() -> 5
    assert as_int(harness.call(app, "bSum()").abi_return) == 5

def test_library_return_struct_with_mapping(harness):
    app = harness.compile_and_deploy('libraries/contracts/library_return_struct_with_mapping.sol')
    # f() -> 123
    assert as_int(harness.call(app, "f()", extra_fee=100_000).abi_return) == 123

def test_library_staticcall_delegatecall(harness):
    app = harness.compile_and_deploy("libraries/contracts/library_staticcall_delegatecall.sol")
    # f() -> 1
    assert as_int(harness.call(app, "f()").abi_return) == 1

def test_library_stray_values(harness):
    app = harness.compile_and_deploy("libraries/contracts/library_stray_values.sol")
    # f(uint256): 33 -> 0x2a
    assert as_int(harness.call(app, "f(uint256)", 33).abi_return) == 42

def test_library_struct_as_an_expression(harness):
    app = harness.compile_and_deploy("libraries/contracts/library_struct_as_an_expression.sol")
    # f() -> 1
    assert as_int(harness.call(app, "f()").abi_return) == 1

def test_mapping_arguments_in_library(harness):
    app = harness.compile_and_deploy("libraries/contracts/mapping_arguments_in_library.sol")
    # set(uint256,uint256): 1, 42 -> 0
    assert as_int(harness.call(app, "set(uint256,uint256)", 1, 42).abi_return) == 0
    # set(uint256,uint256): 2, 84 -> 0
    assert as_int(harness.call(app, "set(uint256,uint256)", 2, 84).abi_return) == 0
    # set(uint256,uint256): 21, 7 -> 0
    assert as_int(harness.call(app, "set(uint256,uint256)", 21, 7).abi_return) == 0
    # get(uint256): 0 -> 0
    assert as_int(harness.call(app, "get(uint256)", 0).abi_return) == 0
    # get(uint256): 1 -> 0x2a
    assert as_int(harness.call(app, "get(uint256)", 1).abi_return) == 42
    # get(uint256): 2 -> 0x54
    assert as_int(harness.call(app, "get(uint256)", 2).abi_return) == 84
    # get(uint256): 21 -> 7
    assert as_int(harness.call(app, "get(uint256)", 21).abi_return) == 7
    # set(uint256,uint256): 1, 21 -> 0x2a
    assert as_int(harness.call(app, "set(uint256,uint256)", 1, 21).abi_return) == 42
    # set(uint256,uint256): 2, 42 -> 0x54
    assert as_int(harness.call(app, "set(uint256,uint256)", 2, 42).abi_return) == 84
    # set(uint256,uint256): 21, 14 -> 7
    assert as_int(harness.call(app, "set(uint256,uint256)", 21, 14).abi_return) == 7
    # get(uint256): 0 -> 0
    assert as_int(harness.call(app, "get(uint256)", 0).abi_return) == 0
    # get(uint256): 1 -> 0x15
    assert as_int(harness.call(app, "get(uint256)", 1).abi_return) == 21
    # get(uint256): 2 -> 0x2a
    assert as_int(harness.call(app, "get(uint256)", 2).abi_return) == 42
    # get(uint256): 21 -> 14
    assert as_int(harness.call(app, "get(uint256)", 21).abi_return) == 14

def test_mapping_returns_in_library(harness):
    app = harness.compile_and_deploy("libraries/contracts/mapping_returns_in_library.sol")
    # set(bool,uint256,uint256): true, 1, 42 -> 0
    assert as_int(harness.call(app, "set(bool,uint256,uint256)", True, 1, 42).abi_return) == 0
    # set(bool,uint256,uint256): true, 2, 84 -> 0
    assert as_int(harness.call(app, "set(bool,uint256,uint256)", True, 2, 84).abi_return) == 0
    # set(bool,uint256,uint256): true, 21, 7 -> 0
    assert as_int(harness.call(app, "set(bool,uint256,uint256)", True, 21, 7).abi_return) == 0
    # set(bool,uint256,uint256): false, 1, 10 -> 0
    assert as_int(harness.call(app, "set(bool,uint256,uint256)", False, 1, 10).abi_return) == 0
    # set(bool,uint256,uint256): false, 2, 11 -> 0
    assert as_int(harness.call(app, "set(bool,uint256,uint256)", False, 2, 11).abi_return) == 0
    # set(bool,uint256,uint256): false, 21, 12 -> 0
    assert as_int(harness.call(app, "set(bool,uint256,uint256)", False, 21, 12).abi_return) == 0
    # get(bool,uint256): true, 0 -> 0
    assert as_int(harness.call(app, "get(bool,uint256)", True, 0).abi_return) == 0
    # get(bool,uint256): true, 1 -> 0x2a
    assert as_int(harness.call(app, "get(bool,uint256)", True, 1).abi_return) == 42
    # get(bool,uint256): true, 2 -> 0x54
    assert as_int(harness.call(app, "get(bool,uint256)", True, 2).abi_return) == 84
    # get(bool,uint256): true, 21 -> 7
    assert as_int(harness.call(app, "get(bool,uint256)", True, 21).abi_return) == 7
    # get_a(uint256): 0 -> 0
    assert as_int(harness.call(app, "get_a(uint256)", 0).abi_return) == 0
    # get_a(uint256): 1 -> 0x2a
    assert as_int(harness.call(app, "get_a(uint256)", 1).abi_return) == 42
    # get_a(uint256): 2 -> 0x54
    assert as_int(harness.call(app, "get_a(uint256)", 2).abi_return) == 84
    # get_a(uint256): 21 -> 7
    assert as_int(harness.call(app, "get_a(uint256)", 21).abi_return) == 7
    # get(bool,uint256): false, 0 -> 0
    assert as_int(harness.call(app, "get(bool,uint256)", False, 0).abi_return) == 0
    # get(bool,uint256): false, 1 -> 10
    assert as_int(harness.call(app, "get(bool,uint256)", False, 1).abi_return) == 10
    # get(bool,uint256): false, 2 -> 11
    assert as_int(harness.call(app, "get(bool,uint256)", False, 2).abi_return) == 11
    # get(bool,uint256): false, 21 -> 12
    assert as_int(harness.call(app, "get(bool,uint256)", False, 21).abi_return) == 12
    # get_b(uint256): 0 -> 0
    assert as_int(harness.call(app, "get_b(uint256)", 0).abi_return) == 0
    # get_b(uint256): 1 -> 10
    assert as_int(harness.call(app, "get_b(uint256)", 1).abi_return) == 10
    # get_b(uint256): 2 -> 11
    assert as_int(harness.call(app, "get_b(uint256)", 2).abi_return) == 11
    # get_b(uint256): 21 -> 12
    assert as_int(harness.call(app, "get_b(uint256)", 21).abi_return) == 12
    # set(bool,uint256,uint256): true, 1, 21 -> 0x2a
    assert as_int(harness.call(app, "set(bool,uint256,uint256)", True, 1, 21).abi_return) == 42
    # set(bool,uint256,uint256): true, 2, 42 -> 0x54
    assert as_int(harness.call(app, "set(bool,uint256,uint256)", True, 2, 42).abi_return) == 84
    # set(bool,uint256,uint256): true, 21, 14 -> 7
    assert as_int(harness.call(app, "set(bool,uint256,uint256)", True, 21, 14).abi_return) == 7
    # set(bool,uint256,uint256): false, 1, 30 -> 10
    assert as_int(harness.call(app, "set(bool,uint256,uint256)", False, 1, 30).abi_return) == 10
    # set(bool,uint256,uint256): false, 2, 31 -> 11
    assert as_int(harness.call(app, "set(bool,uint256,uint256)", False, 2, 31).abi_return) == 11
    # set(bool,uint256,uint256): false, 21, 32 -> 12
    assert as_int(harness.call(app, "set(bool,uint256,uint256)", False, 21, 32).abi_return) == 12
    # get_a(uint256): 0 -> 0
    assert as_int(harness.call(app, "get_a(uint256)", 0).abi_return) == 0
    # get_a(uint256): 1 -> 0x15
    assert as_int(harness.call(app, "get_a(uint256)", 1).abi_return) == 21
    # get_a(uint256): 2 -> 0x2a
    assert as_int(harness.call(app, "get_a(uint256)", 2).abi_return) == 42
    # get_a(uint256): 21 -> 14
    assert as_int(harness.call(app, "get_a(uint256)", 21).abi_return) == 14
    # get(bool,uint256): true, 0 -> 0
    assert as_int(harness.call(app, "get(bool,uint256)", True, 0).abi_return) == 0
    # get(bool,uint256): true, 1 -> 0x15
    assert as_int(harness.call(app, "get(bool,uint256)", True, 1).abi_return) == 21
    # get(bool,uint256): true, 2 -> 0x2a
    assert as_int(harness.call(app, "get(bool,uint256)", True, 2).abi_return) == 42
    # get(bool,uint256): true, 21 -> 14
    assert as_int(harness.call(app, "get(bool,uint256)", True, 21).abi_return) == 14
    # get_b(uint256): 0 -> 0
    assert as_int(harness.call(app, "get_b(uint256)", 0).abi_return) == 0
    # get_b(uint256): 1 -> 0x1e
    assert as_int(harness.call(app, "get_b(uint256)", 1).abi_return) == 30
    # get_b(uint256): 2 -> 0x1f
    assert as_int(harness.call(app, "get_b(uint256)", 2).abi_return) == 31
    # get_b(uint256): 21 -> 0x20
    assert as_int(harness.call(app, "get_b(uint256)", 21).abi_return) == 32
    # get(bool,uint256): false, 0 -> 0
    assert as_int(harness.call(app, "get(bool,uint256)", False, 0).abi_return) == 0
    # get(bool,uint256): false, 1 -> 0x1e
    assert as_int(harness.call(app, "get(bool,uint256)", False, 1).abi_return) == 30
    # get(bool,uint256): false, 2 -> 0x1f
    assert as_int(harness.call(app, "get(bool,uint256)", False, 2).abi_return) == 31
    # get(bool,uint256): false, 21 -> 0x20
    assert as_int(harness.call(app, "get(bool,uint256)", False, 21).abi_return) == 32

def test_mapping_returns_in_library_named(harness):
    app = harness.compile_and_deploy("libraries/contracts/mapping_returns_in_library_named.sol")
    # f() -> 0, 0x2a, 0, 0, 0x15, 0x54
    r = harness.call(app, "f()")
    assert tuple(as_int(x) for x in r.abi_return) == (0, 42, 0, 0, 21, 84)
    # g() -> 0, 0x2a, 0, 0, 0x15, 0x11
    r = harness.call(app, "g()")
    assert tuple(as_int(x) for x in r.abi_return) == (0, 42, 0, 0, 21, 17)

def test_payable_function_calls_library(harness):
    app = harness.compile_and_deploy("libraries/contracts/payable_function_calls_library.sol")
    # f(): 27 -> 7
    assert as_int(harness.call(app, "f()", 27).abi_return) == 7

def test_stub(harness):
    app = harness.compile_and_deploy("libraries/contracts/stub.sol")
    # g(uint256): 1 -> 1
    assert as_int(harness.call(app, "g(uint256)", 1).abi_return) == 1
    # g(uint256): 2 -> 4
    assert as_int(harness.call(app, "g(uint256)", 2).abi_return) == 4
    # g(uint256): 4 -> 16
    assert as_int(harness.call(app, "g(uint256)", 4).abi_return) == 16

def test_stub_internal(harness):
    app = harness.compile_and_deploy("libraries/contracts/stub_internal.sol")
    # g(uint256): 1 -> 1
    assert as_int(harness.call(app, "g(uint256)", 1).abi_return) == 1
    # g(uint256): 2 -> 4
    assert as_int(harness.call(app, "g(uint256)", 2).abi_return) == 4
    # g(uint256): 4 -> 16
    assert as_int(harness.call(app, "g(uint256)", 4).abi_return) == 16

def test_using_for_by_name(harness):
    app = harness.compile_and_deploy("libraries/contracts/using_for_by_name.sol")
    # f(uint256): 7 -> 0x2a
    assert as_int(harness.call(app, "f(uint256)", 7).abi_return) == 42
    # x() -> 0x2a
    assert as_int(harness.call(app, "x()").abi_return) == 42

def test_using_for_function_on_int(harness):
    app = harness.compile_and_deploy("libraries/contracts/using_for_function_on_int.sol")
    # f(uint256): 9 -> 18
    assert as_int(harness.call(app, "f(uint256)", 9).abi_return) == 18

def test_using_for_overload(harness):
    app = harness.compile_and_deploy("libraries/contracts/using_for_overload.sol")
    # f(uint256): 7 -> 0x2a
    assert as_int(harness.call(app, "f(uint256)", 7).abi_return) == 42
    # x() -> 0x2a
    assert as_int(harness.call(app, "x()").abi_return) == 42

def test_using_for_storage_structs(harness):
    app = harness.compile_and_deploy("libraries/contracts/using_for_storage_structs.sol")
    # g() -> 7, 7
    r = harness.call(app, "g()")
    assert tuple(as_int(x) for x in r.abi_return) == (7, 7)

def test_using_library_mappings_public(harness):
    app = harness.compile_and_deploy("libraries/contracts/using_library_mappings_public.sol")
    # f() -> 1, 0, 0x2a, 0x17, 0, 0x63
    r = harness.call(app, "f()")
    assert tuple(as_int(x) for x in r.abi_return) == (1, 0, 42, 23, 0, 99)

def test_using_library_mappings_return(harness):
    app = harness.compile_and_deploy("libraries/contracts/using_library_mappings_return.sol")
    # f() -> 1, 0, 0x2a, 0x17, 0, 0x63
    r = harness.call(app, "f()")
    assert tuple(as_int(x) for x in r.abi_return) == (1, 0, 42, 23, 0, 99)

def test_using_library_structs(harness):
    """libraries/contracts/using_library_structs.sol — `f()` calls
    Lib.set on `data["abc"]`, pushing 20 elements into the inner uint[]
    and setting [19] = 8. Returns (a=7, b=8)."""
    app = harness.compile_and_deploy(
        'libraries/contracts/using_library_structs.sol', contract_name='Test')
    r = harness.call(app, 'f()', extra_fee=10000)
    assert tuple(as_int(x) for x in r.abi_return) == (7, 8)
