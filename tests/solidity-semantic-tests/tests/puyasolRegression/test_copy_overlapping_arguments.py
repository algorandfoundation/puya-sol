"""A program that takes EVM calldata decides how it holds memory knowing that two arguments can share one tail.

Under `--contract-abi arc4` a call the contract makes to itself with data it built reaches a copy of the program as
EVM calldata, where the offsets of several `bytes` arguments can point at the same tail: `abi.encodePacked(a, b, c)`
is then up to three times what one call carries, more than one AVM value (4,096 bytes), although the same expression
over ARC-4 arguments is bounded by the call. The copy's memory analysis ran before the program was told it takes
EVM calldata, so it held the encoding as one value. Expected values are solc 0.8.38's on py-evm, both pipelines.
"""
import pytest

from framework.dual import dual_call

SOURCE = "puyasolRegression/contracts/copy_overlapping_arguments.sol"
CALLS = (  # the relaying function, the tail's size, what the callee then stored: the length and three of its bytes
    ("relayTwo", 1504, 3008, 197609),
    ("relayThree", 64, 192, 197569),
    ("relayThree", 1000, 3000, 197595),
    ("relayThree", 1504, 4512, 197609),
)


def relay_and_read(harness, via_ir, profile, contract, extra, relay, size):
    flags = ["--contract-abi", profile, "--allow-divergence", "low-level-call-outcome", *extra]
    artifacts = harness.compile(SOURCE, via_yul_behavior=via_ir, extra_args=flags)
    app = harness.deploy(artifacts, contract, fund_wei=40_000_000)
    tail = bytes((i * 7 + 3) % 251 for i in range(size))
    assert dual_call(harness, app, profile, f"{relay}(bytes)", [tail], ["bool"], extra_fee=300_000,
                     budget_pool=16) == (1,)
    return dual_call(harness, app, profile, "joined()") + dual_call(harness, app, profile, "picked()")


@pytest.mark.parametrize("relay, size, joined, picked", CALLS, ids=[f"{row[0]}-{row[1]}" for row in CALLS])
def test_arguments_of_a_self_call_share_one_tail(harness, via_ir, profile, relay, size, joined, picked):
    assert relay_and_read(harness, via_ir, profile, "OverlappingArguments", [], relay, size) == (joined, picked)


@pytest.mark.parametrize("relay, size, joined, picked", CALLS, ids=[f"{row[0]}-{row[1]}" for row in CALLS])
def test_arguments_of_a_created_contract_self_call_share_one_tail(harness, via_ir, profile, relay, size, joined,
                                                                 picked):
    """The contract created by `new` under --child-programs-via-box: its copy runs the program its parent published."""
    got = relay_and_read(harness, via_ir, profile, "OverlappingParent", ["--child-programs-via-box"], relay, size)
    assert got == (joined, picked)
