"""Promotion and conservative scratch lowering must preserve the same effects."""
import pytest
from framework import as_int
from framework.revert import Panic


CASES = [
    ("memory_sharing_rules", "MemorySharingRules", [
        ("throughPointer()", (), False),
        ("deleteThroughAlias()", (), False),
        ("cleanCopyReads()", (), False),
        ("structCtorAlias()", (), False),
        ("bytesThroughPointer()", (), False),
    ]),
    ("memory_codegen_values", "MemoryCodegenValues", [
        ("once()", (), False),
        ("evaluations()", (), False),
        ("zeros(uint256)", (17,), False),
        ("zeros(uint256)", (0,), True),
        ("strings(bytes,string)", (b"xyz", "uvw"), False),
        ("nested(bytes,string)", (b"xyz", "uvw"), False),
    ]),
    ("memory_reference_paths", "MemoryReferencePaths", [
        ("conditionalCast(bool)", (True,), False),
        ("castConditional(bool)", (False,), False),
        ("nestedAlias(bool)", (True,), False),
        ("indirect(bool)", (False,), False),
        ("indirect(bool)", (True,), False),
        ("selectedOnce(bool)", (True,), False),
    ]),
]


def compare_lowering(harness, source, contract, calls, via_ir):
    observations, programs = [], []
    for promote in (True, False):
        flags = [] if promote else ["--no-memory-promotion"]
        app = harness.compile_and_deploy(
            f"puyasolRegression/contracts/{source}.sol", contract,
            extra_args=flags, via_yul_behavior=via_ir)
        programs.append((harness.out_dir / f"{contract}.approval.bin").read_bytes())
        outcomes = []
        for signature, args, reverts in calls:
            result = harness.call(app, signature, *args, expect_revert=reverts)
            assert result.reverted == reverts
            # Logs include the encoded ABI return; getters also expose writes.
            outcomes.append((result.reverted, result.revert_data, result.logs))
        observations.append(outcomes)
    assert observations[0] == observations[1]
    return programs


@pytest.mark.needs_promotion("it compares the promoted program with the by-reference one")
@pytest.mark.parametrize("via_ir", [True], ids=["via-ir"])
@pytest.mark.parametrize("source,contract,calls", CASES, ids=[case[0] for case in CASES])
def test_promotion_preserves_references_and_effects(harness, source, contract, calls, via_ir):
    programs = compare_lowering(harness, source, contract, calls, via_ir)
    if source == "memory_sharing_rules":
        assert programs[0] != programs[1], "the conservative path must actually disable promotion"


@pytest.mark.parametrize("via_ir", [True], ids=["via-ir"])
def test_promotion_preserves_memory_observation(harness, via_ir):
    compare_lowering(harness, "memory_msize", "MemoryMsize", [
        ("initial()", (), False),
        ("movePointer(uint256)", (8192,), False),
        ("allocate(uint256,uint256)", (33, 0), False),
        ("allocate(uint256,uint256)", (2, 1), False),
        ("encode(uint256,uint256)", (55, 1), False),
        ("evaluationOrder(uint256)", (4095,), False),
    ], via_ir)


def test_oversized_memory_return_preserves_other_entrypoints(harness):
    app = harness.compile_and_deploy(
        "various/contracts/negative_stack_height.sol", "C")
    result = harness.call(app, "invoices(uint256)", 0)
    assert tuple(as_int(value) for value in result.abi_return) == (0, 0, 0, 0)
    # This static result exceeds the AVM value limit. Reject that call at its
    # value boundary without preventing deployment or unrelated entrypoints.
    assert harness.call(app, "nredit(uint256)", 0, expect_revert=Panic(0x41)).reverted
