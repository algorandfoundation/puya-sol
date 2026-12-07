"""One calldata value in two argument positions of one call.

`both(t, t)` with `uint256[] calldata t`: both parameters read the caller's calldata. The builder passed the one
variable that holds the value twice, and Puya refuses the same mutable variable in two positions of a call
whose callee can hand it back ("mutable values cannot be passed more than once to a subroutine"), so the
program did not compile. Calldata is read-only: the repeated argument is passed as a copy.

Before the fix the fixture does not compile: 11 of its 17 forms fail on both ABI profiles and both pipelines (an
internal function, three positions, a public function, a library function, a function called on the value, a
public library function, a fixed-size array, a function pointer, a callee that passes both on, `super`, a
callee that re-points its parameter) and 2 more under the ARC-4 profile (a struct, a nested array). `bytes`, a
memory parameter, modifier arguments and slices compiled already. Expected values are solc 0.8.38's on py-evm,
the same on both pipelines.
"""

SOURCE = "puyasolRegression/contracts/calldata_argument_twice.sol"
ARRAY = [5, 6, 7]
CASES = (  # signature, arguments, solc's value
    ("internalCall(uint256[])", [ARRAY], 36),
    ("threeTimes(uint256[])", [ARRAY], 14),
    ("publicFunction(uint256[])", [ARRAY], 35),
    ("libraryFunction(uint256[])", [ARRAY], 35),
    ("boundFunction(uint256[])", [ARRAY], 35),
    ("publicLibraryFunction(uint256[])", [ARRAY], 35),
    ("structValue((uint256,uint256[]))", [(4, [8, 9])], 48),
    ("fixedArray(uint256[3])", [ARRAY], 57),
    ("nestedArray(uint256[][])", [[[5, 6], [7]]], 25),
    ("byteString(bytes)", [bytes.fromhex("050607")], 35),
    ("modifierArguments(uint256[])", [ARRAY], 35),
    ("functionPointer(uint256[])", [ARRAY], 35),
    ("memoryParameter(uint256[])", [ARRAY], 59),
    ("nestedCall(uint256[])", [ARRAY], 35),
    ("superCall(uint256[])", [ARRAY], 36),
    ("slices(uint256[])", [ARRAY], 26),
    ("repointed(uint256[])", [ARRAY], 3025),
)


def test_one_calldata_value_in_two_argument_positions(harness, via_ir, profile, call_values):
    artifact = harness.compile(SOURCE, via_yul_behavior=via_ir, extra_args=["--contract-abi", profile])
    app = harness.deploy(artifact, "CalldataArgumentTwice")
    wrong = []
    for sig, args, expected in CASES:
        got = call_values(app, sig, args, ("uint256",))
        if got != [expected]:
            wrong.append((sig, got, expected))
    assert not wrong, wrong
