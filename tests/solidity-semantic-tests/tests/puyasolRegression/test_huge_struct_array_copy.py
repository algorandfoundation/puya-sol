"""A storage copy between fixed arrays of 2**64 structs stops the call.

solc 0.8.38 builds a loop over every element, on both pipelines, and no gas limit completes it: the call
reverts. The element count was narrowed to 64 bits here, so the loop ran zero times and the call returned
without copying. The copy stops now, like the copy of 2**64 value elements, which solc refuses with Panic 0x41.
A copy of four structs and an element at index 2**63 beside it work as before.
"""
from framework.dual import invoke
from framework.revert import Check

SOURCE = "puyasolRegression/contracts/huge_struct_array_copy.sol"


def test_huge_struct_array_copy(harness, via_ir, profile):
    artifacts = harness.compile(SOURCE, via_yul_behavior=via_ir, extra_args=["--contract-abi", profile])
    app = harness.deploy(artifacts, "HugeStructArrayCopy", fund_wei=20_000_000)
    invoke(harness, app, profile, "copyBig()", [], reverts=Check('storage array copy too large'))
    assert invoke(harness, app, profile, "copySmall()", [], ["uint256"]) == (7,)
    assert invoke(harness, app, profile, "element()", [], ["uint256"]) == (5,)
