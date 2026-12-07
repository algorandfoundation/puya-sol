"""Builder regressions.

Expectations are legacy and via-IR solc 0.8.34 on py-evm (they agree on every value below);
Is a documented hard failure where EVM reads the words.
"""
import pytest

from framework import as_int, lpad
from framework.deploy import DeployError
from framework.revert import Check

SOURCE = "puyasolRegression/contracts/builder_regressions.sol"
DELEGATE = "puyasolRegression/contracts/builder_regressions_delegate.sol"
RETURN = bytes.fromhex("151f7c75")


def ints(result):
    assert not result.reverted, result.fail_message
    value = result.abi_return
    return tuple(as_int(v) for v in value) if isinstance(value, (list, tuple)) else as_int(value)


def test_internal_and_root_halts_end_the_call(harness):
    """return() in internal library, free and internal functions answers as the entry."""
    app = harness.deploy(harness.compile(SOURCE), "InternalHalts")
    assert ints(harness.call(app, "libHalt(uint256)", 5)) == 15
    assert ints(harness.call(app, "freeHaltState(uint256)", 5)) == 35
    assert ints(harness.call(app, "counter()")) == 0
    assert ints(harness.call(app, "narrowEntry()")) == 15
    assert ints(harness.call(app, "pairViaInternal()")) == (11, 22)
    assert ints(harness.call(app, "boolFromInternal()")) == 2


def test_terminating_yul_helper_halts_from_an_internal_function(harness):
    """The region's offset is a runtime value."""
    app = harness.compile_and_deploy("puyasolRegression/contracts/builder_regressions_term.sol", "TermHalt")
    assert ints(harness.call(app, "viaTerm(uint256)", 11)) == 11
    assert ints(harness.call(app, "viaTerm(uint256)", 3)) == 8


def test_public_halt_reached_from_fallback_ends_the_call(harness):
    """The fallback's later code never runs; the raw region is the answer."""
    app = harness.deploy(harness.compile(SOURCE), "FallbackHalt")
    result = harness.call_raw(app, bytes.fromhex("deadbeef"))
    assert result.logs[-1] == RETURN + lpad(3)
    assert ints(harness.call(app, "later()")) == 0


@pytest.mark.parametrize("contract", ["BoundSlot", "ModSlot", "VirtSlot"])
def test_slot_parameter_constants_are_found(harness, contract):
    """Typed writes and Yul sload use the same storage model."""
    app = harness.deploy(harness.compile(SOURCE), contract)
    harness.call(app, "write()")
    assert ints(harness.call(app, "readAsm()")) == (4, 5)


@pytest.mark.parametrize("method,expected", [
    ("localIncWrite()", 90), ("localIncRead()", 7), ("localIncCompound()", 50), ("fixedValue()", 40),
    ("structInner()", 60), ("bytesElemRead()", 122), ("callOrder()", 312), ("falseRevert()", 0),
    ("dyn2()", 50), ("dyn2Read()", 8), ("fixed2()", 50),
])
def test_storage_paths_evaluate_the_base_first(harness, method, expected):
    """A later index's side effects run after the base key/index is evaluated."""
    app = harness.deploy(harness.compile(SOURCE), "KeyOrder")
    assert ints(harness.call(app, method)) == expected


def test_enum_constructor_argument_is_range_checked(harness):
    """EVM reverts the deployment for an out-of-range enum argument."""
    compiled = harness.compile(SOURCE)
    app = harness.deploy(compiled, "EnumCtor", ctor_args=[2])
    assert ints(harness.call(app, "e()")) == 2
    assert harness.call(app, "isC()").abi_return is True
    for bad in (3, 255):
        with pytest.raises(DeployError, match="__postInit failed: .*assert failed"):
            harness.deploy(compiled, "EnumCtor", ctor_args=[bad])


def test_constructor_delegatecall_deploys(harness):
    """The creator is rekeyed before the constructor, which can then delegatecall."""
    compiled = harness.compile(DELEGATE, extra_args=["--delegatable", "--delegate-calls"])
    impl = harness.deploy(compiled, "Impl")
    proxy = harness.deploy(compiled, "ProxyCtor", ctor_args=[impl.app_id.to_bytes(32, "big")],
                           fund_wei=2_000_000, postinit_inner_txns=8)
    assert ints(harness.call(proxy, "x()")) == 41
    assert ints(harness.call(impl, "x()")) == 0


@pytest.fixture
def self_value(harness):
    return harness.deploy(harness.compile("puyasolRegression/contracts/builder_regressions_value.sol"),
                          "SelfValueCheck", fund_wei=1_000_000, postinit_inner_txns=8)


@pytest.mark.parametrize("method", ["typed(uint256)", "viaPointer(uint256)"])
def test_typed_self_call_value_above_balance_reverts(harness, self_value, method):
    """EVM's CALL checks the balance before running the callee, even to self."""
    # address(this).balance is what the app can spend: the first self-call allocates the reused copy's slot box
    # (minimum balance), later ones reuse it, so the balance is steady from the second call on
    harness.call(self_value, method, 0, extra_fee=20_000)
    assert harness.call(self_value, method, 0, extra_fee=20_000).abi_return is True
    harness.call(self_value, method, 1, extra_fee=20_000, expect_revert=Check("call value exceeds balance"))


def test_self_balance_spellings_agree(harness, self_value):
    """address(this).balance, a stored self address, Yul balance(address()) and selfbalance() all agree."""
    assert harness.call(self_value, "spellings()").abi_return is True


@pytest.mark.parametrize("method,extra,expected", [
    ("low(uint256)", 0, (1, 0, 1, 0)), ("low(uint256)", 1, (0, 0, 0, 0)), ("low(uint256)", 2**200, (0, 0, 0, 0)),
    ("lowBare(uint256)", 0, (1, 0, 0)), ("lowBare(uint256)", 1, (0, 0, 0)),
    ("lowU64(uint64)", 0, (1, 1)), ("lowU64(uint64)", 1, (0, 0)), ("lowZero()", None, (1, 1)),
])
def test_low_level_self_call_value_above_balance_fails(harness, self_value, method, extra, expected):
    """(false, "") with empty return data and no callee run (solc 0.8.34 legacy and via-IR)."""
    args = () if extra is None else (extra,)
    assert ints(harness.call(self_value, method, *args, extra_fee=20_000)) == expected


@pytest.mark.parametrize("contract", ["InitSelf", "ArgSelf"])
def test_self_call_during_construction_reverts(harness, contract):
    """An initializer's or base argument's self-call finds no code (EVM: the deployment reverts)."""
    compiled = harness.compile(DELEGATE)
    with pytest.raises(DeployError) as excinfo:
        harness.deploy(compiled, contract, postinit_inner_txns=8)
    assert "unauthorized" not in str(excinfo.value)
    app = harness.deploy(compiled, "RuntimeSelf", postinit_inner_txns=8)
    assert ints(harness.call(app, "g()", extra_fee=20_000)) == 12


def test_delegate_copies_share_the_storage_format(harness):
    """Every copy reads the storage app's words through the one page format,
    raw-slot assembly included (EVM reads the same words: [10, 11, 12, 2, 11])."""
    from algosdk import encoding

    def address(app):
        return encoding.encode_address(bytes(24) + app.app_id.to_bytes(8, "big"))

    compiled = harness.compile("puyasolRegression/contracts/builder_regressions_upgrade.sol",
                               extra_args=["--delegatable", "--delegate-calls", "--evm-calldata-routes"])
    a, a2, b = (harness.deploy(compiled, name) for name in ("ImplA", "ImplA2", "ImplB"))
    proxy = harness.deploy(compiled, "UpgradeProxy")
    opts = dict(budget_pool=8, extra_fee=8000)
    harness.call(proxy, "upgrade(address)", address(a), budget_pool=4)
    harness.call(proxy, "set(uint256,uint256)", 1, 10, **opts)
    assert ints(harness.call(proxy, "get(uint256)", 1, **opts)) == (10, 11, 12, 2, 11)
    for impl in (a2, b):
        harness.call(proxy, "upgrade(address)", address(impl), budget_pool=4)
        assert ints(harness.call(proxy, "get(uint256)", 1, **opts)) == (10, 11, 12, 2, 11)


YUL = "puyasolRegression/contracts/builder_regressions_yul.sol"


def test_renamed_yul_locals_keep_solidity_names(harness):
    """solc renames the second `let i` to `i_1`; a Solidity `i_1` keeps its value."""
    app = harness.deploy(harness.compile(YUL), "YulNames")
    assert ints(harness.call(app, "col(uint256)", 42)) == 42
    assert ints(harness.call(app, "colRet()")) == 3
    assert ints(harness.call(app, "colFn(uint256)", 42)) == 5042
    assert ints(harness.call(app, "rec(uint256)", 5)) == 120


def test_try_success_variable_read_by_yul(harness):
    """A narrow try-success variable has its raw word for Yul."""
    compiled = harness.compile(YUL)
    seven = harness.deploy(compiled, "Seven")
    app = harness.deploy(compiled, "TryWord")
    target = seven.app_id.to_bytes(32, "big")
    opts = dict(extra_fee=20_000, extra_apps=[seven.app_id])
    assert ints(harness.call(app, "tc(address)", target, **opts)) == (7, 7)
    assert ints(harness.call(app, "tcDirty(address)", target, **opts)) == (511, 255)


def test_delegatable_delegatecall_needs_the_outcome_opt_in(tmp_path):
    """A failing delegated copy aborts instead of returning false (EVM: false, x == 2)."""
    import subprocess
    from pathlib import Path
    from framework.paths import COMPILER
    source = Path(__file__).parent / "contracts" / "builder_regressions_lowlevel.sol"
    base = [str(COMPILER), "--source", str(source), "--no-puya", "--delegatable", "--delegate-calls"]
    denied = subprocess.run(base + ["--output-dir", str(tmp_path / "a")], capture_output=True, text=True)
    assert denied.returncode != 0
    assert "--allow-divergence low-level-call-outcome" in denied.stdout + denied.stderr
    allowed = subprocess.run(base + ["--output-dir", str(tmp_path / "b"), "--allow-divergence",
                                     "low-level-call-outcome"], capture_output=True, text=True)
    assert allowed.returncode == 0, allowed.stdout + allowed.stderr


EMPTY = "puyasolRegression/contracts/builder_regressions_empty.sol"


@pytest.fixture
def empty_calls(harness):
    compiled = harness.compile(EMPTY, extra_args=["--delegatable", "--delegate-calls"])
    target = harness.deploy(compiled, "EmptyTarget")
    return compiled, target


@pytest.mark.parametrize("data", [b"", b"\x01"])
def test_runtime_empty_calldata_is_a_bare_call(harness, empty_calls, data):
    """calldata empty only at run time runs receive() (EVM: legacy and via-IR agree)."""
    compiled, target = empty_calls
    app = harness.deploy(compiled, "EmptySelf", fund_wei=1_000_000, postinit_inner_txns=8)
    to = target.app_id.to_bytes(32, "big")
    opts = dict(extra_fee=20_000, extra_apps=[target.app_id])
    step = (1, 0) if not data else (0, 1)

    def expect(n, scale=1):
        return (step[0] * n * scale, step[1] * n * scale)
    assert ints(harness.call(app, "go(byte[])", data, **opts)) == expect(1)
    assert ints(harness.call(app, "goValue(byte[],uint256)", data, 5, **opts)) == expect(2)
    assert ints(harness.call(app, "goDeleg(address,byte[])", app.app_id.to_bytes(32, "big"), data, **opts)) == expect(3)
    assert ints(harness.call(app, "goDeleg(address,byte[])", to, data, **opts)) == expect(13)
    assert ints(harness.call(app, "goAsm(address,byte[])", to, data, **opts)) == expect(23)


@pytest.mark.parametrize("data,expected", [(b"", ((0, 1), (10, 1))), (b"\x01", ((0, 1), (0, 11)))])
def test_runtime_empty_calldata_without_receive_runs_fallback(harness, empty_calls, data, expected):
    """No receive(): a bare call runs fallback() (the target's receive() when delegated)."""
    compiled, target = empty_calls
    app = harness.deploy(compiled, "FallbackOnly", postinit_inner_txns=8)
    opts = dict(extra_fee=20_000, extra_apps=[target.app_id])
    assert ints(harness.call(app, "go(byte[])", data, **opts)) == expected[0]
    assert ints(harness.call(app, "goDeleg(address,byte[])", target.app_id.to_bytes(32, "big"), data,
                             **opts)) == expected[1]


@pytest.mark.parametrize("data", [b"", b"\x01"])
def test_runtime_empty_self_call_during_construction_succeeds(harness, empty_calls, data):
    """During construction the call finds no code and succeeds without running anything."""
    compiled, _ = empty_calls
    app = harness.deploy(compiled, "EmptyCtor", ctor_args=[data], postinit_inner_txns=8)
    assert harness.call(app, "ok()").abi_return is True
    assert ints(harness.call(app, "fb()")) == 0


WIDE = "puyasolRegression/contracts/builder_regressions_wide.sol"


@pytest.mark.parametrize("profile", ["arc4", "evm"])
@pytest.mark.parametrize("method,expected", [
    ("go15(address)", 1240), ("go16(address)", 17315), ("go20(address)", 68610500), ("viaPointer(address)", 17315),
])
def test_typed_calls_with_more_than_15_parameters(harness, profile, method, expected):
    """ARC-4 packs parameters 15 and on into the last argument; the EVM profile sends one ABI body
    (EVM: solc 0.8.34 via-IR, optimized; legacy is stack too deep)."""
    from framework.dual import invoke
    compiled = harness.compile(WIDE, extra_args=["--contract-abi", "evm"] if profile == "evm" else [])
    wide = harness.deploy(compiled, "Wide")
    caller = harness.deploy(compiled, "WideCaller")
    assert invoke(harness, caller, profile, method, (wide.app_id.to_bytes(32, "big"),)) == (expected,)


def test_typed_self_call_with_20_parameters(harness):
    """The same packing through a self-call copy."""
    app = harness.deploy(harness.compile(WIDE), "Wide", fund_wei=1_000_000, postinit_inner_txns=8)
    assert ints(harness.call(app, "selfGo()", extra_fee=20_000)) == 68610500
