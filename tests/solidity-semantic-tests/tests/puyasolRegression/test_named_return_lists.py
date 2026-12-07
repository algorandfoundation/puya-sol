"""The ARC-56 entry of a method that returns a fully named list.

A list no element of which is encoded for the wire is published as the struct `<f>Return` with the list's names.
The compiler builds a method's entry in one of three shapes (the function itself, the function under its modifiers,
a wrapper around an implementation that internal calls share), and the entry is the same in each.
"""
import json

from framework.dual import compile_source

SOURCE = """
contract NamedReturnLists {
    uint256 s;
    modifier touches() { s += 1; _; }
    function own(uint256 x) external pure returns (bytes32 a, bytes32 b) { a = bytes32(x); b = a; }
    function guarded(uint256 x) external touches returns (bytes32 a, bytes32 b) { a = bytes32(x); b = a; }
    function shared(uint256 x) public returns (bytes32 a, bytes32 b) { s = x; a = bytes32(x); b = a; }
    function callsShared() external returns (bytes32 a, bytes32 b) { return shared(1); }
    function ownWords(uint256 x) external pure returns (uint256 a, uint64 b) { a = x; b = uint64(x); }
    function guardedWords(uint256 x) external touches returns (uint256 a, uint64 b) { a = x; b = uint64(x); }
    function sharedWords(uint256 x) public returns (uint256 a, uint64 b) { s = x; a = x; b = uint64(x); }
    function callsSharedWords() external returns (uint256 a, uint64 b) { return sharedWords(1); }
}
"""


def test_a_named_return_list_is_published_alike_in_every_entry_shape(tmp_path):
    result, _, output = compile_source(tmp_path, SOURCE, backend=True)
    assert result.returncode == 0, result.stderr[-2000:]
    spec = json.loads((output / "NamedReturnLists.arc56.json").read_text())
    returns = {method["name"]: method["returns"] for method in spec["methods"]}
    for name in ("own", "guarded", "shared", "callsShared"):
        assert returns[name] == {"type": "(byte[32],byte[32])", "struct": name + "Return"}
        assert spec["structs"][name + "Return"] == [
            {"name": "a", "type": "byte[32]"}, {"name": "b", "type": "byte[32]"}]
    # A list with an element encoded for the wire is published as its tuple, in every shape too.
    for name in ("ownWords", "guardedWords", "sharedWords", "callsSharedWords"):
        assert returns[name] == {"type": "(uint256,uint64)"}
