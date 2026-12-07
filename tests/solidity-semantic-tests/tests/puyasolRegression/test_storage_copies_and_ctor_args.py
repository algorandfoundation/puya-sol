"""Storage copies and constructor arguments. Expected values are solc 0.8.34's (legacy
and via-IR on py-evm)."""

import pytest

from framework.compile import CompileError
from framework.revert import Panic

C = "puyasolRegression/contracts/"
BIG = dict(budget_pool=8, extra_fee=60_000)


def value(harness, app, signature, *args, **kw):
    r = harness.call(app, signature, *args, **kw)
    return r.abi_return


def reverts(harness, app, signature, *args, **kw):
    """A dirty enum or bool word in storage: the enum range check (solc's panic 0x21)."""
    harness.call(app, signature, *args, expect_revert=Panic(0x21), **kw)


@pytest.mark.parametrize("via_ir", [False, True], ids=["legacy", "via-ir"])
def test_storage_copies(harness, via_ir):
    art = harness.compile(C + "wide_struct_storage_copies.sol", via_yul_behavior=via_ir)
    # An array of 100-word structs (past one storage page) copied to memory
    big = harness.deploy(art, "VBig", fund_wei=5_000_000)
    value(harness, big, "fill(uint256)", 1000, **BIG)
    value(harness, big, "fill(uint256)", 2000, **BIG)
    assert list(value(harness, big, "t()", simulate=True, **BIG)) == [2027, 2028, 2091, 2092, 2099]
    # A huge static array member of a storage struct
    huge = harness.deploy(art, "VHuge", fund_wei=5_000_000)
    value(harness, huge, "put(uint256,uint256)", 2**39 + 5, 77)
    assert list(value(harness, huge, "get(uint256)", 2**39 + 5)) == [77, 78]


@pytest.mark.parametrize("via_ir", [False, True], ids=["legacy", "via-ir"])
def test_dirty_enum_and_bool_storage(harness, via_ir):
    """An out-of-range enum read from storage panics (0x21) on every path; a
    bool lane holding 3 copies to memory as 1."""
    art = harness.compile(C + "wide_struct_storage_copies.sol", via_yul_behavior=via_ir)
    app = harness.deploy(art, "VDirty", fund_wei=5_000_000)
    value(harness, app, "poke()", budget_pool=4)
    for fn in ("copyK", "getS", "emitS", "stoSto", "cmpOnly", "enumCopy", "pc"):
        reverts(harness, app, fn + "()", budget_pool=4, simulate=True)
    assert value(harness, app, "boolLane()", budget_pool=4, simulate=True) == 1
    assert value(harness, app, "boolTyped()", budget_pool=4, simulate=True) == 1


@pytest.mark.parametrize("via_ir", [False, True], ids=["legacy", "via-ir"])
def test_constructor_memory_argument_shared_with_base(harness, via_ir):
    art = harness.compile(C + "forwarded_ctor_memory_args.sol", via_yul_behavior=via_ir)
    k1 = harness.deploy(art, "K1", ctor_args=[[5, 6]], fund_wei=1_000_000)
    assert value(harness, k1, "got()") == 446
    k2 = harness.deploy(art, "K2", ctor_args=[[8, 9]], fund_wei=1_000_000)
    assert value(harness, k2, "got()") == 558
    fac = harness.deploy(art, "Fac", fund_wei=10_000_000)
    assert value(harness, fac, "make()", extra_fee=60_000) == 447


def test_ensure_budget_reaches_library_and_free_functions(harness):
    teal = lambda args: harness.compile(C + "budget_names.sol", extra_args=args) \
        .by_contract["VBud"]["approval_teal"].read_text()
    plain = teal([])
    assert "OpcodeBudget" not in plain
    for name in ("freeLoop", "libLoop", "freeLoop(uint256)"):
        assert "OpcodeBudget" in teal(["--ensure-budget", name + ":3000"]), name


@pytest.mark.parametrize("args, message", [
    (["--contract-abi", "evm", "--delegatable", "--delegate-calls", "--link-library", "NoSuchLib"], "names no library"),
    (["--contract-abi", "evm", "--delegatable", "--delegate-calls", "--link-library", "VBud"], "names no library"),
    (["--delegatable-children"], "requires --delegatable"),
    (["--xchain-placeholder", "0x" + "11" * 20], "requires --xchain-template"),
    (["--contract-abi", "evm", "--evm-calldata-routes"], "applies to --contract-abi arc4"),
])
def test_ignored_flag_combinations_are_errors(harness, args, message):
    with pytest.raises(CompileError, match=message):
        harness.compile(C + "budget_names.sol", extra_args=args)
