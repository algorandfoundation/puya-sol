"""Storage-slot facts read from solc. Expected values are solc 0.8.37's (legacy and via-IR)."""
import pytest
from framework.values import as_int

CONTRACTS = "puyasolRegression/contracts/solc_slot_facts.sol"


def test_reassigned_slot_parameter_is_not_the_callers_constant(harness):
    """`_w(0, …)` reassigns its slot parameter (in Solidity, or in the assembly) before `sstore`: typed reads of the
    struct word see the write."""
    app = harness.compile_and_deploy(CONTRACTS, contract_name="SlotParam")
    app.call("set(uint256,uint256)", 5, 11)
    app.call("set2(uint256,uint256)", 6, 12)
    assert as_int(app.call("b(uint256)", 5).abi_return) == 11
    assert as_int(app.call("b(uint256)", 6).abi_return) == 12


def test_narrow_slot_arithmetic_wraps_at_its_width(harness):
    app = harness.compile_and_deploy(CONTRACTS, contract_name="NarrowSlot")
    app.call("f()")
    assert as_int(app.call("big(uint256)", 3).abi_return) == 7


@pytest.mark.parametrize("via_ir", [False, True], ids=["legacy", "via-ir"])
def test_yul_memory_outside_named_territory_keeps_the_layout(harness, via_ir):
    """Assembly below a named dynamic array's base, through a mask or past its length can reach a neighbour: the
    frame keeps the EVM layout. Scratch-only assembly (keccak of [0, 0x40)) does not observe it."""
    app = harness.compile_and_deploy(CONTRACTS, contract_name="YulMemoryTerritory", via_yul_behavior=via_ir)
    assert as_int(app.call("below()").abi_return) == 5
    assert as_int(app.call("masked()").abi_return) == 1
    # Past a dynamic object's length lies its neighbour (EVM: 7, 9).
    assert as_int(app.call("readNeighbour()").abi_return) == 7
    assert as_int(app.call("writeNeighbour()").abi_return) == 9
    assert as_int(app.call("safeRead()").abi_return) == 7
    h, r = app.call("scratch(uint256)", 7).abi_return
    assert bytes(h).hex() == "dc686ec4a0ff239c70e7c7c36e8f853eced3bc8618f48d2b816da2a74311237e" and as_int(r) == 7


@pytest.mark.parametrize("via_ir", [False, True], ids=["legacy", "via-ir"])
def test_scratch_only_yul_writes_leave_allocations_zeroed(harness, via_ir):
    app = harness.compile_and_deploy(CONTRACTS, contract_name="ScratchWrites", via_yul_behavior=via_ir)
    assert [as_int(v) for v in app.call("fresh()").abi_return] == [0, 0, 6406]
