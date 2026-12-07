"""An expression over typed constants is a constant in the program.

`uint256 constant TOTAL = 1_000_000 * 10**DECIMALS` with `uint8 constant DECIMALS = 9` is how most tokens state
their supply. solc gives the expression no value of its own: its operands have declared types, so it is not a
literal expression. Without the front end's fold every use of TOTAL raises ten to the ninth and multiplies, with
the overflow checks, at run time, because Puya does not evaluate the shared exponentiation subroutine. Measured on
a token of this shape: 1,383 bytes instead of 1,248, with four calls of that subroutine.
"""
from framework.dual import awst_nodes, compile_source

SOURCE = """
contract TypedConstants {
    uint8 constant DECIMALS = 9;
    uint256 constant TOTAL = 1_000_000 * 10**DECIMALS;
    uint256 constant LIMIT = TOTAL / 50;
    function total() external pure returns (uint256) { return TOTAL; }
    function limit() external pure returns (uint256) { return LIMIT; }
    function within(uint256 value) external pure returns (bool) { return value <= LIMIT; }
}
"""


def test_an_expression_over_typed_constants_is_folded(tmp_path):
    result, roots, _ = compile_source(tmp_path, SOURCE)
    assert result.returncode == 0, result.stderr[-2000:]
    constants = {str(node["value"]) for node in awst_nodes(roots) if node.get("_type") == "IntegerConstant"}
    assert {str(10**15), str(10**15 // 50)} <= constants
    helpers = {node["target"]["target"] for node in awst_nodes(roots)
               if node.get("_type") == "SubroutineCallExpression" and node["target"].get("_type") == "SubroutineID"
               and "math" in node["target"]["target"]}
    assert not helpers, helpers
