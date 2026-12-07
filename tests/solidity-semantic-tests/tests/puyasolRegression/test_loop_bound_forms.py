"""Counted loops by the kind of their bound (fits a uint64 or not, has an effect, reads the counter), as a `for` and
as a declaration followed by a `while`: the sum each computes, and how often the bound was evaluated (once per
test). Results are solc 0.8.38's on py-evm, the same under both of its code generators."""
import pytest

from framework.dual import dual_call

SOURCE = "puyasolRegression/contracts/loop_bound_forms.sol"
# (call, arguments, its result, `calls` afterwards)
STEPS = (
    ("literal()", (), 15, 0), ("memoryLength(uint256)", (9,), 36, 0), ("storageLength()", (), 28, 0),
    ("wideState()", (), 10, 0), ("smallState()", (), 10, 0), ("wideParameter(uint256)", (11,), 30, 0),
    ("callBound()", (), 6, 5), ("callBoundSmall()", (), 6, 10), ("readsCounter(uint256)", (9,), 10, 10),
    ("continues(uint256)", (3,), 9, 18), ("whileWide(uint256)", (6,), 15, 18), ("whileCall()", (), 6, 23),
    ("whileStorage()", (), 28, 23), ("whileReadsCounter(uint256)", (10,), 10, 23), ("shrinkingBound()", (), 10, 23),
)


@pytest.mark.parametrize("profile", ["arc4", "evm"])
def test_counted_loops_by_their_bound(harness, via_ir, profile):
    artifacts = harness.compile(SOURCE, via_yul_behavior=via_ir, extra_args=["--contract-abi", profile])
    app = harness.deploy(artifacts, "LoopBoundForms", fund_wei=20_000_000)
    for signature, arguments, result, calls in STEPS:
        assert dual_call(harness, app, profile, signature, arguments) == (result,), signature
        assert dual_call(harness, app, profile, "calls()") == (calls,), signature
    assert dual_call(harness, app, profile, "count()") == (3,)
