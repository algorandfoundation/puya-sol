"""What a memory reference may be used for while its object stays a stack value.

The builder holds a memory array, bytes, string or struct as a stack value only while the object is read-only
and has one owner. This test pins how each use affects the representation of internal parameters and results.

One owner (value): reading through it, lending it to a parameter, copying it out, returning a local or a
parameter, binding a call's result.

By reference: a write through a parameter, including when the caller supplies a fresh struct. A variable lent
to a written parameter shares its representation. Other cases include giving an object a second name
(also through a conditional, a tuple or an inline array), storing it in another object and a struct that keeps it.

Frontend only: a pointer-held declaration is a `uint64` in the AWST.
"""
import re

from framework.dual import compile_source

SOURCE = """
struct Pair { uint256 a; uint256 b; }
struct Holder { Pair p; uint256[] list; }

contract MemoryUses {
    function reads(Pair memory p) internal pure returns (uint256) { return p.a + p.b; }
    function lends(Pair memory p) internal pure returns (uint256) { return reads(p); }
    function copiesOut(Pair memory p) internal pure returns (bytes32) { return keccak256(abi.encode(p)); }
    function makes() internal pure returns (Pair memory) { Pair memory l = Pair(1, 2); return l; }
    function takes() internal pure returns (uint256) { Pair memory x = makes(); return x.a + x.b; }
    function fills(Pair memory p) internal pure returns (uint256) { p.a = 9; return p.a; }

    function writes(Pair memory p) internal pure { p.a = 9; }
    function makesWritten() internal pure returns (Pair memory) { Pair memory l = Pair(1, 2); l.a = 3; return l; }
    function renames(Pair memory p) internal pure returns (uint256) { Pair memory l = p; return l.a; }
    function stores(Pair memory p) internal pure returns (uint256) { Holder memory h; h.p = p; return h.p.a; }
    function keeps(Pair memory p) internal pure returns (uint256) { Holder memory h = Holder(p, new uint256[](0)); return h.p.a; }
    function givesBack(Pair memory p) internal pure returns (Pair memory) { return p; }
    function givesBackWritten(Pair memory p) internal pure returns (Pair memory) { p.a = 5; return p; }
    function selects(Pair memory p, Pair memory q) internal pure returns (uint256) { Pair memory l = p.a > q.a ? p : q; return l.a; }
    function throughTuple(Pair memory p) internal pure returns (uint256) { (Pair memory l, uint256 k) = (p, 1); return l.a + k; }
    function inlineArray(Pair memory p) internal pure returns (uint256) { Pair[1] memory held = [p]; return held[0].a; }

    function owned(Pair memory x) external pure returns (uint256) {
        return reads(x) + lends(x) + uint256(copiesOut(x)) + takes() + fills(Pair(1, 2));
    }
    function shared(Pair memory w) external pure returns (uint256 r) {
        writes(w);
        r = w.a + makesWritten().a + renames(Pair(1, 2)) + stores(Pair(1, 2)) + keeps(Pair(1, 2)) + givesBack(Pair(1, 2)).a;
        r += givesBackWritten(Pair(1, 2)).a;
        r += selects(Pair(1, 2), Pair(3, 4)) + throughTuple(Pair(1, 2)) + inlineArray(Pair(1, 2));
    }
}
"""
VALUE, REFERENCE = "value", "reference"
EXPECTED = {  # function: (its memory parameters, its memory result or None)
    "reads": ([VALUE], None),
    "lends": ([VALUE], None),
    "copiesOut": ([VALUE], None),
    "makes": ([], VALUE),
    "takes": ([], None),
    "fills": ([REFERENCE], None),
    "writes": ([REFERENCE], None),
    "makesWritten": ([], REFERENCE),
    "renames": ([REFERENCE], None),
    "stores": ([REFERENCE], None),
    "keeps": ([REFERENCE], None),
    "givesBack": ([VALUE], VALUE),
    "givesBackWritten": ([REFERENCE], REFERENCE),
    "selects": ([REFERENCE, REFERENCE], None),
    "throughTuple": ([REFERENCE], None),
    "inlineArray": ([REFERENCE], None),
}


def test_each_use_decides_how_the_object_is_held(tmp_path):
    result, roots, _ = compile_source(tmp_path, SOURCE)
    assert result.returncode == 0, result.stderr
    assert "memory promotion is off" not in result.stdout + result.stderr
    lines = ("pragma solidity ^0.8.20;\n" + SOURCE).splitlines()
    names = {number: found.group(1) for number, line in enumerate(lines, 1)
             if (found := re.match(r"\s*function (\w+)\(", line))}
    contract = next(root for root in roots if root["_type"] == "Contract" and root["name"] == "MemoryUses")
    held = lambda wtype: REFERENCE if wtype["name"] == "uint64" else VALUE
    got = {}
    for method in contract["methods"]:
        name = names.get(method["source_location"]["line"])
        if name in EXPECTED and method["member_name"].startswith("__solfn_"):
            memory_result = EXPECTED[name][1] is not None
            got[name] = ([held(arg["wtype"]) for arg in method["args"]], held(method["return_type"]) if memory_result else None)
    assert got == EXPECTED
