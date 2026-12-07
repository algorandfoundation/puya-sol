"""Two contracts of one name in different files, both created by one program, with the child programs embedded and
with --child-programs-via-box: each child goes by its qualified name (its artifacts, deploy template entry and box).
Results are solc 0.8.38's on py-evm, the same under both of its code generators."""
import pytest

from framework.dual import dual_call

CALLS = (("makeA(uint256)", (5,), 5), ("makeB()", (), 7))


@pytest.mark.parametrize("via_box", [False, True], ids=["embedded", "via-box"])
@pytest.mark.parametrize("profile", ["arc4", "evm"])
def test_children_with_one_name(harness, via_ir, profile, via_box):
    artifacts = harness.compile("puyasolRegression/contracts/child_name_collision.sol", via_yul_behavior=via_ir,
                                extra_args=["--contract-abi", profile] + (["--child-programs-via-box"] if via_box else []))
    maker = harness.deploy(artifacts, "Maker", fund_wei=20_000_000)
    got = [dual_call(harness, maker, profile, signature, arguments, extra_fee=60_000) for signature, arguments, _ in CALLS]
    assert got == [(expected,) for _, _, expected in CALLS]
