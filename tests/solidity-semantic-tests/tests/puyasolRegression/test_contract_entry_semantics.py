"""Contract entry semantics. Expected values are solc 0.8.37's (legacy and via-IR)."""
import pytest
from framework.dual import compile_source
from framework.evm import evm_call, setup_frames
from framework.values import as_int, as_signed_int
from framework.revert import Check, Trap

CONTRACTS = "puyasolRegression/contracts/contract_entry_semantics.sol"
REENTRANT = ["--contract-abi", "evm", "--delegatable", "--delegate-calls", "--reentrant-calls"]


@pytest.mark.parametrize("via_ir,expected", [(False, (2, 205, -21, 11, 0, 18)), (True, (1, 105, -7, 0, 0, 12))],
                         ids=["legacy", "via-ir"])
def test_modifier_placeholder_sees_body_parameter_writes(harness, via_ir, expected):
    """Legacy: a parameter the body writes reaches the next `_` (one slot); via-IR: each `_` gets the argument."""
    artifacts = harness.compile(CONTRACTS, via_yul_behavior=via_ir)
    app = harness.deploy(artifacts, "ModifierParams")
    got = (as_int(app.call("named(uint256)", 0).abi_return), as_int(app.call("narrow(uint8)", 5).abi_return),
           as_signed_int(app.call("signed(int16)", 0).abi_return), as_int(app.call("early(uint64,uint64)", 3, 4).abi_return),
           as_int(app.call("early(uint64,uint64)", 1, 2).abi_return))
    app.call("stored(uint256)", 3)
    assert got + (as_int(app.call("total()").abi_return),) == expected


def test_compat_router_keeps_value_on_unaliased_payable_method(harness):
    """--evm-calldata-routes: beside the EVM routes, the native ARC-4 call of the payable f() still takes value."""
    artifacts = harness.compile(CONTRACTS, extra_args=["--evm-calldata-routes"])
    app = harness.deploy(artifacts, "CompatPayable", fund_wei=1_000_000)
    assert as_int(app.call("f()", payment_wei=5_000).abi_return) == 5_000
    app.call("g()", payment_wei=5_000, expect_revert=Check('not payable'))


def test_arc4_receive_route_takes_value(harness):
    artifacts = harness.compile(CONTRACTS)
    app = harness.deploy(artifacts, "ReceiveRoute", fund_wei=1_000_000)
    harness.call_bare(app, payment_wei=5_000)
    assert as_int(app.call("hits()").abi_return) == 1
    app.call("g()", payment_wei=5_000, expect_revert=Check('not payable'))


def test_reserved_lifecycle_name_is_rejected(tmp_path):
    result, _, _ = compile_source(tmp_path, "contract C { uint x; function __postInit() public { x = 1; } }")
    assert result.returncode != 0
    assert "`__postInit` is reserved for puya-sol's construction routes" in result.stdout + result.stderr


def test_function_with_a_lifecycle_route_selector_is_rejected(tmp_path):
    """Under the EVM profile the construction routes share the calldata switch with the functions; as solc refuses two
    functions with one selector, a function whose selector is a construction route's is refused. f22469() and
    __postInit(uint240,int232,int80) are both 0x803a18c7."""
    source = """contract C {
        uint256 public total;
        constructor(uint240 a, int232 b, int80 c) { total = uint256(a) + uint256(uint232(b)) + uint256(uint80(c)); }
        function f22469() external returns (uint256) { return ++total; }
    }"""
    result, _, _ = compile_source(tmp_path, source, extra=("--contract-abi", "evm"))
    assert result.returncode != 0
    assert ("`f22469()` has the selector 0x803a18c7 of puya-sol's construction route "
            "`__postInit(uint240,int232,int80)`") in result.stdout + result.stderr


def test_overlay_constructor_self_calls_succeed_without_code(harness):
    artifacts = harness.compile(CONTRACTS, extra_args=REENTRANT)
    app = harness.deploy(artifacts, "OverlayCtorSelf", fund_wei=20_000_000)
    setup_frames(harness, app)
    assert evm_call(harness, app, "called()", (), ("bool",)) == (True,)
    assert evm_call(harness, app, "returned()") == (0,)
    assert evm_call(harness, app, "sent()", (), ("bool",)) == (True,)



def test_wrapped_nonpayable_guard_skips_internal_calls(harness):
    app = harness.deploy(harness.compile(CONTRACTS), "WrappedGuard", fund_wei=1_000_000)
    assert as_int(app.call("buy(uint8)", 3, payment_wei=5_000).abi_return) == 6 + 5_000
    app.call("price(uint8)", 3, payment_wei=5_000, expect_revert=Check('not payable'))
    assert as_int(app.call("price(uint8)", 3).abi_return) == 6
    assert as_int(app.call("total()").abi_return) == 6


def test_evm_profile_rejects_bare_and_non_noop_calls(harness):
    from algosdk import transaction
    from algosdk.error import AlgodHTTPError
    app = harness.deploy(harness.compile(CONTRACTS, extra_args=["--contract-abi", "evm"]), "EvmNoHandler")
    assert evm_call(harness, app, "f()") == (1,)
    harness.call_bare(app, expect_revert=Trap('invalid applicationargs index 0'))
    algod, account = harness.localnet.algod, harness.localnet.account
    txn = transaction.ApplicationOptInTxn(account.address, algod.suggested_params(), app.app_id)
    with pytest.raises(AlgodHTTPError, match="assert failed"):
        algod.send_transaction(txn.sign(account.private_key))
