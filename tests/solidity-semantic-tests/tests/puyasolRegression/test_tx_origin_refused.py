"""tx.origin and Yul origin() are hard compile errors: AVM has no origin distinct from the sender. Both are built
by the one construction of the environment values, as block.slotnum and slotnum() are."""
import pytest

from framework.dual import compile_source


@pytest.mark.parametrize("body", [
    "function f() external view returns (address) { return tx.origin; }",
    "function f() external view returns (uint256 o) { assembly { o := origin() } }",
], ids=["solidity", "yul"])
def test_tx_origin_is_refused(tmp_path, body):
    result, _, _ = compile_source(tmp_path, "contract C { " + body + " }")
    assert result.returncode != 0
    assert "[unsupported EVM feature: tx.origin]" in result.stdout + result.stderr
