"""Which contracts of a compile become programs: those the given source files declare, and from the files they
import only what one of those needs: a contract it creates, a linked library it calls. Main.sol imports two that
hold code the AVM cannot run (a Yul `create`) and are never reached. Results are solc 0.8.38's on py-evm, the same
under both of its code generators."""
from pathlib import Path

import pytest

from framework.compile import CompileError
from framework.dual import awst_expanded, awst_nodes, compile_source, dual_call
from framework.evm import evm_call

MAIN = "puyasolRegression/contracts/program_selection/Main.sol"
ONLY_IMPORTS = "puyasolRegression/contracts/program_selection/OnlyImports.sol"
STANDALONE = Path(__file__).parent / "contracts" / "program_selection" / "Standalone.sol"


@pytest.mark.parametrize("profile", ["arc4", "evm"])
def test_an_imported_file_gives_only_what_the_source_file_needs(harness, via_ir, profile):
    artifacts = harness.compile(MAIN, via_yul_behavior=via_ir, extra_args=["--contract-abi", profile])
    # Child is created by Main; the call to Linked runs in place, inside Main's program.
    assert set(artifacts.by_contract) == {"Main", "Child"}
    main = harness.deploy(artifacts, "Main", fund_wei=20_000_000)
    assert dual_call(harness, main, profile, "child(uint256)", (7,), extra_fee=60_000) == (7,)
    assert dual_call(harness, main, profile, "twice(uint256)", (21,)) == (42,)
    assert dual_call(harness, main, profile, "last()") == (42,)


def test_a_linked_library_the_source_file_calls_is_built(harness, via_ir):
    artifacts = harness.compile(MAIN, via_yul_behavior=via_ir,
                                extra_args=["--contract-abi", "evm", "--delegatable", "--delegate-calls", "--link-library", "Linked"])
    assert set(artifacts.by_contract) == {"Main", "Main__runtime", "Child", "Child__runtime", "Linked",
                                          "Linked__runtime"}
    library = harness.deploy(artifacts, "Linked", fund_wei=20_000_000)
    main = harness.deploy(artifacts, "Main", fund_wei=20_000_000, template_values={"TMPL_LIB_Linked": library.app_id})
    assert evm_call(harness, main, "twice(uint256)", [21], extra_fee=60_000) == (42,)
    assert evm_call(harness, main, "last()") == (42,)


def test_an_imported_file_given_as_a_source_is_built(harness, via_ir):
    artifacts = harness.compile(MAIN, via_yul_behavior=via_ir, extra_args=["--source", str(STANDALONE)])
    assert set(artifacts.by_contract) == {"Main", "Child", "Standalone"}
    standalone = harness.deploy(artifacts, "Standalone")
    assert dual_call(harness, standalone, "arc4", "answer()") == (42,)


def test_a_source_file_that_declares_no_contract_is_an_error(harness):
    with pytest.raises(CompileError) as excinfo:
        harness.compile(ONLY_IMPORTS)
    output = excinfo.value.stdout + excinfo.value.stderr
    assert "the given source files declare no contract to build" in output
    assert "`Standalone` (" in output and "--source" in output


def test_a_budget_for_a_contract_that_is_not_built_is_an_error(harness):
    """`make` is only a function of `Unused`, which Main.sol imports and nothing builds."""
    with pytest.raises(CompileError) as excinfo:
        harness.compile(MAIN, ensure_budget={"make": 1_000})
    output = excinfo.value.stdout + excinfo.value.stderr
    assert "--ensure-budget 'make' names only functions of contracts that are not built" in output
    # A function of a built program is still accepted.
    harness.compile(MAIN, ensure_budget={"twice": 1_000})


LIBRARIES = """
library Mixed {
    struct Box { uint256 v; }
    function twice(uint256 x) public pure returns (uint256) { return 2 * x; }
    function read(Box storage box) public view returns (uint256) { return box.v; }
}
library Plain {
    function twice(uint256 x) public pure returns (uint256) { return 2 * x; }
}
"""


def built(roots):
    return {root["name"] for root in roots if root["_type"] == "Contract"}


def test_a_library_is_a_program_when_every_public_function_can_be_called(tmp_path):
    """`Mixed.read` takes a storage reference, which crosses a call as a slot of the caller's storage: the library
    is not built, `twice` included, and the warning names the function. Under --delegatable the library runs as a
    delegate copy on that storage and is built."""
    result, roots, _ = compile_source(tmp_path, LIBRARIES)
    assert result.returncode == 0, result.stderr
    assert built(roots) == {"Plain"}
    output = result.stdout + result.stderr
    assert "library `Mixed` (" in output and "is not built as a program: its function `read`" in output
    assert "storage reference" in output and "--delegatable" in output
    result, roots, _ = compile_source(tmp_path, LIBRARIES, extra=("--delegatable",))
    assert result.returncode == 0, result.stderr
    assert built(roots) == {"Mixed", "Mixed__runtime", "Plain", "Plain__runtime"}
    assert "is not built as a program" not in result.stdout + result.stderr


@pytest.mark.parametrize("flags", [(), ("--delegatable", "--delegate-calls")])
def test_a_library_named_without_its_address_is_not_needed(tmp_path, flags):
    """`type(L).name` and a call that runs in place name an imported library and need no program of it."""
    (tmp_path / "Lib.sol").write_text("pragma solidity ^0.8.20;\n" + LIBRARIES)
    result, roots, _ = compile_source(tmp_path, """
import "./Lib.sol";
contract Names {
    function name() external pure returns (string memory) { return type(Plain).name; }
    function twice(uint256 x) external pure returns (uint256) { return Plain.twice(x); }
}""", extra=flags)
    assert result.returncode == 0, result.stderr
    assert built(roots) == ({"Names", "Names__runtime"} if flags else {"Names"})


ADDRESS_OF = """
import "./Lib.sol";
contract Where {
    function where() external view returns (address) { return address(Plain); }
}"""


def test_the_address_of_a_library_needs_its_program_in_a_delegatable_program(tmp_path):
    (tmp_path / "Lib.sol").write_text("pragma solidity ^0.8.20;\n" + LIBRARIES)
    result, roots, _ = compile_source(tmp_path, ADDRESS_OF, extra=("--delegate-calls",))
    assert result.returncode == 0, result.stderr
    assert built(roots) == {"Where", "Plain"}


def test_the_address_of_a_library_is_refused_elsewhere_and_needs_no_program(tmp_path):
    """In a program that is not delegatable the expression is refused, and the library is not selected for it:
    selecting `Mixed` would warn that it cannot be a program."""
    (tmp_path / "Lib.sol").write_text("pragma solidity ^0.8.20;\n" + LIBRARIES)
    result, roots, _ = compile_source(tmp_path, ADDRESS_OF.replace("Plain", "Mixed"))
    output = result.stdout + result.stderr
    assert result.returncode != 0 and not roots
    assert "unsupported EVM feature: address(library)" in output
    assert "is not built as a program" not in output


FALLBACK_AND_RECEIVE = """
contract RF {
    uint256 public a;
    function h() public { a += 1; }
    fallback() external payable { a += 7; }
    receive() external payable { a += 8; }
}
"""


def budgets(roots):
    """The ensure_budget values at the start of each method of the AWST, by method name."""
    found = {}
    for root in awst_expanded(roots):
        for method in root.get("methods") or []:
            for node in awst_nodes(method.get("body")):
                if node.get("func") == "ensure_budget":
                    found.setdefault(method["member_name"], []).append(int(node["args"][0]["value"]["value"]))
    return found


def test_fallback_and_receive_have_their_own_budget_keys(tmp_path):
    result, roots, _ = compile_source(tmp_path, FALLBACK_AND_RECEIVE,
                                      extra=["--ensure-budget", "fallback:2000", "--ensure-budget", "receive():3000"])
    assert result.returncode == 0, result.stdout + result.stderr
    found = budgets(roots)
    assert {name: values for name, values in found.items() if "fallback" in name or "receive" in name} \
        == {"__fallback": [2000], "__receive": [3000]}, found
    # `()` is the signature of neither: the empty name solc gives both functions is not a key.
    result, _, _ = compile_source(tmp_path, FALLBACK_AND_RECEIVE, extra=["--ensure-budget", "():3000"])
    assert "--ensure-budget '()' matches no function or public getter" in result.stdout + result.stderr


def test_a_budget_key_given_twice_with_two_values_is_a_usage_error(tmp_path):
    result, _, _ = compile_source(tmp_path, FALLBACK_AND_RECEIVE,
                                  extra=["--ensure-budget", "h:3000", "--ensure-budget", "h:5000"])
    assert result.returncode == 2
    assert "--ensure-budget 'h' is given twice, with 3000 and 5000" in result.stderr
    result, _, _ = compile_source(tmp_path, FALLBACK_AND_RECEIVE,
                                  extra=["--ensure-budget", "h:3000", "--ensure-budget", "h:3000"])
    assert result.returncode == 0, result.stdout + result.stderr


RUNTIME_NAME = """
contract Sep { uint256 public a; constructor() { a = 5; } function f() public view returns (uint256) { return a; } }
contract Sep__runtime { uint256 public b; constructor() { b = 6; } function g() public view returns (uint256) { return b; } }
"""


def test_a_contract_named_as_a_runtime_program_is_refused_by_name(tmp_path):
    result, _, _ = compile_source(tmp_path, RUNTIME_NAME)
    assert result.returncode == 0, result.stdout + result.stderr
    result, _, _ = compile_source(tmp_path, RUNTIME_NAME, extra=["--creation-runtime-separation"])
    errors = [line for line in (result.stdout + result.stderr).splitlines() if "error:" in line]
    assert result.returncode != 0
    assert errors == ["Main.sol:4 error: contract `Sep__runtime` has the name of the runtime program of `Sep`, which "
                      "--creation-runtime-separation builds beside it: rename the contract",
                      "error: AWST generation failed."], errors
