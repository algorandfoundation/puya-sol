"""Tests for the functionCall category."""
import pytest

from framework import as_int, as_bytes, arc4_selector
from framework.compile import CompileError
from framework.revert import Check, Panic, RawRevert
from framework.call import UnexpectedRevert, UnexpectedSuccess


def test_array_multiple_local_vars(harness):
    app = harness.compile_and_deploy("functionCall/contracts/array_multiple_local_vars.sol")
    # f(seq) sums seq[i] (skipping values ≥ 1000) until sum ≥ 500.
    assert as_int(harness.call(app, "f(uint256[])", [1000, 1, 2]).abi_return) == 3
    assert as_int(harness.call(app, "f(uint256[])", [100, 500, 300]).abi_return) == 600
    assert as_int(harness.call(app, "f(uint256[])", [1, 2, 3, 4, 5, 6, 7, 8, 9, 10, 111]).abi_return) == 55

def test_bare_call_no_returndatacopy(harness):
    """functionCall/contracts/bare_call_no_returndatacopy.sol

    solc: `address(0xffff).call("")` -> true: a low-level call to an address
    without an application succeeds with no return data."""
    app = harness.compile_and_deploy(
        "functionCall/contracts/bare_call_no_returndatacopy.sol")
    assert harness.call(app, "f()").abi_return is True

def test_call_attached_library_function_on_function(harness):
    app = harness.compile_and_deploy("functionCall/contracts/call_attached_library_function_on_function.sol")
    assert as_int(harness.call(app, "f()", extra_fee=5000).abi_return) == 7

def test_call_attached_library_function_on_storage_variable(harness):
    app = harness.compile_and_deploy("functionCall/contracts/call_attached_library_function_on_storage_variable.sol")
    # f(uint256): 7 -> 0x2a
    assert as_int(harness.call(app, "f(uint256)", 7).abi_return) == 42
    # x() -> 0x2a
    assert as_int(harness.call(app, "x()").abi_return) == 42

def test_call_attached_library_function_on_string(harness):
    app = harness.compile_and_deploy("functionCall/contracts/call_attached_library_function_on_string.sol")
    # f() -> 3
    assert as_int(harness.call(app, "f()").abi_return) == 3
    # g() -> 3
    assert as_int(harness.call(app, "g()").abi_return) == 3

def test_call_function_returning_function(harness):
    app = harness.compile_and_deploy("functionCall/contracts/call_function_returning_function.sol")
    # f() -> 2
    assert as_int(harness.call(app, "f()").abi_return) == 2

def test_call_function_returning_nothing_via_pointer(harness):
    app = harness.compile_and_deploy("functionCall/contracts/call_function_returning_nothing_via_pointer.sol")
    # f() -> true
    r = harness.call(app, "f()")
    assert bool(as_int(r.abi_return)) is True
    # flag() -> true
    r = harness.call(app, "flag()")
    assert bool(as_int(r.abi_return)) is True

def test_call_internal_function_via_expression(harness):
    app = harness.compile_and_deploy("functionCall/contracts/call_internal_function_via_expression.sol")
    # associated() -> 42
    assert as_int(harness.call(app, "associated()").abi_return) == 42
    # unassociated() -> 42
    assert as_int(harness.call(app, "unassociated()").abi_return) == 42

def test_call_internal_function_with_multislot_arguments_via_pointer(harness):
    app = harness.compile_and_deploy("functionCall/contracts/call_internal_function_with_multislot_arguments_via_pointer.sol")
    # test() -> 12
    assert as_int(harness.call(app, "test()").abi_return) == 12

def test_call_options_overload(harness):
    app = harness.compile_and_deploy("functionCall/contracts/call_options_overload.sol", postinit_inner_txns=4)
    # Bare call w/ 1M microalgos → receive() accepts.
    funding = 1_000_000
    harness.call_bare(app, payment_wei=funding)
    # call() exercises {value: ..}/{gas: ..} overload dispatch.
    r = harness.call(app, "call()", extra_fee=8000)
    assert tuple(as_int(x) for x in r.abi_return) == (1, 2, 2, 2)
    # bal() returns total balance; verify the original funding survived.
    assert as_int(harness.call(app, "bal()").abi_return) - app.balance_baseline >= funding - 30  # minus inner-call values

def test_calling_nonexisting_contract_throws(harness):
    """functionCall/contracts/calling_nonexisting_contract_throws.sol

    solc: f()/g() FAILURE (typed calls extcodesize-check the target), and
    h() -> 7: a low-level call to an address without code succeeds."""
    app = harness.compile_and_deploy(
        "functionCall/contracts/calling_nonexisting_contract_throws.sol")
    for sig in ("f()", "g()"):
        harness.call(app, sig, expect_revert="missing-application")
    assert as_int(harness.call(app, "h()").abi_return) == 7

def test_calling_other_functions(harness):
    app = harness.compile_and_deploy("functionCall/contracts/calling_other_functions.sol")
    # run(uint256): 0 -> 0
    assert as_int(harness.call(app, "run(uint256)", 0).abi_return) == 0
    # run(uint256): 1 -> 1
    assert as_int(harness.call(app, "run(uint256)", 1).abi_return) == 1
    # run(uint256): 2 -> 1
    assert as_int(harness.call(app, "run(uint256)", 2).abi_return) == 1
    # run(uint256): 8 -> 1
    assert as_int(harness.call(app, "run(uint256)", 8).abi_return) == 1
    # run(uint256): 127 -> 1
    assert as_int(harness.call(app, "run(uint256)", 127).abi_return) == 1

def test_calling_uninitialized_function(harness):
    app = harness.compile_and_deploy("functionCall/contracts/calling_uninitialized_function.sol")
    # intern() -> FAILURE, hex"4e487b71", 0x51 # This should throw exceptions #
    harness.call(app, "intern()", expect_revert=Panic(0x51))
    # extern() -> FAILURE
    harness.call(app, "extern()", expect_revert=Check('call target is not an application address'))

def test_calling_uninitialized_function_in_detail(harness):
    app = harness.compile_and_deploy("functionCall/contracts/calling_uninitialized_function_in_detail.sol")
    # t() -> FAILURE, hex"4e487b71", 0x51
    harness.call(app, "t()", expect_revert=Panic(0x51))

def test_calling_uninitialized_function_through_array(harness):
    app = harness.compile_and_deploy("functionCall/contracts/calling_uninitialized_function_through_array.sol")
    # t() -> FAILURE, hex"4e487b71", 0x51
    harness.call(app, "t()", expect_revert=Panic(0x51))

def test_conditional_with_arguments(harness):
    app = harness.compile_and_deploy("functionCall/contracts/conditional_with_arguments.sol")
    # f() -> 1
    assert as_int(harness.call(app, "f()").abi_return) == 1

def test_creation_function_call_no_args(harness):
    app = harness.compile_and_deploy("functionCall/contracts/creation_function_call_no_args.sol")
    # f() -> 2
    assert as_int(harness.call(app, "f()").abi_return) == 2

def test_creation_function_call_with_args(harness):
    app = harness.compile_and_deploy("functionCall/contracts/creation_function_call_with_args.sol", ctor_args=[2])
    # f() -> 2
    assert as_int(harness.call(app, "f()").abi_return) == 2

def test_creation_function_call_with_salt(harness):
    # By design, a compile error: new C{salt: ...}(...) (CREATE2): AVM application ids are assigned by the chain.
    with pytest.raises(CompileError, match=r"\(CREATE2\) is not supported"):
        harness.compile_and_deploy("functionCall/contracts/creation_function_call_with_salt.sol", ctor_args=[2])

def test_delegatecall_return_value(harness):
    """functionCall/contracts/delegatecall_return_value.sol

    Built with --delegatable (without it delegatecall is a fail-loud error) and
    --evm-calldata-routes (the call data is abi.encodeWithSignature). By design
    (docs/src/content/docs/evm/, low-level call outcome): a FAILING delegatecall (assert0 once
    value != 0) aborts the whole transaction instead of returning (false, Panic data).
    """
    app = harness.compile_and_deploy('functionCall/contracts/delegatecall_return_value.sol',
                                     extra_args=["--delegatable", "--delegate-calls", "--evm-calldata-routes"])

    def call(sig, *args, **opts):
        return harness.call(app, sig, *args, extra_fee=20_000, **opts)

    for value in (0, 1, 0x2a):
        if value:
            call('set(uint256)', value)
        assert as_int(call('get()').abi_return) == value
        if value:
            assert call('assert0_delegated()', expect_revert=Panic(0x01)).reverted
        else:
            ok, data = call('assert0_delegated()').abi_return
            assert (ok, as_bytes(data)) == (True, b"")
        ok, data = call('get_delegated()').abi_return
        assert (ok, as_bytes(data)) == (True, value.to_bytes(32, "big"))

def test_delegatecall_return_value_pre_byzantium(harness):
    """functionCall/contracts/delegatecall_return_value_pre_byzantium.sol

    Built with --delegatable; a failing delegatecall aborts the transaction (by design, as
    test_delegatecall_return_value) instead of returning false.
    """
    app = harness.compile_and_deploy('functionCall/contracts/delegatecall_return_value_pre_byzantium.sol',
                                     extra_args=["--delegatable", "--delegate-calls", "--evm-calldata-routes"])

    def call(sig, *args, **opts):
        return harness.call(app, sig, *args, extra_fee=20_000, **opts)

    for value in (0, 1, 0x2a):
        if value:
            call('set(uint256)', value)
        assert as_int(call('get()').abi_return) == value
        if value:
            assert call('assert0_delegated()', expect_revert=Panic(0x01)).reverted
        else:
            assert call('assert0_delegated()').abi_return is True
        assert call('get_delegated()').abi_return is True

def test_disordered_named_args(harness):
    app = harness.compile_and_deploy("functionCall/contracts/disordered_named_args.sol")
    # b() -> 123
    assert as_int(harness.call(app, "b()").abi_return) == 123

def test_external_call(harness):
    app = harness.compile_and_deploy("functionCall/contracts/external_call.sol")
    # g(uint256): 4 -> 5
    assert as_int(harness.call(app, "g(uint256)", 4).abi_return) == 5
    # f(uint256): 2 -> 5
    assert as_int(harness.call(app, "f(uint256)", 2).abi_return) == 5

def test_external_call_at_construction_time(harness):
    """functionCall/contracts/external_call_at_construction_time.sol

    f(0) and f(1) FAIL: the constructors of `new T()`/`new U()` call
    `this.f()`, which finds no code during construction (EVM: extcodesize
    check / empty return data; here the self-call copy refuses a contract
    under construction). f(2) creates nothing and returns 3.
    """
    app = harness.compile_and_deploy("functionCall/contracts/external_call_at_construction_time.sol")
    for c in (0, 1):
        assert harness.call(app, "f(uint256)", c, expect_revert=Check('call to a contract under construction'), extra_fee=10000).reverted
    assert as_int(harness.call(app, "f(uint256)", 2, extra_fee=10000).abi_return) == 3

def test_external_call_dynamic_returndata(harness):
    app = harness.compile_and_deploy("functionCall/contracts/external_call_dynamic_returndata.sol")
    # dt(uint256): 4 -> 6
    assert as_int(harness.call(app, "dt(uint256)", 4).abi_return) == 6

def test_external_call_to_nonexisting(harness):
    app = harness.compile_and_deploy("functionCall/contracts/external_call_to_nonexisting.sol", fund_wei=1000000)
    # f(0..5) call a nonexistent contract at address(0xcafecafe) — reverts on
    # AVM (inner txn to nonexistent app fails) just like EVM (extcodesize).
    # The call with value (c == 3) resolves the target's escrow first and fails the program's own check;
    # the others fail in the ledger, on the missing application.
    for c in range(6):
        assert harness.call(app, "f(uint256)", c, extra_fee=10000,
                            expect_revert=(Check("payment target application does not exist") if c == 3
                                           else "missing-application")).reverted
    assert as_int(harness.call(app, "f(uint256)", 6, extra_fee=10000).abi_return) == 7

def test_external_call_to_nonexisting_debugstrings(harness):
    app = harness.compile_and_deploy("functionCall/contracts/external_call_to_nonexisting_debugstrings.sol", fund_wei=1000000)
    # AVM reverts on inner-txn to a nonexistent app; EVM checks extcodesize.
    # The specific debug-string in the revert data isn't preserved on AVM.
    # The call with value (c == 3) resolves the target's escrow first and fails the program's own check;
    # the others fail in the ledger, on the missing application.
    for c in range(6):
        assert harness.call(app, "f(uint256)", c, extra_fee=10000,
                            expect_revert=(Check("payment target application does not exist") if c == 3
                                           else "missing-application")).reverted
    assert as_int(harness.call(app, "f(uint256)", 6, extra_fee=10000).abi_return) == 7

def test_external_call_value(harness):
    """functionCall/contracts/external_call_value.sol

    Original test used 1-ether and 11-ether payments, more than the AVM
    test accounts hold. Use small payments (1000 wei) instead.

    f() calls `this.g{value:10}(n)`: a real call through a copy of the
    program, so g sees msg.value == 10 as on EVM (upstream: 2 -> 10000, 2).
    """
    app = harness.compile_and_deploy("functionCall/contracts/external_call_value.sol")
    r = harness.call(app, "g(uint256)", 4, payment_wei=1000, extra_fee=5000)
    assert tuple(as_int(x) for x in r.abi_return) == (1000000, 4)
    r = harness.call(app, "f(uint256)", 2, payment_wei=100, extra_fee=5000)
    assert tuple(as_int(x) for x in r.abi_return) == (10000, 2)

def test_external_function(harness):
    app = harness.compile_and_deploy("functionCall/contracts/external_function.sol")
    # test(uint256,uint256): 2, 3 -> 9, 3
    r = harness.call(app, "test(uint256,uint256)", 2, 3)
    assert tuple(as_int(x) for x in r.abi_return) == (9, 3)

def test_external_public_override(harness):
    app = harness.compile_and_deploy("functionCall/contracts/external_public_override.sol")
    # f() -> 2
    assert as_int(harness.call(app, "f()").abi_return) == 2
    # g() -> 2
    assert as_int(harness.call(app, "g()").abi_return) == 2

def test_failed_create(harness):
    # By design, a compile error: new C{salt: ...}(...) (CREATE2): AVM application ids are assigned by the chain.
    with pytest.raises(CompileError, match=r"\(CREATE2\) is not supported"):
        harness.compile_and_deploy('functionCall/contracts/failed_create.sol')

def test_file_level_call_via_module(harness):
    app = harness.compile_and_deploy("functionCall/contracts/file_level_call_via_module.sol")
    # f() -> 7, 3
    r = harness.call(app, "f()")
    assert tuple(as_int(x) for x in r.abi_return) == (7, 3)

@pytest.mark.xfail(reason="by-design AVM divergence: the `{gas: N}` call option "
                   "has no AVM analogue and is dropped, so `outOfGas()` (h.setFlag{gas: 2}()) succeeds where "
                   "EVM runs out of gas", strict=True, raises=UnexpectedSuccess)
def test_gas_and_value_basic(harness):
    app = harness.compile_and_deploy("functionCall/contracts/gas_and_value_basic.sol", fund_wei=20, postinit_inner_txns=4)
    # sendAmount(5) forwards 5 to the helper; helper.getBalance returns its
    # total balance (helper MBR + forwarded value). On EVM the result is 5;
    # on AVM we verify the helper received ≥5 microalgos.
    r = harness.call(app, "sendAmount(uint256)", 5)
    assert as_int(r.abi_return) >= 5
    # outOfGas() -> FAILURE on EVM: `setFlag{gas: 2}()` runs out of gas. AVM
    # evaluates and drops the gas option without a divergence gate.
    harness.call(app, "outOfGas()", expect_revert=True)
    # checkState() — verify it returns.
    r = harness.call(app, "checkState()")

def test_mapping_array_internal_argument(harness):
    app = harness.compile_and_deploy('functionCall/contracts/mapping_array_internal_argument.sol')
    r = harness.call(app, 'set(uint8,uint8,uint8,uint8,uint8)', 1, 21, 22, 42, 43)
    assert tuple(as_int(x) for x in r.abi_return) == (0, 0, 0, 0,)
    r = harness.call(app, 'get(uint8)', 1)
    assert tuple(as_int(x) for x in r.abi_return) == (21, 22, 42, 43,)
    r = harness.call(app, 'set(uint8,uint8,uint8,uint8,uint8)', 1, 10, 30, 11, 31)
    assert tuple(as_int(x) for x in r.abi_return) == (21, 22, 42, 43,)
    r = harness.call(app, 'get(uint8)', 1)
    assert tuple(as_int(x) for x in r.abi_return) == (10, 30, 11, 31,)

def test_mapping_internal_argument(harness):
    app = harness.compile_and_deploy("functionCall/contracts/mapping_internal_argument.sol")
    # set(uint8,uint8,uint8): 1, 21, 42 -> 0, 0
    r = harness.call(app, "set(uint8,uint8,uint8)", 1, 21, 42)
    assert tuple(as_int(x) for x in r.abi_return) == (0, 0)
    # get(uint8): 1 -> 21, 42
    r = harness.call(app, "get(uint8)", 1)
    assert tuple(as_int(x) for x in r.abi_return) == (21, 42)
    # set(uint8,uint8,uint8): 1, 10, 11 -> 21, 42
    r = harness.call(app, "set(uint8,uint8,uint8)", 1, 10, 11)
    assert tuple(as_int(x) for x in r.abi_return) == (21, 42)
    # get(uint8): 1 -> 10, 11
    r = harness.call(app, "get(uint8)", 1)
    assert tuple(as_int(x) for x in r.abi_return) == (10, 11)

def test_mapping_internal_return(harness):
    app = harness.compile_and_deploy("functionCall/contracts/mapping_internal_return.sol")
    # g() -> 0, 42, 0, 0, 84, 21
    r = harness.call(app, "g()")
    assert tuple(as_int(x) for x in r.abi_return) == (0, 42, 0, 0, 84, 21)
    # h() -> 0, 42, 0, 0, 84, 17
    r = harness.call(app, "h()")
    assert tuple(as_int(x) for x in r.abi_return) == (0, 42, 0, 0, 84, 17)

def test_member_accessors(harness):
    app = harness.compile_and_deploy("functionCall/contracts/member_accessors.sol")
    # data() -> 8
    assert as_int(harness.call(app, "data()").abi_return) == 8
    # name() -> "Celina"
    r = harness.call(app, "name()")
    assert bytes(r.abi_return) == b"Celina"
    # a_hash() -> 0xa91eddf639b0b768929589c1a9fd21dcb0107199bdd82e55c5348018a1572f52
    r = harness.call(app, "a_hash()")
    assert as_int(r.abi_return) == 76495408746680389550338499638379293609691976073007980668405434357245214666578
    # an_address() -> 0x1337
    assert as_int(harness.call(app, "an_address()").abi_return) == 4919
    # super_secret_data() -> FAILURE: an internal state variable has no getter.
    harness.call_raw(app, arc4_selector("super_secret_data()"), expect_revert=RawRevert(b""))

def test_multiple_functions(harness):
    app = harness.compile_and_deploy("functionCall/contracts/multiple_functions.sol")
    # a() -> 0
    assert as_int(harness.call(app, "a()").abi_return) == 0
    # b() -> 1
    assert as_int(harness.call(app, "b()").abi_return) == 1
    # c() -> 2
    assert as_int(harness.call(app, "c()").abi_return) == 2
    # f() -> 3
    assert as_int(harness.call(app, "f()").abi_return) == 3
    # i_am_not_there() -> FAILURE
    harness.call_raw(app, arc4_selector("i_am_not_there()"), expect_revert=RawRevert(b""))

def test_multiple_return_values(harness):
    app = harness.compile_and_deploy("functionCall/contracts/multiple_return_values.sol")
    # run(bool,uint256): true, 0xcd -> 0xcd, true, 0
    r = harness.call(app, "run(bool,uint256)", True, 205)
    assert tuple(r.abi_return) == (0xcd, True, 0)

def test_named_args(harness):
    app = harness.compile_and_deploy("functionCall/contracts/named_args.sol")
    # b() -> 123
    assert as_int(harness.call(app, "b()").abi_return) == 123
    # c() -> 123
    assert as_int(harness.call(app, "c()").abi_return) == 123

def test_named_args_overload(harness):
    app = harness.compile_and_deploy("functionCall/contracts/named_args_overload.sol")
    # call(uint256): 0 -> 0
    assert as_int(harness.call(app, "call(uint256)", 0).abi_return) == 0
    # call(uint256): 1 -> 1
    assert as_int(harness.call(app, "call(uint256)", 1).abi_return) == 1
    # call(uint256): 2 -> 3
    assert as_int(harness.call(app, "call(uint256)", 2).abi_return) == 3
    # call(uint256): 3 -> 6
    assert as_int(harness.call(app, "call(uint256)", 3).abi_return) == 6
    # call(uint256): 4 -> 8
    assert as_int(harness.call(app, "call(uint256)", 4).abi_return) == 8
    # call(uint256): 5 -> 500
    assert as_int(harness.call(app, "call(uint256)", 5).abi_return) == 500

@pytest.mark.xfail(reason="by design: a typed interface call to a precompile address is a compile error — precompiles have no ABI methods on AVM", raises=CompileError, strict=True)
def test_precompile_extcodesize_check(harness):
    app = harness.compile_and_deploy('functionCall/contracts/precompile_extcodesize_check.sol')
    r = harness.call(app, 'testHighLevel()')
    assert r.abi_return is True
    r = harness.call(app, 'testLowLevel()')
    assert as_int(r.abi_return) == 0xc76596d400000000000000000000000000000000000000000000000000000000
    harness.call(app, 'testHighLevel2()', expect_revert=True)

@pytest.mark.xfail(strict=True, reason="by design (docs/src/content/docs/evm/, selectors including returns): the ARC4 "
    "selector includes the return type, so ShortReturn.f() (bytes32) has no route on LongReturn (uint[20]) "
    "and the call aborts; EVM ignores the extra return data.", raises=UnexpectedRevert)
def test_return_size_bigger_than_expected(harness):
    app = harness.compile_and_deploy('functionCall/contracts/return_size_bigger_than_expected.sol')
    assert as_int(harness.call(app, 'test()').abi_return) == 0x20

@pytest.mark.xfail(strict=True, reason="by design (docs/src/content/docs/evm/, selectors including returns): the ARC4 "
    "selector includes the return type, so the caller's interface method has no route on the callee, "
    "which declares a different return type, and the call aborts.", raises=UnexpectedRevert)
def test_return_size_shorter_than_expected(harness):
    app = harness.compile_and_deploy('functionCall/contracts/return_size_shorter_than_expected.sol')
    assert as_int(harness.call(app, 'test()').abi_return) == 0x0500

def test_return_size_shorter_than_expected_evm_version_after_homestead(harness):
    app = harness.compile_and_deploy("functionCall/contracts/return_size_shorter_than_expected_evm_version_after_homestead.sol", via_yul_behavior=True)
    # test() -> FAILURE
    harness.call(app, "test()", expect_revert=RawRevert(b""))

def test_send_zero_ether(harness):
    app = harness.compile_and_deploy("functionCall/contracts/send_zero_ether.sol", fund_wei=20)
    # s() -> true
    r = harness.call(app, "s()")
    assert bool(as_int(r.abi_return)) is True

def test_transaction_status(harness):
    app = harness.compile_and_deploy("functionCall/contracts/transaction_status.sol")
    # f() ->
    harness.call(app, "f()")
    # (void return — call succeeding is the assertion)
    # g() -> FAILURE
    harness.call(app, "g()", expect_revert=RawRevert(b""))
    # h() -> FAILURE, hex"4e487b71", 0x01
    harness.call(app, "h()", expect_revert=Panic(0x01))

def test_value_test(harness):
    """functionCall/contracts/value_test.sol — msg.value on AVM is the
    payment amount in microalgos. 1 ether (= 10^18 microalgos) would
    overdraw the test account, so we substitute a representative amount."""
    app = harness.compile_and_deploy("functionCall/contracts/value_test.sol")
    assert as_int(harness.call(app, "f()", payment_wei=10_000).abi_return) == 10_000
    assert as_int(harness.call(app, "f()", payment_wei=1).abi_return) == 1
