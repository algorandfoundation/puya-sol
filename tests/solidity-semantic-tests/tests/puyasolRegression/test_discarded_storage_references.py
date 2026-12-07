"""A discarded expression whose type is a storage reference is taken as its slot: nothing is read, what the path
runs still runs, and a type that holds a mapping is no obstacle. Expected values: solc 0.8.38 on an EVM, legacy and
via-IR."""
import pytest

from framework.dual import compile_app, invoke
from framework.revert import ErrorString, Panic

PANIC = "panic"
MAX = (1 << 256) - 1


def run(harness, app, profile, steps):
    """Each step: (signature, arguments, expected); expected is the returned number, PANIC (an index out of bounds)
    or "revert" (the contract's `revert("boom")`)."""
    for signature, arguments, expected in steps:
        if expected in (PANIC, "revert"):
            invoke(harness, app, profile, signature, arguments,
                   reverts=Panic(0x32) if expected == PANIC else ErrorString("boom"))
        elif expected is None:
            invoke(harness, app, profile, signature, arguments, returns=())
        else:
            assert invoke(harness, app, profile, signature, arguments) == (expected,), (signature, arguments)


@pytest.fixture(params=[(via_ir, profile) for via_ir in (False, True) for profile in ("arc4", "evm")],
                ids=lambda p: ("via-ir" if p[0] else "legacy") + "-" + p[1])
def deployed(harness, request):
    via_ir, profile = request.param
    artifacts = compile_app(harness, "discarded_storage_references", via_ir, profile)
    return harness.deploy(artifacts, "DiscardedStorageReferences"), profile


def test_discarded_storage_reference_is_not_read(harness, deployed):
    app, profile = deployed
    run(harness, app, profile, [
        ("plain(uint256)", [3], 7),
        ("pointer(uint256)", [5], 7),
        ("wholeArray()", [], 0), ("fill(uint256)", [130], None), ("wholeArray()", [], 130),
    ])


def test_discarded_storage_reference_checks_its_indexes(harness, deployed):
    app, profile = deployed
    run(harness, app, profile, [
        ("element(uint256)", [1], 7), ("element(uint256)", [2], PANIC), ("element(uint256)", [MAX], PANIC),
        ("fixedElement(uint256)", [1], 7), ("fixedElement(uint256)", [2], PANIC),
        ("mappingElement(uint256)", [0], 7), ("mappingElement(uint256)", [1], PANIC),
        ("nestedMember(uint256)", [0], 7), ("nestedMember(uint256)", [1], PANIC),
        ("plainStruct(uint256)", [0], 7), ("plainStruct(uint256)", [1], PANIC),
        ("twoIndexes(uint256,uint256)", [0, 0], 7), ("twoIndexes(uint256,uint256)", [0, 1], PANIC),
        ("twoIndexes(uint256,uint256)", [1, 0], PANIC),
    ])


def test_discarded_storage_reference_runs_its_path(harness, deployed):
    app, profile = deployed
    run(harness, app, profile, [
        ("keyCall()", [], 1), ("keyCall()", [], 2), ("reset()", [], None),
        ("indexCall()", [], 1), ("indexCall()", [], PANIC), ("n()", [], 1), ("reset()", [], None),
        ("keyReverts()", [], "revert"),
        ("callResult(uint256)", [5], 1), ("reset()", [], None),
        ("loop(uint256)", [1], 2), ("reset()", [], None), ("loop(uint256)", [2], PANIC),
    ])


def test_discarded_tuple_and_conditional_of_storage_references(harness, deployed):
    app, profile = deployed
    run(harness, app, profile, [
        ("tupleThenCall(uint256)", [1], 1), ("tupleThenCall(uint256)", [2], PANIC), ("n()", [], 1),
        ("reset()", [], None),
        ("tupleThenRevert(uint256)", [1], "revert"), ("tupleThenRevert(uint256)", [2], PANIC),
        ("branch(bool,uint256,uint256)", [True, 1, 2], 7), ("branch(bool,uint256,uint256)", [False, 1, 2], PANIC),
        ("branch(bool,uint256,uint256)", [True, 2, 1], PANIC), ("branch(bool,uint256,uint256)", [False, 2, 1], 7),
        ("branchCalls(bool)", [True], 1), ("branchCalls(bool)", [False], 3), ("reset()", [], None),
        ("branchTuples(bool,uint256,uint256)", [True, 1, 2], 1),
        ("branchTuples(bool,uint256,uint256)", [False, 1, 2], PANIC), ("n()", [], 1),
        ("branchTuples(bool,uint256,uint256)", [False, 2, 1], 3),
    ])


def test_uncalled_member_base_evaluated_once(harness, deployed):
    app, profile = deployed
    run(harness, app, profile, [
        ("uncalledMember(uint256)", [1], 1), ("uncalledMember(uint256)", [1], PANIC), ("n()", [], 1),
        ("reset()", [], None),
        ("uncalledMemberOnce()", [], 1), ("uncalledMemberOnce()", [], 2), ("uncalledMemberOnce()", [], PANIC),
        ("n()", [], 2),
    ])
