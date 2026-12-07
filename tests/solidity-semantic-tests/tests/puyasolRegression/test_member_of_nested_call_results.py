"""A member, an element or the length of a call's result whose argument is again taken from a call's result compiles
in linear time.

The access asked whether its base refers to an object in memory by lowering the call, dropped the call when its
result is held as a value, and lowered it again as one; the call's argument is the next level, so the front end
lowered each level twice and its time doubled per level (20 levels 18 s, 22 over a minute). Every function of the
fixture nests 24 levels: it compiles within the harness's limit only when each level is lowered once. The shapes are
those that doubled: a struct member, a call that takes a struct, an element of a fixed and of a dynamic array, the
length of a string, a call through a library and through a function pointer, the value of an assignment and a branch
of a conditional. Expected values are solc 0.8.38's on py-evm with the IR generator; its legacy generator refuses
the fixture (stack too deep).
"""
from framework.dual import dual_call

SOURCE = "puyasolRegression/contracts/member_of_nested_call_results.sol"

ARGUMENTS = (5, 1, 0)
# function: its values at ARGUMENTS
EXPECTED = {
    "flat": (29, 25, 24),
    "nested": (29, 25, 24),
    "structArgument": (29, 25, 24),
    "fixedElement": (29, 25, 24),
    "dynamicElement": (29, 25, 24),
    "textLength": (3, 3, 2),
    "throughLibrary": (29, 25, 24),
    "throughPointer": (29, 25, 24),
    "throughAssignment": (29, 25, 24),
    "throughConditional": (29, 100, 100),
}


def test_member_of_nested_call_results(harness, via_ir, profile):
    artifacts = harness.compile(SOURCE, via_yul_behavior=via_ir, extra_args=["--contract-abi", profile])
    app = harness.deploy(artifacts, "NestedCallResults", fund_wei=2_000_000)
    for name, values in EXPECTED.items():
        for argument, value in zip(ARGUMENTS, values):
            got = dual_call(harness, app, profile, f"{name}(uint256)", (argument,), extra_fee=100_000)
            assert got == (value,), (name, argument)
