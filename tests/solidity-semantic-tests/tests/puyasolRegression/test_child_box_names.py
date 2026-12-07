"""--child-programs-via-box with child names that give no usable box name as they are: the box name is cut (to 31
bytes for a 27-byte name, to 64 for a long one) and the children are created as usual; two children whose cut
names are the same are a compile error. Results are solc 0.8.38's on py-evm, the same under both of its code
generators."""
import pytest

from framework.dual import compile_source, dual_call

CALLS = (("short(uint256)", 7, 7), ("long(uint256)", 7, 14))


@pytest.mark.parametrize("profile", ["arc4", "evm"])
def test_children_with_cut_box_names(harness, via_ir, profile):
    artifacts = harness.compile("puyasolRegression/contracts/child_box_names.sol", via_yul_behavior=via_ir,
                                extra_args=["--contract-abi", profile, "--child-programs-via-box"])
    maker = harness.deploy(artifacts, "Maker", fund_wei=20_000_000)
    got = [dual_call(harness, maker, profile, signature, (argument,), extra_fee=60_000)
           for signature, argument, _ in CALLS]
    assert got == [(expected,) for _, _, expected in CALLS]


def test_two_children_with_one_cut_box_name(tmp_path):
    source = """
contract ChildWithATwentySevenLetter { uint256 public x; }
contract ChildWithATwentySevenLette { uint256 public x; }
contract Maker {
    function both() external returns (uint256) {
        return new ChildWithATwentySevenLetter().x() + new ChildWithATwentySevenLette().x();
    }
}
"""
    result, _, _ = compile_source(tmp_path, source, extra=("--child-programs-via-box",))
    assert result.returncode != 0
    assert 'share the box key "__cp_ChildWithATwentySevenLette"' in result.stdout + result.stderr
