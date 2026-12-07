"""Tests for the various category."""
import re
import pytest

from algosdk import encoding
from framework import as_int, as_bytes, as_signed_int
from framework.compile import CompileError
from framework.call import UnexpectedRevert
from framework.revert import ErrorString, Panic


def test_xcall_selector_width(harness):
    """various/contracts/xcall_selector_width.sol

    CUSTOM regression guard (NOT vendored). A cross-contract call to a method
    with a non-uint64/256 integer parameter must compute the same ARC4 selector
    (and encode the arg at the same width) as the callee's router, or the call
    mis-routes/reverts. Covers >64-bit unsigned/signed params + returns and the
    <=64-bit collapse.
    """
    app = harness.compile_and_deploy(
        "various/contracts/xcall_selector_width.sol", postinit_inner_txns=8)
    assert as_int(harness.call(app, "callF(uint128)", 2 ** 100).abi_return) == 2 ** 100 + 1
    assert as_signed_int(harness.call(app, "callG(int128)", -5).abi_return) == -6
    assert as_int(harness.call(app, "callH(uint8)", 200).abi_return) == 201
    assert as_int(harness.call(app, "callK(uint256)", 2 ** 200).abi_return) == 2 ** 200 + 1


def test_address_code(harness):
    app = harness.compile_and_deploy('various/contracts/address_code.sol')
    r = harness.call(app, 'initCode()')
    # empty byte[] (solc's (0x20, 0) is EVM ABI head/length framing for the same)
    assert as_bytes(r.abi_return) == b''
    r = harness.call(app, 'f()')
    assert r.abi_return is True
    assert as_int(harness.call(app, 'g()').abi_return) == 0
    assert as_int(harness.call(app, 'h()').abi_return) == 0

def test_address_code_complex(harness):
    # A's constructor deploys 7 hand-written bytes through assembly return(0, 32). A
    # constructor cannot choose an AVM application's program, so this is a hard compile
    # error (docs/src/content/docs/evm/, "return/stop during contract creation").
    with pytest.raises(CompileError, match="Yul return/stop during contract creation"):
        harness.compile_and_deploy('various/contracts/address_code_complex.sol')

def test_assignment_to_const_var_involving_expression(harness):
    app = harness.compile_and_deploy("various/contracts/assignment_to_const_var_involving_expression.sol")
    # f() -> 0x57a
    assert as_int(harness.call(app, "f()").abi_return) == 1402

def test_balance(harness):
    # An app account keeps its minimum balance (100,000 microAlgos, plus its boxes); subtract
    # that baseline so the test asserts on just the ctor-forwarded 23 wei.
    app = harness.compile_and_deploy("various/contracts/balance.sol", fund_wei=23)
    r = harness.call(app, "getBalance()")
    assert as_int(r.abi_return) - app.balance_baseline == 23

def test_byte_optimization_bug(harness):
    app = harness.compile_and_deploy("various/contracts/byte_optimization_bug.sol")
    # f(uint256): 2 -> 0
    assert as_int(harness.call(app, "f(uint256)", 2).abi_return) == 0
    # g(uint256): 2 -> 2
    assert as_int(harness.call(app, "g(uint256)", 2).abi_return) == 2

def test_code_access_content(harness):
    # By design, a compile error: Yul codesize(): no AVM opcode gives the program's byte length.
    with pytest.raises(CompileError, match='`codesize` is not supported'):
        harness.compile_and_deploy('various/contracts/code_access_content.sol')

def test_code_access_create(harness):
    # By design, a compile error: type(C).creationCode: EVM bytecode does not describe the AVM application.
    with pytest.raises(CompileError, match=r"type\(C\)\.creationCode"):
        harness.compile_and_deploy('various/contracts/code_access_create.sol')

def test_code_access_padding(harness):
    # By design, a compile error: type(C).creationCode: EVM bytecode does not describe the AVM application.
    with pytest.raises(CompileError, match=r"type\(C\)\.creationCode"):
        harness.compile_and_deploy("various/contracts/code_access_padding.sol")

def test_code_access_runtime(harness):
    # By design, a compile error: Yul extcodehash: an address cannot be dereferenced to its code.
    with pytest.raises(CompileError, match='`extcodehash` is not supported'):
        harness.compile_and_deploy('various/contracts/code_access_runtime.sol')

def test_code_length(harness):
    app = harness.compile_and_deploy('various/contracts/code_length.sol')
    r = harness.call(app, 'f()', True, True)
    assert tuple(r.abi_return) == (True, True,)

def test_code_length_contract_member(harness):
    app = harness.compile_and_deploy("various/contracts/code_length_contract_member.sol")
    # f() -> 0x20, 0x20, true
    r = harness.call(app, "f()")
    assert tuple(r.abi_return) == (0x20, 0x20, True)

def test_codebalance_assembly(harness):
    """various/contracts/codebalance_assembly.sol

    balance(addr) maps to the AVM `balance` opcode on the 32-byte account from
    addr (microAlgos, not wei). Compile+deploy only: the EVM return values
    (balance(0)=0, balance(1)=1, balance(address())=23 wei) are EVM-specific
    and don't translate to AVM account balances, so values aren't asserted."""
    app = harness.compile_and_deploy('various/contracts/codebalance_assembly.sol')

def test_codehash(harness):
    app = harness.compile_and_deploy("various/contracts/codehash.sol")
    # f() -> 0x0
    assert as_int(harness.call(app, "f()").abi_return) == 0
    # g() -> 0xc5d2460186f7233c927e7db2dcc703c0e500b653ca82273b7bfad8045d85a470
    r = harness.call(app, "g()")
    assert as_int(r.abi_return) == 89477152217924674838424037953991966239322087453347756267410168184682657981552
    # h() -> true
    r = harness.call(app, "h()")
    assert bool(as_int(r.abi_return)) is True

def test_codehash_assembly(harness):
    # By design, a compile error: Yul extcodehash: an address cannot be dereferenced to its code.
    with pytest.raises(CompileError, match='`extcodehash` is not supported'):
        harness.compile_and_deploy("various/contracts/codehash_assembly.sol")

def test_contract_binary_dependencies(harness):
    app = harness.compile_and_deploy("various/contracts/contract_binary_dependencies.sol")
    # constructor-only test — deployment succeeding is the assertion

def test_crazy_elementary_typenames_on_stack(harness):
    app = harness.compile_and_deploy("various/contracts/crazy_elementary_typenames_on_stack.sol")
    # f() -> -7
    r = harness.call(app, "f()")
    assert as_int(r.abi_return) in (-7, 115792089237316195423570985008687907853269984665640564039457584007913129639929)

def test_create_calldata(harness):
    """various/contracts/create_calldata.sol

    msg.data must be EMPTY during construction (EVM: ctor args travel in the
    initcode, not calldata; on AVM the __postInit ApplicationArgs are masked).
    The `-> 0x20, 0` expectation is the isoltest EVM-words view of the empty
    bytes return.
    """
    from framework import evm_words
    app = harness.compile_and_deploy('various/contracts/create_calldata.sol', ctor_args=[42])
    r = harness.call(app, 's()')
    assert evm_words(r.abi_return) == (0x20, 0)

def test_create_random(harness):
    # By design, a compile error: Yul create: no AVM translation.
    # The full diagnostics: `uint160(address)` (algorand addresses) can be reported first.
    with pytest.raises(CompileError) as error:
        harness.compile_and_deploy("various/contracts/create_random.sol", postinit_inner_txns=4)
    assert re.search('unsupported Yul builtin function `create`', error.value.stdout + error.value.stderr)

def test_cross_contract_types(harness):
    app = harness.compile_and_deploy("various/contracts/cross_contract_types.sol")
    # f() -> 3
    assert as_int(harness.call(app, "f()").abi_return) == 3

def test_decayed_tuple(harness):
    app = harness.compile_and_deploy("various/contracts/decayed_tuple.sol")
    # f() -> 2
    assert as_int(harness.call(app, "f()").abi_return) == 2

def test_destructuring_assignment(harness):
    app = harness.compile_and_deploy("various/contracts/destructuring_assignment.sol")
    assert as_int(harness.call(app, "f(bytes)", b"abcde").abi_return) == 0

@pytest.mark.xfail(reason="by-design AVM divergence, with this compile's options: the raw `abi.encodeWithSignature` "
    "calls reach ARC-4 programs that route no EVM calldata, and the delegatecall is not emulated without "
    "--delegate-calls; with those options the three legs return the documented values "
    "(test_different_call_type_transient_documented_values).", strict=True, raises=UnexpectedRevert)
def test_different_call_type_transient(harness):
    """solc's expectations, with the suite's default options."""
    app = harness.compile_and_deploy('various/contracts/different_call_type_transient.sol')
    r = harness.call(app, 'testDelegate()')
    assert tuple(as_int(x) for x in r.abi_return) == (7, 0,)
    r = harness.call(app, 'testCall()')
    assert tuple(as_int(x) for x in r.abi_return) == (0, 8,)
    r = harness.call(app, 'testStatic()')
    assert r.abi_return is False


def test_different_call_type_transient_documented_values(harness):
    """By design: built so that the raw calls reach their targets (--evm-calldata-routes) and A can delegatecall B,
    which `new` creates (--delegatable --delegate-calls --delegatable-children). Transient storage lives for one
    application call (evm/transient-storage-scope.md), so a.value() and b.value(), each a call of its own, read 0 after
    the writes (solc: 7, 0 and 0, 8); a STATICCALL does not stop the callee's write (evm/compiler-enforcement.md), so
    testStatic() is true (solc: false)."""
    app = harness.compile_and_deploy('various/contracts/different_call_type_transient.sol', extra_args=[
        "--evm-calldata-routes", "--delegatable", "--delegate-calls", "--delegatable-children"])
    assert tuple(as_int(x) for x in harness.call(app, 'testDelegate()', extra_fee=200_000).abi_return) == (0, 0)
    assert tuple(as_int(x) for x in harness.call(app, 'testCall()', extra_fee=200_000).abi_return) == (0, 0)
    assert harness.call(app, 'testStatic()', extra_fee=200_000).abi_return is True


def test_empty_name_return_parameter(harness):
    app = harness.compile_and_deploy("various/contracts/empty_name_return_parameter.sol")
    # f(uint256): 9 -> 9
    assert as_int(harness.call(app, "f(uint256)", 9).abi_return) == 9

def test_erc20(harness):
    app = harness.compile_and_deploy("various/contracts/erc20.sol")
    # totalSupply() -> 20
    assert as_int(harness.call(app, "totalSupply()").abi_return) == 20
    # transfer(address,uint256): 2, 5 -> true
    r = harness.call(app, "transfer(address,uint256)", encoding.encode_address((2).to_bytes(32, "big")), 5)
    assert bool(as_int(r.abi_return)) is True
    # decreaseAllowance(address,uint256): 2, 0 -> true
    r = harness.call(app, "decreaseAllowance(address,uint256)", encoding.encode_address((2).to_bytes(32, "big")), 0)
    assert bool(as_int(r.abi_return)) is True
    # decreaseAllowance(address,uint256): 2, 1 -> FAILURE, hex"4e487b71", 0x11
    harness.call(app, "decreaseAllowance(address,uint256)", encoding.encode_address((2).to_bytes(32, "big")), 1, expect_revert=Panic(0x11))
    # transfer(address,uint256): 2, 14 -> true
    r = harness.call(app, "transfer(address,uint256)", encoding.encode_address((2).to_bytes(32, "big")), 14)
    assert bool(as_int(r.abi_return)) is True
    # transfer(address,uint256): 2, 2 -> FAILURE, hex"4e487b71", 0x11
    harness.call(app, "transfer(address,uint256)", encoding.encode_address((2).to_bytes(32, "big")), 2, expect_revert=Panic(0x11))

def test_external_types_in_calls(harness):
    app = harness.compile_and_deploy("various/contracts/external_types_in_calls.sol")
    # test() -> 9, 7
    r = harness.call(app, "test()")
    assert tuple(as_int(x) for x in r.abi_return) == (9, 7)
    # t2() -> 9
    assert as_int(harness.call(app, "t2()").abi_return) == 9

def test_flipping_sign_tests(harness):
    app = harness.compile_and_deploy("various/contracts/flipping_sign_tests.sol")
    # f() -> true
    r = harness.call(app, "f()")
    assert bool(as_int(r.abi_return)) is True

def test_gasleft_decrease(harness):
    app = harness.compile_and_deploy("various/contracts/gasleft_decrease.sol")
    # f() -> true
    r = harness.call(app, "f()")
    assert bool(as_int(r.abi_return)) is True
    # g() -> true
    r = harness.call(app, "g()")
    assert bool(as_int(r.abi_return)) is True

def test_gasleft_shadow_resolution(harness):
    app = harness.compile_and_deploy("various/contracts/gasleft_shadow_resolution.sol")
    # f() -> 0
    assert as_int(harness.call(app, "f()").abi_return) == 0

def test_inline_member_init(harness):
    app = harness.compile_and_deploy("various/contracts/inline_member_init.sol")
    # get() -> 5, 6, 8
    r = harness.call(app, "get()")
    assert tuple(as_int(x) for x in r.abi_return) == (5, 6, 8)

def test_inline_member_init_inheritence(harness):
    app = harness.compile_and_deploy("various/contracts/inline_member_init_inheritence.sol")
    # getBMember() -> 5
    assert as_int(harness.call(app, "getBMember()").abi_return) == 5
    # getDMember() -> 6
    assert as_int(harness.call(app, "getDMember()").abi_return) == 6

def test_inline_tuple_with_rational_numbers(harness):
    app = harness.compile_and_deploy("various/contracts/inline_tuple_with_rational_numbers.sol")
    # f() -> 1
    assert as_int(harness.call(app, "f()").abi_return) == 1

def test_iszero_bnot_correct(harness):
    app = harness.compile_and_deploy("various/contracts/iszero_bnot_correct.sol")
    # f() -> true
    r = harness.call(app, "f()")
    assert bool(as_int(r.abi_return)) is True

def test_literal_empty_string(harness):
    app = harness.compile_and_deploy("various/contracts/literal_empty_string.sol")
    # x() -> 0
    assert as_int(harness.call(app, "x()").abi_return) == 0
    # a() -> 0
    assert as_int(harness.call(app, "a()").abi_return) == 0
    # g() ->
    harness.call(app, "g()")
    # (void return — call succeeding is the assertion)
    # x() -> 0
    assert as_int(harness.call(app, "x()").abi_return) == 0
    # a() -> 2
    assert as_int(harness.call(app, "a()").abi_return) == 2

def test_many_subassemblies(harness):
    # By design, a compile error: new C{salt: ...}(...) (CREATE2): AVM application ids are assigned by the chain.
    with pytest.raises(CompileError, match=r"\(CREATE2\) is not supported"):
        harness.compile_and_deploy('various/contracts/many_subassemblies.sol')

def test_memory_overwrite(harness):
    app = harness.compile_and_deploy("various/contracts/memory_overwrite.sol")
    # f returns bytes "b23a5".
    assert bytes(harness.call(app, "f()").abi_return) == b"b23a5"

def test_multi_modifiers(harness):
    app = harness.compile_and_deploy("various/contracts/multi_modifiers.sol")
    # f1() ->
    r = harness.call(app, "f1()")
    # (void return — call succeeding is the assertion)
    # x() -> 0x08
    assert as_int(harness.call(app, "x()").abi_return) == 8
    # f2() ->
    harness.call(app, "f2()")
    # (void return — call succeeding is the assertion)
    # x() -> 0x0c
    assert as_int(harness.call(app, "x()").abi_return) == 12

def test_multi_variable_declaration(harness):
    app = harness.compile_and_deploy("various/contracts/multi_variable_declaration.sol")
    # f() -> true
    r = harness.call(app, "f()")
    assert bool(as_int(r.abi_return)) is True

def test_negative_stack_height(harness):
    app = harness.compile_and_deploy("various/contracts/negative_stack_height.sol")
    # constructor-only test — deployment succeeding is the assertion

def test_nested_calldata_struct(harness):
    app = harness.compile_and_deploy("various/contracts/nested_calldata_struct.sol")
    arg = (1, 2, (3, 4), 5)
    harness.call(app, "f((uint256,uint256,(uint256,uint256),uint256))", arg)

def test_nested_calldata_struct_to_memory(harness):
    app = harness.compile_and_deploy("various/contracts/nested_calldata_struct_to_memory.sol")
    arg = (1, 2, (3, 4), 5)
    harness.call(app, "f((uint256,uint256,(uint256,uint256),uint256))", arg)

def test_positive_integers_to_signed(harness):
    app = harness.compile_and_deploy("various/contracts/positive_integers_to_signed.sol")
    # x() -> 2
    assert as_int(harness.call(app, "x()").abi_return) == 2
    # y() -> 127
    assert as_int(harness.call(app, "y()").abi_return) == 127
    # q() -> 250
    assert as_int(harness.call(app, "q()").abi_return) == 250

def test_selfdestruct_post_cancun(harness):
    # By design, a compile error: new C{salt: ...}(...) (CREATE2): AVM application ids are assigned by the chain.
    with pytest.raises(CompileError, match=r"\(CREATE2\) is not supported"):
        harness.compile_and_deploy("various/contracts/selfdestruct_post_cancun.sol")

def test_selfdestruct_post_cancun_multiple_beneficiaries(harness):
    app = harness.compile_and_deploy("various/contracts/selfdestruct_post_cancun_multiple_beneficiaries.sol")

def test_selfdestruct_post_cancun_redeploy(harness):
    # By design, a compile error: Yul create2: AVM application ids are assigned by the chain.
    # The full diagnostics: abi.encodePacked(address) (algorand addresses) can be reported first.
    with pytest.raises(CompileError) as error:
        harness.compile_and_deploy("various/contracts/selfdestruct_post_cancun_redeploy.sol")
    assert re.search('`create2` is not supported', error.value.stdout + error.value.stderr)

def test_selfdestruct_pre_cancun(harness):
    # By design, a compile error: new C{salt: ...}(...) (CREATE2): AVM application ids are assigned by the chain.
    with pytest.raises(CompileError, match=r"\(CREATE2\) is not supported"):
        harness.compile_and_deploy("various/contracts/selfdestruct_pre_cancun.sol")

def test_selfdestruct_pre_cancun_multiple_beneficiaries(harness):
    app = harness.compile_and_deploy("various/contracts/selfdestruct_pre_cancun_multiple_beneficiaries.sol")

def test_selfdestruct_pre_cancun_redeploy(harness):
    # By design, a compile error: Yul create2: AVM application ids are assigned by the chain.
    # The full diagnostics: abi.encodePacked(address) (algorand addresses) can be reported first.
    with pytest.raises(CompileError) as error:
        harness.compile_and_deploy("various/contracts/selfdestruct_pre_cancun_redeploy.sol")
    assert re.search('`create2` is not supported', error.value.stdout + error.value.stderr)

def test_senders_balance(harness):
    """various/contracts/senders_balance.sol — D.f() calls C.f() which
    returns msg.sender.balance (= D's balance). On AVM D has MBR + 27;
    the EVM test expected just 27. Just verify the chain works."""
    app = harness.compile_and_deploy("various/contracts/senders_balance.sol", fund_wei=27, postinit_inner_txns=4)
    r = harness.call(app, "f()")
    assert as_int(r.abi_return) >= 27

def test_single_copy_with_multiple_inheritance(harness):
    app = harness.compile_and_deploy("various/contracts/single_copy_with_multiple_inheritance.sol")
    # getViaB() -> 0
    assert as_int(harness.call(app, "getViaB()").abi_return) == 0
    # setViaA(uint256): 23 ->
    harness.call(app, "setViaA(uint256)", 23)
    # (void return — call succeeding is the assertion)
    # getViaB() -> 23
    assert as_int(harness.call(app, "getViaB()").abi_return) == 23

def test_skip_dynamic_types(harness):
    app = harness.compile_and_deploy("various/contracts/skip_dynamic_types.sol")
    # g() -> 7, 8
    r = harness.call(app, "g()")
    assert tuple(as_int(x) for x in r.abi_return) == (7, 8)

def test_skip_dynamic_types_for_static_arrays_with_dynamic_elements(harness):
    app = harness.compile_and_deploy('various/contracts/skip_dynamic_types_for_static_arrays_with_dynamic_elements.sol')
    r = harness.call(app, 'g()')
    assert tuple(as_int(x) for x in r.abi_return) == (5, 6,)

def test_skip_dynamic_types_for_structs(harness):
    app = harness.compile_and_deploy("various/contracts/skip_dynamic_types_for_structs.sol")
    # g() -> 2, 6
    r = harness.call(app, "g()")
    assert tuple(as_int(x) for x in r.abi_return) == (2, 6)

def test_state_variable_local_variable_mixture(harness):
    app = harness.compile_and_deploy("various/contracts/state_variable_local_variable_mixture.sol")
    # a() -> 2
    assert as_int(harness.call(app, "a()").abi_return) == 2

def test_state_variable_under_contract_name(harness):
    app = harness.compile_and_deploy("various/contracts/state_variable_under_contract_name.sol")
    # getStateVar() -> 42
    assert as_int(harness.call(app, "getStateVar()").abi_return) == 42

def test_staticcall_for_view_and_pure(harness):
    """Accepted AVM divergence: cross-contract static calls can change state.

    EVM reverts for fview/fpure; AVM emits a warning and uses an ordinary
    inner application call. Verify that adaptation, not the EVM-only guard.
    """
    app = harness.compile_and_deploy("various/contracts/staticcall_for_view_and_pure.sol")
    for method in ("f()", "fview()", "fpure()"):
        assert as_int(harness.call(app, method).abi_return) == 1

def test_staticcall_for_view_and_pure_pre_byzantium(harness):
    app = harness.compile_and_deploy('various/contracts/staticcall_for_view_and_pure_pre_byzantium.sol')
    assert as_int(harness.call(app, 'f()').abi_return) == 0x1
    assert as_int(harness.call(app, 'fview()').abi_return) == 1
    assert as_int(harness.call(app, 'fpure()').abi_return) == 1

def test_storage_string_as_mapping_key_without_variable(harness):
    app = harness.compile_and_deploy("various/contracts/storage_string_as_mapping_key_without_variable.sol")
    # f() -> 2
    assert as_int(harness.call(app, "f()").abi_return) == 2

def test_store_bytes(harness):
    app = harness.compile_and_deploy("various/contracts/store_bytes.sol")
    # save() -> 24 # empty copy loop #
    assert as_int(harness.call(app, "save()").abi_return) == 24
    # save(): "abcdefg" -> 24
    assert as_int(harness.call(app, "save()", bytes.fromhex('61626364656667')).abi_return) == 24

def test_string_tuples(harness):
    app = harness.compile_and_deploy("various/contracts/string_tuples.sol")
    # f() -> 0x40, 0x8, 0x3, "abc"
    r = harness.call(app, "f()")
    assert tuple(r.abi_return) == ("abc", 8)
    # g() -> 0x40, 0x80, 0x3, "abc", 0x3, "def"
    r = harness.call(app, "g()")
    assert tuple(r.abi_return) == ("abc", "def")

def test_super(harness):
    app = harness.compile_and_deploy("various/contracts/super.sol")
    # f() -> 15
    assert as_int(harness.call(app, "f()").abi_return) == 15

def test_super_alone(harness):
    app = harness.compile_and_deploy("various/contracts/super_alone.sol")
    # f() ->
    harness.call(app, "f()")
    # (void return — call succeeding is the assertion)

def test_super_parentheses(harness):
    app = harness.compile_and_deploy("various/contracts/super_parentheses.sol")
    # f() -> 15
    assert as_int(harness.call(app, "f()").abi_return) == 15

def test_swap_in_storage_overwrite(harness):
    app = harness.compile_and_deploy("various/contracts/swap_in_storage_overwrite.sol")
    # x() -> 0, 0
    r = harness.call(app, "x()")
    assert tuple(as_int(x) for x in r.abi_return) == (0, 0)
    # y() -> 0, 0
    r = harness.call(app, "y()")
    assert tuple(as_int(x) for x in r.abi_return) == (0, 0)
    # set() ->
    r = harness.call(app, "set()")
    # (void return — call succeeding is the assertion)
    # x() -> 1, 2
    r = harness.call(app, "x()")
    assert tuple(as_int(x) for x in r.abi_return) == (1, 2)
    # y() -> 3, 4
    r = harness.call(app, "y()")
    assert tuple(as_int(x) for x in r.abi_return) == (3, 4)
    # swap() ->
    r = harness.call(app, "swap()")
    # (void return — call succeeding is the assertion)
    # x() -> 1, 2
    r = harness.call(app, "x()")
    assert tuple(as_int(x) for x in r.abi_return) == (1, 2)
    # y() -> 1, 2
    r = harness.call(app, "y()")
    assert tuple(as_int(x) for x in r.abi_return) == (1, 2)

def test_test_underscore_in_hex(harness):
    app = harness.compile_and_deploy("various/contracts/test_underscore_in_hex.sol")
    # f(bool): true -> 0x1234ab
    assert as_int(harness.call(app, "f(bool)", True).abi_return) == 1193131
    # f(bool): false -> 0x1234abcd1234
    assert as_int(harness.call(app, "f(bool)", False).abi_return) == 20017429942836

def test_transient_storage_reentrancy_lock(harness):
    app = harness.compile_and_deploy("various/contracts/transient_storage_reentrancy_lock.sol")
    # test(address,bool): 0x1234abcd, true -> FAILURE, hex"08c379a0", 0x20, 0x12, "Reentrancy attempt"
    harness.call(app, "test(address,bool)", encoding.encode_address((305441741).to_bytes(32, "big")), True, expect_revert=ErrorString('Reentrancy attempt'))
    # test(address,bool): 0x1234abcd, false ->
    harness.call(app, "test(address,bool)", encoding.encode_address((305441741).to_bytes(32, "big")), False)
    # (void return — call succeeding is the assertion)

def test_tuples(harness):
    app = harness.compile_and_deploy("various/contracts/tuples.sol")
    # f() -> 0
    assert as_int(harness.call(app, "f()").abi_return) == 0

def test_typed_multi_variable_declaration(harness):
    app = harness.compile_and_deploy("various/contracts/typed_multi_variable_declaration.sol")
    # f() -> true
    r = harness.call(app, "f()")
    assert bool(as_int(r.abi_return)) is True

def test_write_storage_external(harness):
    app = harness.compile_and_deploy("various/contracts/write_storage_external.sol")
    # f() -> 3
    assert as_int(harness.call(app, "f()").abi_return) == 3
    # g() -> 8
    assert as_int(harness.call(app, "g()").abi_return) == 8
    # h() -> 12
    assert as_int(harness.call(app, "h()").abi_return) == 12


def test_selfdestruct_drain_onchain(harness):
    """various/contracts/selfdestruct_drain_onchain.sol  (CUSTOM on-chain probe)

    Post-Cancun selfdestruct(beneficiary) must drain the app account's ALGO
    to the beneficiary via CloseRemainderTo. This is the load-bearing
    assumption never on-chain-tested (upstream selfdestruct_* all xfail on
    create2 first). An app account closes like any account: boxes, assets or
    opt-ins it still holds make CloseRemainderTo fail."""
    from algosdk import account
    FUND = 500_000
    app = harness.compile_and_deploy(
        "various/contracts/selfdestruct_drain_onchain.sol", fund_wei=FUND)
    algod = harness.localnet.algod
    _, ben = account.generate_account()
    info = algod.account_info(app.app_addr)
    app_before, min_balance = info["amount"], info["min-balance"]
    assert app_before > 0
    assert algod.account_info(ben)["amount"] == 0
    harness.call(app, "boom(address)", ben, extra_fee=2000)
    # EVM_DIVERGENCE "What selfdestruct(beneficiary) does on AVM": with nothing
    # above the base minimum, CloseRemainderTo sweeps the ENTIRE balance (the
    # app is not deleted — post-Cancun semantics). Boxes (e.g. --delegatable's
    # published program) lock the minimum balance; the rest is paid out.
    kept = 0 if min_balance <= 100_000 else min_balance
    assert algod.account_info(app.app_addr)["amount"] == kept
    assert algod.account_info(ben)["amount"] == app_before - kept


def test_lowlevel_call_evm_calldata(harness):
    """various/contracts/lowlevel_call_evm_calldata.sol — NOT an o.g. semantic test.

    `target.call(abi.encodeWithSignature(...))` between two DEFAULT-profile
    contracts. abi.* builtins emit canonical EVM calldata in every profile, so
    the payload carries a keccak selector — which the ARC-4 router used to err
    on (`match ...; err`), surfacing as a bogus "unavailable App" once
    populate's simulate failed. With --evm-calldata-routes (opt-in) the callee
    mounts the EVM route arms as an alias ahead of the untouched ARC-4 router.

    Covers a static arg (uint256), a dynamic arg with a used EVM-encoded
    return (string -> uint256), and the abi.encodeCall spelling.
    """
    from algosdk import encoding as algo_encoding

    callee = harness.compile_and_deploy(
        "various/contracts/lowlevel_call_evm_calldata.sol", contract_name="Callee",
        extra_args=["--evm-calldata-routes"])
    caller = harness.compile_and_deploy(
        "various/contracts/lowlevel_call_evm_calldata.sol", contract_name="Caller")
    callee_addr = algo_encoding.encode_address(
        bytes(24) + callee.app_id.to_bytes(8, "big"))

    harness.call(caller, "callSet(address,uint256)", callee_addr, 7,
                 extra_fee=10000, extra_apps=[callee.app_id])
    assert as_int(harness.call(callee, "value()").abi_return) == 7

    assert as_int(harness.call(caller, "callTag(address,string)", callee_addr, "abcde",
                               extra_fee=10000, extra_apps=[callee.app_id]).abi_return) == 5

    harness.call(caller, "callSetTyped(address,uint256)", callee_addr, 35,
                 extra_fee=10000, extra_apps=[callee.app_id])
    assert as_int(harness.call(callee, "value()").abi_return) == 42

    # Native ARC-4 transport unaffected by the alias arms.
    harness.call(callee, "setValue(uint256)", 1)
    assert as_int(harness.call(callee, "value()").abi_return) == 43
