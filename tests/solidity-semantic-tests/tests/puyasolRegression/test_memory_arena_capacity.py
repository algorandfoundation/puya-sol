"""Memory that outgrows the arena (`--evm-memory-slots`: 5 slots, 20,480 bytes, by default).

Memory is never freed during a call, so a call that allocates more than the arena holds fails. An allocation that
does not fit fails the allocator's assert (the node names the pc, not the message). A value that grows while it is
encoded (`bytes.concat`, `string.concat`, `abi.encodePacked`) fails at its write past the last scratch slot, which
the AVM reports as scratch index 256. With a larger arena the same calls return what solc 0.8.38 returns on an EVM
(both code generators).
"""
from framework.values import as_int

SOURCE = "puyasolRegression/contracts/memory_arena_capacity.sol"
FEE = 400_000
FITS = (  # signature, argument, solc's result
    ("allocated(uint256)", 100, 1007),
    ("grown(uint256)", 5, 5007),
    ("grownString(uint256)", 5, 200),
    ("encoded(uint256)", 5, 160),
)
OUTGROWS = (  # signature, argument, solc's result, the node's error in the default arena
    ("allocated(uint256)", 700, 7007, "assert failed"),
    ("grown(uint256)", 60, 60007, "invalid Scratch index 256"),
    ("grownString(uint256)", 100, 4000, "invalid Scratch index 256"),
    ("encoded(uint256)", 60, 1920, "invalid Scratch index 256"),
)


def test_calls_that_outgrow_the_default_arena_fail(harness, via_ir):
    app = harness.compile_and_deploy(SOURCE, "MemoryArenaCapacity", via_yul_behavior=via_ir)
    for signature, argument, expected in FITS:
        assert as_int(harness.call(app, signature, argument, extra_fee=FEE).abi_return) == expected, (signature, argument)
    for signature, argument, _, message in OUTGROWS:
        result = harness.call(app, signature, argument, allow_revert=True, extra_fee=FEE)
        assert result.reverted and message in result.fail_message, (signature, argument, result.fail_message)


def test_the_same_calls_fit_a_larger_arena(harness, via_ir):
    app = harness.compile_and_deploy(SOURCE, "MemoryArenaCapacity", via_yul_behavior=via_ir,
                                     extra_args=["--evm-memory-slots", "64"])
    for signature, argument, expected, *_ in FITS + OUTGROWS:
        assert as_int(harness.call(app, signature, argument, extra_fee=FEE).abi_return) == expected, (signature, argument)
