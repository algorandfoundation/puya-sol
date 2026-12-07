"""Assembly that reads and writes storage at a slot named by a Yul local. A local assigned once from a constant, from
another such local or from an expression over them (`let slot := CONST`, `let next := add(slot, 1)`) is a slot known
at compile time; the typed mapping beside it keeps its own entries. These numbers are no declared state variable's
slot, so --storage-hash sha256, under which one can be a slot solc derives with keccak256, refuses them. Expectations:
solc 0.8.38 on an EVM."""
import pytest

from framework.compile import CompileError, compile_sol
from framework.dual import dual_call

UINT256 = ("uint256",)

YUL_CONSTANT_SLOT_ALIAS = (  # signature, arguments, result types, results
    ("setOwner(uint256)", (11,), UINT256, (11,)),
    ("owner()", (), UINT256, (11,)),
    ("setNext(uint256)", (12,), UINT256, (12,)),
    ("next()", (), UINT256, (12,)),
    ("owner()", (), UINT256, (11,)),
    ("setTagged(uint256)", (13,), UINT256, (13,)),
    ("tagged()", (), UINT256, (13,)),
    ("setLiteral(uint256)", (14,), UINT256, (14,)),
    ("literal()", (), UINT256, (14,)),
    ("setBalance(uint256,uint256)", (170, 15), UINT256, (15,)),
    ("balances(uint256)", (170,), UINT256, (15,)),
    ("owner()", (), UINT256, (11,)),
    ("next()", (), UINT256, (12,)),
    ("tagged()", (), UINT256, (13,)),
    ("literal()", (), UINT256, (14,)),
)


SOURCE = "puyasolRegression/contracts/yul_constant_slot_alias.sol"


def test_yul_constant_slot_alias(harness, profile):
    artifact = harness.compile(SOURCE, via_yul_behavior=True, extra_args=["--contract-abi", profile])
    app = harness.deploy(artifact, "YulConstantSlotAlias")
    wrong = []
    for sig, args, kinds, values in YUL_CONSTANT_SLOT_ALIAS:
        try:
            got = dual_call(harness, app, profile, sig, args, kinds)
        except Exception as error:  # the harness raises on another outcome than the row's
            got = f"{type(error).__name__}: {error}"[:300]
        if got != values:
            wrong.append((sig, args, got, values))
    assert not wrong, (len(wrong), wrong[:20])


def test_constant_slots_are_refused_under_sha256(harness, tmp_path):
    with pytest.raises(CompileError, match="no state variable is declared at"):
        compile_sol(harness.resolve_sol_path(SOURCE), tmp_path / "out", extra_args=["--storage-hash", "sha256"])
