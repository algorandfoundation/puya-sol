"""A memory result is the object the function returned, also when the function can reach a halt.

`b = same(a, false); b[0] = 7; return a[0];` is 7: solc hands back the pointer it was given. A function that could
reach a Yul `return` or `stop` or a `selfdestruct`, in its own body or in a callee, returned its memory result as a
value instead, which its caller rebuilt as a new object: the write went to the copy and `a[0]` stayed 0. What could
reach a halt was decided over every contract of the compile, so `PlainOverride`, which has no assembly, returned 0
because `HaltingOverride` overrides the same virtual function with a halt.

A public function that holds the halt is reached by internal calls too: `depth(3)` counts three writes through the
result of a function that calls itself, and the halt of a nested call ends the whole call (`down(3)` is 1, not
3 * 2 * 1 * 1; the ARC-4 profile returned from the nested call alone). Called through an internal function
pointer, such a function returned a value where the dispatcher of its signature returns a reference.

Expected values: solc 0.8.38 on py-evm; its legacy and via-IR code generators agree on every one.
"""
import pytest

from framework.dual import awst_expanded, compile_app, compile_source, invoke

SOURCE = "memory_result_reaching_halt"


def deploy(harness, via_ir, profile, contract, source=SOURCE):
    return harness.deploy(compile_app(harness, source, via_ir, profile), contract)


@pytest.mark.parametrize("contract", ["HaltInCallee", "OwnHalt", "PublicHalt", "HaltBySelfdestruct", "HaltInLibrary",
                                      "HaltInFreeFunction"])
def test_write_through_result_reaches_argument(harness, via_ir, profile, contract):
    app = deploy(harness, via_ir, profile, contract)
    assert invoke(harness, app, profile, "t(uint256)", [1]) == (7,)


def test_write_through_result_of_pointer_call(harness, via_ir, profile):
    app = deploy(harness, via_ir, profile, "HaltBehindPointer", SOURCE + "_pointer")
    for length in (1, 2):
        assert invoke(harness, app, profile, "t(uint256)", [length]) == (7,)


@pytest.mark.parametrize("contract", ["PlainOverride", "HaltingOverride"])
def test_halt_in_another_contract_changes_nothing(harness, via_ir, profile, contract):
    app = deploy(harness, via_ir, profile, contract)
    assert invoke(harness, app, profile, "t(uint256)", [1]) == (7,)


def test_struct_tuple_and_named_results(harness, via_ir, profile):
    app = deploy(harness, via_ir, profile, "ResultShapes")
    assert invoke(harness, app, profile, "t(uint256)", [1], ["uint256"] * 4) == (7, 11, 9, 11)


def test_public_function_that_calls_itself(harness, via_ir, profile):
    app = deploy(harness, via_ir, profile, "PublicHalt")
    for depth in (0, 3):
        assert invoke(harness, app, profile, "depth(uint256)", [depth]) == (depth,)
        assert invoke(harness, app, profile, "down(uint256)", [depth]) == (1,)


def test_halt_reached_by_internal_call_ends_the_call(harness, via_ir, profile):
    app = deploy(harness, via_ir, profile, "PublicHalt")
    assert invoke(harness, app, profile, "halted(uint256)", [0]) == (1,)
    assert invoke(harness, app, profile, "halted(uint256)", [1]) == (5,)


SHARED = """
abstract contract SharedBase {
    function g(bool c) internal pure virtual;
    function same(uint256[] memory a, bool c) internal pure returns (uint256[] memory) { g(c); return a; }
    function t(uint256 n) external pure returns (uint256) {
        uint256[] memory a = new uint256[](n);
        uint256[] memory b = same(a, false);
        b[0] = 7;
        return a[0];
    }
}
contract PlainOverride is SharedBase {
    function g(bool c) internal pure override { if (c) { revert(); } }
}
contract Other is SharedBase {
    function g(bool c) internal pure override { if (c) { %s } }
}
"""


@pytest.mark.parametrize("halt", ["assembly { return(0, 0) }", "assembly { stop() }"])
def test_program_is_the_same_beside_a_halting_contract(tmp_path, via_ir, profile, halt):
    """What `PlainOverride` compiles to (its contract and its helper subroutines) is the same whether the other
    contract of the compile reverts or halts in its override. No expected value: two compiles are compared."""
    def program(body):
        result, roots, _ = compile_source(tmp_path, SHARED % body, extra=(
            "--contract-abi", profile, "--codegen", "via-ir" if via_ir else "legacy"))
        assert result.returncode == 0, result.stderr
        return [root for root in awst_expanded(roots) if str(root.get("id", "")).endswith(":PlainOverride")]

    plain = program("revert();")
    assert plain and plain == program(halt)
