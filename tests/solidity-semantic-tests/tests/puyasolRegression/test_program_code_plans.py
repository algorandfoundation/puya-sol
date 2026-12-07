"""Each program of a contract holds the code solc would put in its object: a creation program what solc's creation
call graph reaches, a runtime-only program what its deployed call graph reaches.

A runtime-only program has no constructor: `<C>__runtime` of --creation-runtime-separation, and the program that a
contract which calls itself publishes for its copies. What only the constructor reaches (a function it alone calls,
assembly on raw memory) is not in it, while what the constructor leaves for later still works: the internal
functions it stored as pointers, which solc keeps in the deployed graph. The creation program of
--creation-runtime-separation holds what the constructor reaches and none of the interface functions it does not
call. Expected values are solc 0.8.38's on py-evm, the same with both generators.
"""
import pytest

from framework.dual import awst_expanded, awst_nodes, body_method, dual_call
from framework.harness import Harness

SOURCE = "puyasolRegression/contracts/program_code_plans.sol"
BUILT = bytes.fromhex("bcdda56b5d08466ec462cbbe0adfa57cb0a15fcc8940ef68f702f21b787bc935")


def build(harness, via_ir, profile, *extra):
    return harness.compile(SOURCE, via_yul_behavior=via_ir, extra_args=["--contract-abi", profile, *extra])


def program(roots, name):
    return next(root for root in roots if root.get("_type") == "Contract" and root["name"] == name)


def declared_lines(contract):
    """The source lines the program's methods are declared at."""
    return {method["source_location"]["line"] for method in contract["methods"]}


def line_of(function):
    lines = Harness.resolve_sol_path(SOURCE).read_text().splitlines()
    return 1 + next(index for index, line in enumerate(lines) if f"function {function}(" in line)


def helpers_called(contract, method):
    body = body_method(contract["methods"], method)["body"]
    return {node["target"]["target"].split(".")[0] for node in awst_nodes(body)
            if node.get("_type") == "SubroutineCallExpression" and node["target"].get("_type") == "SubroutineID"}


@pytest.mark.parametrize("separated", [False, True], ids=["one-program", "separated"])
@pytest.mark.parametrize(("triple", "applied"), [(True, 12), (False, 11)], ids=["times3", "plus7"])
def test_runtime_program_runs_what_the_constructor_left(harness, via_ir, profile, separated, triple, applied):
    artifacts = build(harness, via_ir, profile, *(["--creation-runtime-separation"] if separated else []))
    # Deployed as the outputs state it: a suite run that adds the option to every compile gives a pair here too.
    app = harness.deploy(artifacts, "CodePlan", ctor_args=[5, triple], fund_wei=2_000_000)
    assert dual_call(harness, app, profile, "applyOp(uint256)", (4,)) == (applied,)
    assert dual_call(harness, app, profile, "seed()") == (5,)
    assert dual_call(harness, app, profile, "built()", returns=("bytes32",)) == (BUILT,)
    assert dual_call(harness, app, profile, "sum(uint256[])", ([1, 2, 3, 4],)) == (20,)
    assert dual_call(harness, app, profile, "keptSum()") == (18,)
    assert dual_call(harness, app, profile, "kept(uint256)", (2,)) == (7,)
    dual_call(harness, app, profile, "swap()", returns=())
    assert dual_call(harness, app, profile, "applyOp(uint256)", (4,)) == (11,)


def test_copy_of_a_self_calling_contract_runs_what_the_constructor_left(harness, via_ir, profile):
    artifacts = build(harness, via_ir, profile)
    app = harness.deploy(artifacts, "CodePlanSelfCalling", ctor_args=[6], fund_wei=20_000_000)
    assert dual_call(harness, app, profile, "applyOp(uint256)", (3,)) == (21,)
    assert dual_call(harness, app, profile, "viaSelf(uint256)", (3,), extra_fee=60_000) == (22,)
    assert dual_call(harness, app, profile, "seed()") == (12,)


@pytest.mark.one_program("compares a compile without the option")
def test_runtime_program_holds_nothing_only_the_constructor_reaches(harness, via_ir, profile):
    build(harness, via_ir, profile, "--creation-runtime-separation")
    roots = awst_expanded(harness.awst())
    creation, runtime = program(roots, "CodePlan"), program(roots, "CodePlan__runtime")
    # The function only the constructor calls is in the creation program alone; the two it stored as pointers are
    # in the runtime program, which calls them through the pointer.
    assert line_of("onlyAtCreation") in declared_lines(creation)
    assert line_of("onlyAtCreation") not in declared_lines(runtime)
    assert {line_of("times3"), line_of("plus7")} <= declared_lines(runtime)
    # The constructor's assembly writes memory past the free pointer, so a program that holds it clears the memory
    # it allocates. The runtime program holds no such write: its `new uint256[](n)` clears nothing.
    assert "__puyasol_memory_alloc" in helpers_called(runtime, "sum")
    assert "__puyasol_memory_zero" not in helpers_called(runtime, "sum")
    build(harness, via_ir, profile)
    whole = program(awst_expanded(harness.awst()), "CodePlan")
    assert "__puyasol_memory_zero" in helpers_called(whole, "sum")


def test_runtime_program_holds_a_function_a_library_stored_at_creation(harness, via_ir, profile):
    build(harness, via_ir, profile, "--creation-runtime-separation")
    roots = awst_expanded(harness.awst())
    runtime = program(roots, "CodePlanLibraryPointer__runtime")
    assert line_of("helper") in declared_lines(runtime)
    assert line_of("install") not in declared_lines(runtime)


def test_creation_program_holds_what_the_constructor_reaches(harness, via_ir, profile):
    build(harness, via_ir, profile, "--creation-runtime-separation")
    creation = program(awst_expanded(harness.awst()), "CodePlan")
    lines = declared_lines(creation)
    assert {line_of("onlyAtCreation"), line_of("times3"), line_of("plus7")} <= lines
    assert not {line_of(name) for name in ("applyOp", "swap", "sum", "keptSum")} & lines
