"""A contract that calls itself is built with delegate copies only when --self-calls (or --delegatable) asks for
them: the copies change how the contract is deployed, so without the option the call is a compile error."""

import pytest

from framework.dual import compile_source

TYPED = """contract C {
    function f() external pure returns (uint256) { return 1; }
    function g() external view returns (uint256) { return this.f(); }
}"""
GETTER = """contract C {
    uint256 public x;
    function g() external view returns (uint256) { return this.x(); }
}"""
LOW_LEVEL = """contract C {
    function f() external {}
    function g() external returns (bool ok) { (ok, ) = address(this).call(abi.encodeWithSignature("f()")); }
}"""
POINTER = """contract C {
    function f() external pure returns (uint256) { return 1; }
    function g() external view returns (uint256) {
        function() external view returns (uint256) p = this.f;
        return p();
    }
}"""
INTERNAL = """contract C {
    function f() public pure returns (uint256) { return 1; }
    function g() external pure returns (uint256) { return f(); }
}"""
CHILD = """contract Child {
    function f() external pure returns (uint256) { return 1; }
    function g() external view returns (uint256) { return this.f(); }
}
contract Parent {
    function make() external returns (address) { return address(new Child()); }
}"""
# The line of the self-call (or of the `this.f` value) in Main.sol, after the pragma line.
SELF_CALLS = {"typed": (TYPED, 4), "getter": (GETTER, 4), "low-level": (LOW_LEVEL, 4), "pointer": (POINTER, 5),
              "child": (CHILD, 4)}
LOW_LEVEL_OUTCOME = ("--allow-divergence", "low-level-call-outcome")


def programs(roots):
    return sorted(root["name"] for root in roots if root.get("_type") == "Contract")


@pytest.mark.parametrize("name", SELF_CALLS)
def test_a_self_call_is_an_error_without_the_option(tmp_path, name):
    source, line = SELF_CALLS[name]
    result, roots, _ = compile_source(tmp_path, source, extra=LOW_LEVEL_OUTCOME)
    output = result.stdout + result.stderr
    assert result.returncode == 1 and not roots, output
    assert "--self-calls" in output and f"Main.sol:{line}" in output, output


@pytest.mark.parametrize("options", [("--self-calls",), ("--delegatable", "--delegate-calls")],
                         ids=["self-calls", "both-roles"])
@pytest.mark.parametrize("name", SELF_CALLS)
def test_the_option_builds_the_copy_program(tmp_path, name, options):
    source, _ = SELF_CALLS[name]
    result, roots, _ = compile_source(tmp_path, source, extra=(*LOW_LEVEL_OUTCOME, *options))
    assert result.returncode == 0, result.stdout + result.stderr
    caller = "Child" if name == "child" else "C"
    assert caller + "__runtime" in programs(roots)


def test_the_option_changes_no_contract_that_does_not_call_itself(tmp_path):
    plain, without, _ = compile_source(tmp_path, INTERNAL)
    asked, with_option, _ = compile_source(tmp_path, INTERNAL, extra=("--self-calls",))
    assert plain.returncode == 0 and asked.returncode == 0, plain.stderr + asked.stderr
    assert programs(without) == ["C"] and with_option == without


def test_only_the_contract_that_calls_itself_gets_copies(tmp_path):
    result, roots, _ = compile_source(tmp_path, CHILD, extra=("--self-calls",))
    assert result.returncode == 0, result.stdout + result.stderr
    assert programs(roots) == ["Child", "Child__runtime", "Parent"]


def test_the_compiler_names_the_contract_it_builds_with_copies(tmp_path):
    line = "calls itself: --self-calls builds it with delegate copies"
    asked, _, _ = compile_source(tmp_path, CHILD, extra=("--self-calls",))
    named = [text for text in (asked.stdout + asked.stderr).splitlines() if line in text]
    assert len(named) == 1 and "contract `Child`" in named[0] and "Main.sol:4" in named[0], asked.stderr
    # Under --delegatable --delegate-calls every contract has copies, whether it calls itself or not.
    every, _, _ = compile_source(tmp_path, CHILD, extra=("--delegatable", "--delegate-calls"))
    assert every.returncode == 0 and line not in every.stdout + every.stderr
