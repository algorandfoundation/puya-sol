"""A tuple assignment in a loop with a constant bound. The pinned backend's level-2 search for shorter runs of
`cover`/`uncover` stops with an internal error on it ("could not preserve stack manipulations due to entire block
deletion"): a run that cancels out leaves no instruction to keep the stack records on. Level 1 compiles it. Values
from solc 0.8.39 on py-evm, the same under both code generators."""
import pytest
from framework.dual import dual_call

SOURCE = "puyasolRegression/contracts/tuple_assignment_counted_loop.sol"


@pytest.mark.parametrize("profile", ["arc4", "evm"])
def test_a_tuple_assignment_in_a_counted_loop_compiles(harness, via_ir, profile):
    extra = ["--contract-abi", "evm"] if profile == "evm" else []
    app = harness.deploy(harness.compile(SOURCE, via_yul_behavior=via_ir, extra_args=extra),
                         "TupleAssignmentCountedLoop")
    assert dual_call(harness, app, profile, "tup()", (), ("uint256", "uint256")) == (3, 3)
