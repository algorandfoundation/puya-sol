"""Under --link-library a call to the library is a DELEGATECALL its caller sends as an inner transaction: the caller
creates a delegate copy of the library's program with the creator account and calls it as the escrow. A self-call's
copy that runs such a call is handed both, and a child created with `new` that runs one gets a creator of its own.
The child is assembled into its creator's program, where TMPL_LIB_<L> keeps its compile-time value: its creator
hands it the library's app id at creation, and so does every level above it. Values from solc 0.8.38 on py-evm with
the library linked, the same under both of its code generators: viaLibrary(21), selfViaLibrary(21) and
makeAndRun(21) give 42."""
from pathlib import Path

from framework.dual import awst_expanded, awst_nodes, compile_source, dual_call

SOURCE = "puyasolRegression/contracts/linked_library_authorities.sol"
LIBRARY = "LinkedAuthoritiesLib"


def test_a_self_call_copy_calls_the_linked_library(harness, via_ir, profile):
    artifacts = harness.compile(SOURCE, via_yul_behavior=via_ir,
                                extra_args=["--contract-abi", profile, "--delegatable", "--delegate-calls", "--link-library", LIBRARY])
    library = harness.deploy(artifacts, LIBRARY, fund_wei=20_000_000)
    app = harness.deploy(artifacts, "SelfCallsLinkedLibrary", fund_wei=20_000_000,
                         template_values={"TMPL_LIB_" + LIBRARY: library.app_id})
    assert dual_call(harness, app, profile, "viaLibrary(uint256)", (21,), extra_fee=120_000, budget_pool=12) == (42,)
    assert dual_call(harness, app, profile, "selfViaLibrary(uint256)", (21,),
                     extra_fee=120_000, budget_pool=12) == (42,)


def test_a_child_that_calls_the_linked_library_gets_a_creator_of_its_own(tmp_path, profile):
    """The parent creates the child as --delegatable-children creates every child: with a creator account of its own,
    and publishing the child's runtime program for the copies it makes."""
    source = (Path(__file__).parent / "contracts" / "linked_library_authorities.sol").read_text()
    flags = ("--contract-abi", profile, "--delegatable", "--delegate-calls", "--link-library", LIBRARY)

    def child_programs(*extra):
        result, roots, _ = compile_source(tmp_path, source, extra=(*flags, *extra))
        assert result.returncode == 0, result.stdout + result.stderr
        parent = next(root for root in awst_expanded(roots)
                      if root.get("_type") == "Contract" and root.get("name") == "CreatesChildCallingLinkedLibrary")
        return {node["contract"].rsplit(":", 1)[-1] for node in awst_nodes(parent)
                if node.get("_type") == "CompiledContract"}

    every_child = child_programs("--delegatable-children")
    assert every_child == {"ChildCallsLinkedLibrary", "ChildCallsLinkedLibrary__runtime"}
    assert child_programs() == every_child


def test_a_created_child_calls_the_linked_library_with_the_id_its_creator_hands_over(harness, via_ir, profile):
    artifacts = harness.compile(SOURCE, via_yul_behavior=via_ir,
                                extra_args=["--contract-abi", profile, "--delegatable", "--delegate-calls", "--link-library", LIBRARY])
    library = harness.deploy(artifacts, LIBRARY, fund_wei=20_000_000)
    app = harness.deploy(artifacts, "CreatesAndRunsChild", fund_wei=20_000_000,
                         template_values={"TMPL_LIB_" + LIBRARY: library.app_id})
    assert dual_call(harness, app, profile, "makeAndRun(uint256)", (21,), extra_fee=200_000, budget_pool=16) == (42,)


def test_a_middle_contract_keeps_the_id_and_hands_it_on(tmp_path, profile):
    """A contract another creates keeps the id in a global when it or a contract it creates needs it; the top-level
    creator hands over its own TMPL_LIB_<L> and keeps no global."""
    source = (Path(__file__).parent / "contracts" / "linked_library_authorities.sol").read_text()
    result, roots, _ = compile_source(tmp_path, source,
                                      extra=("--contract-abi", profile, "--delegatable", "--delegate-calls", "--link-library", LIBRARY))
    assert result.returncode == 0, result.stdout + result.stderr
    key = "__lib_" + LIBRARY

    def globals_of(name):
        contract = next(root for root in awst_expanded(roots)
                        if root.get("_type") == "Contract" and root.get("name") == name)
        return str(contract.get("app_state", []))

    assert key in globals_of("MiddleCreatesChild") and key in globals_of("ChildCallsLinkedLibrary")
    assert key not in globals_of("CreatesMiddle")
