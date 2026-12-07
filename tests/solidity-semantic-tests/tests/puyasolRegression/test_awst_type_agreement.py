"""Calls typed as their callees: helpers shared under a key coarser than their types.

Puya does not compare a call's arguments and result with the callee's declaration, so the builder checks them on
the finished AWST (src/awst/TypeCheck.h) and a disagreement is an internal compiler error. Two helpers were
shared more widely than their declared types and failed that check:

- `A[] calldata` and `B[] calldata` with equal layouts share one generated decoder, declared with the first
  requester's type; the second requester typed its call with its own array type.
- Under `--contract-abi evm`, routes with one return signature share an encode-and-log tail declared with the
  first route's tuple; a struct getter passed its tuple with field names where the tail declares none.

Expected values are solc 0.8.38's on py-evm, the same on both pipelines.
"""
from framework.dual import awst_nodes, compile_app, compile_source, dual_call

PAIRS = [(1, 2), (3, 4), (5, 6)]
STRUCTS = "(uint256,uint256)"
CASES = (  # signature, arguments, solc's result
    (f"sumA({STRUCTS}[])", (PAIRS,), 39),
    (f"sumB({STRUCTS}[])", (PAIRS,), 57),
    (f"sumA({STRUCTS}[])", ([],), 0),
    (f"sumB({STRUCTS}[])", ([],), 0),
    (f"fixedA({STRUCTS}[2])", (PAIRS[:2],), 29),
    (f"fixedB({STRUCTS}[2])", (PAIRS[:2],), 35),
    (f"wrapA(({STRUCTS},uint64)[])", ([((1, 2), 9), ((3, 4), 8)],), 33),
    (f"wrapB(({STRUCTS},uint64)[])", ([((1, 2), 9), ((3, 4), 8)],), 31),
    (f"tailB({STRUCTS}[])", (PAIRS,), 2007),
    (f"both({STRUCTS}[],{STRUCTS}[])", ([(7, 8)], [(9, 10)]), 1007),
)


def test_same_layout_struct_arrays_share_a_decoder(harness, via_ir, profile):
    app = harness.deploy(compile_app(harness, "shared_decoder_types", via_ir, profile), "SharedDecoderTypes")
    for sig, args, expected in CASES:
        types = [part for part in _top_level(sig[sig.index("(") + 1:-1])]
        assert dual_call(harness, app, profile, sig, args, types=types) == (expected,), sig


def _top_level(parameters):
    """The parameter types of a signature, split at commas outside parentheses."""
    depth, start = 0, 0
    for index, char in enumerate(parameters):
        depth += (char == "(") - (char == ")")
        if char == "," and depth == 0:
            yield parameters[start:index]
            start = index + 1
    yield parameters[start:]


def test_a_shared_decoder_is_called_under_its_own_type(tmp_path):
    source = """contract C {
        struct A { uint256 x; uint256 y; }
        struct B { uint256 p; uint256 q; }
        function a(A[] calldata v) external pure returns (uint256 r) { assembly { r := v.offset } A[] memory m = v; r = m[0].x; }
        function b(B[] calldata v) external pure returns (uint256 r) { assembly { r := v.offset } B[] memory m = v; r = m[0].q; }
    }"""
    result, roots, _ = compile_source(tmp_path, source)
    assert result.returncode == 0, result.stderr[-2000:]
    decoders = [node for node in awst_nodes(roots) if node.get("_type") == "Subroutine"
                and str(node.get("id", "")).startswith("__puyasol_abi_decode_")]
    assert decoders, "the arrays no longer go through a shared decoder: pick another shape for this test"


def test_a_struct_getter_shares_the_return_tail_of_a_function(tmp_path):
    source = """contract C {
        struct S { address a; uint64 b; bool c; }
        S public s;
        mapping(uint256 => S) public m;
        function f() external view returns (address, uint64, bool) { return (s.a, s.b, s.c); }
    }"""
    result, roots, _ = compile_source(tmp_path, source, extra=("--contract-abi", "evm"))
    assert result.returncode == 0, result.stderr[-2000:]
    tails = [node for node in awst_nodes(roots) if node.get("_type") == "ContractMethod"
             and str(node.get("member_name", "")).startswith("__evm_ret")]
    assert tails, "the getters no longer share a return tail with the function: pick another shape for this test"


def test_a_disagreement_after_a_reported_error_is_not_the_compilers(tmp_path):
    """A refused construct reports its error and the lowering goes on from a placeholder, to report what else it
    finds. The check of the finished AWST then finds the placeholder: here `address(L)` is refused and leaves a
    return of no value in a function that returns an address. That follows from the reported error, so it is said
    at the debug level and not as an internal compiler error."""
    source = """
library L { function f() public pure returns (uint256) { return 1; } }
contract C { function where() external view returns (address) { return address(L); } }"""
    result, roots, _ = compile_source(tmp_path, source)
    output = result.stdout + result.stderr
    assert result.returncode != 0 and not roots
    assert "unsupported EVM feature: address(library)" in output
    assert "internal compiler error" not in output.lower()
    result, _, _ = compile_source(tmp_path, source, extra=("--log-level", "debug"))
    assert "after a reported error: return of" in result.stdout + result.stderr
