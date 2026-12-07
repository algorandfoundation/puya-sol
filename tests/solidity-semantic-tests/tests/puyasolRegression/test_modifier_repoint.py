"""A body under a repeating modifier assigns to its own parameters: legacy keeps the assignments.

solc's legacy pipeline keeps parameters and return variables in fixed stack slots, so when a modifier runs the body
twice (`_; _;` or a loop) the second run sees the first run's assignments and the return variable accumulates; the
IR pipeline passes the original arguments to each run and resets the return variables. The frontend threaded a
value parameter the body writes through the modifier chain, but a memory, calldata or storage-pointer parameter
the body re-points (`a = new uint256[](3)`, `s = s2`, an assembly `a := b`) reached the next run as the original
reference. A calldata aggregate is an ARC4 value Puya hands back to the caller when the callee re-points it,
so a plain internal call did the same in both pipelines (`caller`). Expected values are solc's on py-evm
(0.8.37, both pipelines).
"""
from framework.dual import dual_call

SOURCE = "puyasolRegression/contracts/modifier_repoint.sol"

CASES = (  # signature, arguments, legacy value, via-IR value
    ("val(uint256)", (0,), 1, 0),
    ("mem(uint256[])", ([5],), 412, 105),
    ("memStruct((uint256))", ((9,),), 49, 9),
    ("fill(uint256[])", ([5],), 11, 6),
    ("memLoop(uint256[])", ([5],), 6, 1),
    ("stor()", (), 33, 11),
    ("asmRepoint(uint256[],uint256[])", ([5], [1, 2, 3]), 4, 1),
    ("cd(uint256[],uint256[])", ([5], [1, 2, 3]), 4, 1),
    ("caller(uint256[],uint256[])", ([5], [1, 2, 3]), 31, 31),
)


def test_repointed_parameters_follow_the_pipeline(harness, via_ir, profile):
    app = harness.deploy(harness.compile(SOURCE, via_yul_behavior=via_ir, extra_args=["--contract-abi", profile]),
                         "ModifierRepoint", extra_funding_microalgos=2_000_000)
    for sig, args, legacy, ir in CASES:
        expected = ir if via_ir else legacy
        assert dual_call(harness, app, profile, sig, args, ("uint256",), extra_fee=40_000) == (expected,), sig
