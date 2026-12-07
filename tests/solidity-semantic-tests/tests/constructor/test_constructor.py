"""Tests for the constructor category."""
import pytest

from framework import as_int
from framework.compile import CompileError
from framework.evm import EVM, evm_call, replay_expectation_lines, setup_frames
from framework.call import UnexpectedRevert


def test_arrays_in_constructors(harness):
    """constructor/contracts/arrays_in_constructors.sol

    `new Main(s, x)` with a dynamic-array ctor arg: the child's ctor writes a
    box-stored array, so the child defers ALL init to __postInit; the caller
    must make the SAME decision (SourceAnalysis::needsPostInit — was a drifted local
    msg.*-only copy) and ARC4-encode the aggregate arg. The future child's box
    ref is auto-discovered by the harness's populate-on-retry (deterministic
    app ids between simulate and submit). extra_fee: create+fund+pay+postInit
    + two getter calls ≈ 7 txns of min-fee, above the default 5x headroom.
    """
    app = harness.compile_and_deploy('constructor/contracts/arrays_in_constructors.sol')
    r = harness.call(app, 'f(uint256,address[])', 7, 0x40, 10, 1, 2, 3, 4, 5, 6, 7, 8, 9, 10,
                     extra_fee=20000)
    assert as_int(r.abi_return[0]) == 7
    # ch = m_s[7] = address(8): AVM account form = 32-byte BE of 8 (algosdk
    # returns the base32 address string; decode to the public key).
    from algosdk.encoding import decode_address
    assert int.from_bytes(decode_address(r.abi_return[1]), 'big') == 8

def test_base_constructor_arguments(harness):
    app = harness.compile_and_deploy("constructor/contracts/base_constructor_arguments.sol")
    # getA() -> 49
    assert as_int(harness.call(app, "getA()").abi_return) == 49

def test_bytes_in_constructors_packer(harness):
    app = harness.compile_and_deploy('constructor/contracts/bytes_in_constructors_packer.sol')
    # Every expectation line with solc's calldata, under the EVM ABI.
    evm = harness.compile_and_deploy("constructor/contracts/bytes_in_constructors_packer.sol", extra_args=EVM)
    replay_expectation_lines(harness, evm, [
        ("f(uint256,bytes)", (7, 0x40, 78, "abcdefghijklmnopqrstuvwxyzabcdef", "ghijklmnopqrstuvwxyzabcdefghijkl",
         "mnopqrstuvwxyz"), (7, "h")),
    ], extra_fee=100_000, budget_pool=12)

def test_bytes_in_constructors_unpacker(harness):
    s = b"abcdefghijklmnopqrstuvwxyzabcdefghijklmnopqrstuvwxyzabcdefghijklmnopqrstuvwxyz"
    app = harness.compile_and_deploy(
        "constructor/contracts/bytes_in_constructors_unpacker.sol",
        ctor_args=[7, s],
    )
    assert as_int(harness.call(app, "m_x()").abi_return) == 7
    assert bytes(harness.call(app, "m_s()").abi_return) == s

def test_callvalue_check(harness):
    # By design, a compile error: type(C).creationCode: EVM bytecode does not describe the AVM application.
    with pytest.raises(CompileError, match=r"type\(C\)\.creationCode"):
        harness.compile_and_deploy('constructor/contracts/callvalue_check.sol')

def test_constructor_arguments_external(harness):
    app = harness.compile_and_deploy(
        "constructor/contracts/constructor_arguments_external.sol",
        ctor_args=[b"abc", True],
    )
    assert harness.call(app, "getFlag()").abi_return is True
    assert bytes(harness.call(app, "getName()").abi_return) == b"abc"

def test_constructor_arguments_internal(harness):
    app = harness.compile_and_deploy("constructor/contracts/constructor_arguments_internal.sol")
    # getFlag() -> true
    r = harness.call(app, "getFlag()")
    assert bool(as_int(r.abi_return)) is True
    # getName() -> "abc"
    r = harness.call(app, "getName()")
    assert bytes(r.abi_return) == b"abc"

def test_constructor_function_argument(harness):
    app = harness.compile_and_deploy("constructor/contracts/constructor_function_argument.sol", ctor_args=[0xfdd67305928fcac8d213d1e47bfa6165cd0b87b946644cd0000000000000000])
    # constructor-only test — deployment succeeding is the assertion

@pytest.mark.xfail(reason="C.f() creates D, whose constructor calls the function pointer `this.sixteen`: a call "
    "back into C while C is still running, which the AVM rejects ('attempt to re-enter'); --reentrant-calls emulates "
    "it (test_constructor_function_complex_reentrant).", strict=True, raises=UnexpectedRevert)
def test_constructor_function_complex(harness):
    app = harness.compile_and_deploy("constructor/contracts/constructor_function_complex.sol", contract_name="C")
    assert as_int(harness.call(app, "f()", extra_fee=20000).abi_return) == 16


def test_constructor_function_complex_reentrant(harness):
    """--reentrant-calls: `new D(this.sixteen)` is a call-out of C like any call, so the constructor's call back runs
    in C's frame application: solc's 16."""
    artifacts = harness.compile("constructor/contracts/constructor_function_complex.sol",
                                extra_args=[*EVM, "--delegatable", "--delegate-calls", "--reentrant-calls"])
    app = harness.deploy(artifacts, "C", fund_wei=20_000_000)
    setup_frames(harness, app)
    assert evm_call(harness, app, "f()", [], ("uint256",), extra_fee=600_000, budget_pool=15) == (16,)



def test_constructor_static_array_argument(harness):
    app = harness.compile_and_deploy(
        "constructor/contracts/constructor_static_array_argument.sol",
        ctor_args=[1, [2, 3, 4]],
    )
    # a() -> 1
    assert as_int(harness.call(app, "a()").abi_return) == 1
    # b(uint256): 0 -> 2
    assert as_int(harness.call(app, "b(uint256)", 0).abi_return) == 2
    # b(uint256): 1 -> 3
    assert as_int(harness.call(app, "b(uint256)", 1).abi_return) == 3
    # b(uint256): 2 -> 4
    assert as_int(harness.call(app, "b(uint256)", 2).abi_return) == 4

def test_evm_exceptions_in_constructor_call_fail(harness):
    app = harness.compile_and_deploy("constructor/contracts/evm_exceptions_in_constructor_call_fail.sol")
    # testIt() ->
    harness.call(app, "testIt()")
    # (void return — call succeeding is the assertion)
    # test() -> 2
    assert as_int(harness.call(app, "test()").abi_return) == 2

def test_function_usage_in_constructor_arguments(harness):
    app = harness.compile_and_deploy("constructor/contracts/function_usage_in_constructor_arguments.sol")
    # getA() -> 2
    assert as_int(harness.call(app, "getA()").abi_return) == 2

def test_functions_called_by_constructor(harness):
    app = harness.compile_and_deploy("constructor/contracts/functions_called_by_constructor.sol")
    # getName() -> "abc"
    r = harness.call(app, "getName()")
    assert bytes(r.abi_return) == b"abc"

def test_functions_called_by_constructor_through_dispatch(harness):
    app = harness.compile_and_deploy("constructor/contracts/functions_called_by_constructor_through_dispatch.sol")
    # getName() -> "def\x00\x00\x00"
    r = harness.call(app, "getName()")
    assert bytes(r.abi_return) == b"def\x00\x00\x00"

def test_inline_member_init_inheritence_without_constructor(harness):
    app = harness.compile_and_deploy("constructor/contracts/inline_member_init_inheritence_without_constructor.sol")
    # getBMember() -> 5
    assert as_int(harness.call(app, "getBMember()").abi_return) == 5
    # getDMember() -> 6
    assert as_int(harness.call(app, "getDMember()").abi_return) == 6

def test_no_callvalue_check(harness):
    # By design, a compile error: new C{salt: ...}(...) (CREATE2): AVM application ids are assigned by the chain.
    with pytest.raises(CompileError, match=r"\(CREATE2\) is not supported"):
        harness.compile_and_deploy("constructor/contracts/no_callvalue_check.sol", fund_wei=1000)

def test_order_of_evaluation(harness):
    app = harness.compile_and_deploy("constructor/contracts/order_of_evaluation.sol")
    # g() -> 0x20, 4, 1, 3, 2, 4
    r = harness.call(app, "g()")
    assert [as_int(x) for x in r.abi_return] == [1, 3, 2, 4]

def test_payable_constructor(harness):
    app = harness.compile_and_deploy("constructor/contracts/payable_constructor.sol", fund_wei=27)
    # constructor-only test — deployment succeeding is the assertion

def test_state_variable_initialization(harness):
    app = harness.compile_and_deploy("constructor/contracts/state_variable_initialization.sol")
    # i() -> 2
    assert as_int(harness.call(app, "i()").abi_return) == 2
    # k() -> 0
    assert as_int(harness.call(app, "k()").abi_return) == 0

def test_store_function_in_constructor(harness):
    app = harness.compile_and_deploy("constructor/contracts/store_function_in_constructor.sol")
    # use(uint256): 3 -> 6
    assert as_int(harness.call(app, "use(uint256)", 3).abi_return) == 6
    # result_in_constructor() -> 4
    assert as_int(harness.call(app, "result_in_constructor()").abi_return) == 4

def test_store_function_in_constructor_packed(harness):
    app = harness.compile_and_deploy("constructor/contracts/store_function_in_constructor_packed.sol")
    # use(uint16): 3 -> 0xfff9
    assert as_int(harness.call(app, "use(uint16)", 3).abi_return) == 65529
    # result_in_constructor() -> 0xfffb
    assert as_int(harness.call(app, "result_in_constructor()").abi_return) == 65531
    # other() -> 0x1fff
    assert as_int(harness.call(app, "other()").abi_return) == 8191

def test_store_internal_unused_function_in_constructor(harness):
    app = harness.compile_and_deploy("constructor/contracts/store_internal_unused_function_in_constructor.sol")
    # t() -> 7
    assert as_int(harness.call(app, "t()").abi_return) == 7

def test_store_internal_unused_library_function_in_constructor(harness):
    app = harness.compile_and_deploy("constructor/contracts/store_internal_unused_library_function_in_constructor.sol")
    # t() -> 7
    assert as_int(harness.call(app, "t()").abi_return) == 7

def test_transient_state_variable_initialization(harness):
    app = harness.compile_and_deploy("constructor/contracts/transient_state_variable_initialization.sol")
    # f() -> 100
    assert as_int(harness.call(app, "f()").abi_return) == 100


def test_new_child_value_funds_once(harness):
    """constructor/contracts/new_child_value_probe.sol

    CUSTOM regression guard (NOT vendored). `new Child{value: N}()` where the
    child ctor reads msg.value (postInit route) must transfer N exactly once.
    Before the fix the fund pay bundled MBR+N AND the [pay(N), __postInit]
    group paid N again — the child's balance was MBR + 2N (verified 2_000_000
    for N=500_000). msg.value inside the ctor reads the postInit-group pay.
    AVM expectation: balance = the creator's funding + N, seenValue = N. The
    funding (Costs the escrow pays): an account's minimum balance 100_000, the
    page box of its one declared word 2_500 + 400 * (32 + 32) = 28_100, and
    the 4_000_000 allowance; it creates nothing.
    """
    app = harness.compile_and_deploy(
        "constructor/contracts/new_child_value_probe.sol", fund_wei=8_000_000)
    r = harness.call(app, "deploy()", extra_fee=10_000).abi_return
    assert as_int(r[0]) == 500_000, f"child saw msg.value {as_int(r[0])}"
    assert as_int(r[1]) == 100_000 + 28_100 + 4_000_000 + 500_000, \
        f"child balance {as_int(r[1])} != funding + value"
