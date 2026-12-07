"""A literal that is carried as a 256-bit value stays a constant.

solc folds a literal, a constant variable and an expression over them. Converting the folded constant to the
256-bit carrier used to build a run-time conversion of it (`itob` of the number), and what reads an operand's
value, such as the overflow rule of `x + 1`, no longer saw a constant: `x + 1` on int256 took the general check.
"""
from framework.dual import awst_nodes, compile_source

SOURCE = """
contract LiteralOperands {
    int256 constant ONE = 1;
    uint256 stored;
    function take(uint256 value) internal pure returns (uint256) { return value; }
    function signedAdd(int256 x) external pure returns (int256) { return x + 1; }
    function signedNamed(int256 x) external pure returns (int256) { return x - ONE; }
    function unsignedMul(uint256 x) external pure returns (uint256) { return x * 3; }
    function compare(uint256 x) external pure returns (bool) { return x < 7; }
    function assign() external { stored = 5; }
    function argument() external pure returns (uint256) { return take(9); }
    function local(uint256 x) external pure returns (uint256 y) { y = 11; y += x; }
}
"""


def test_a_literal_carried_as_a_word_stays_a_constant(tmp_path):
    result, roots, _ = compile_source(tmp_path, SOURCE)
    assert result.returncode == 0, result.stderr[-2000:]
    converted = [node["stack_args"][0]["value"] for node in awst_nodes(roots)
                 if node.get("_type") == "IntrinsicCall" and node.get("op_code") == "itob"
                 and node["stack_args"][0].get("_type") == "IntegerConstant"]
    assert not converted
    # The signed additions by one check one value: no call of the shared checked-add body remains.
    kernels = {node["target"]["target"] for node in awst_nodes(roots)
               if node.get("_type") == "SubroutineCallExpression" and node["target"].get("_type") == "SubroutineID"
               and "math" in node["target"]["target"]}
    assert not {name for name in kernels if "sadd" in name or "ssub" in name}, kernels
