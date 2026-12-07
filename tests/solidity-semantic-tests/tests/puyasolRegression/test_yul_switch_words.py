"""A Yul `switch` whose case literals fit 64 bits compares integers, and still compares whole words.

The scrutinee was padded to 32 bytes and every case literal pushed as a 32-byte constant. When each literal fits
a uint64 the switch is on a uint64: a comparison result or another narrow value as it is, any other word after
one width check, so that a word over 64 bits equals no case. A switch with a wider case literal keeps the
32-byte form.

Expected values are solc 0.8.38's on py-evm, the same on both pipelines: words of 2**64 and above reach the
default (or no case), `iszero` and `lt` results select cases 0 and 1 only, a case of 2**64 and one of 2**64 - 1
match exactly, and the scrutinee is evaluated once.
"""
from framework.dual import invoke

SOURCE = "puyasolRegression/contracts/yul_switch_words.sol"
M64 = 2**64
CALLS = (  # signature, arguments, solc's value
    ("onWord(uint256)", [0], 10), ("onWord(uint256)", [1], 11), ("onWord(uint256)", [7], 17),
    ("onWord(uint256)", [2], 99), ("onWord(uint256)", [M64], 99), ("onWord(uint256)", [M64 + 1], 99),
    ("onWord(uint256)", [2**255], 99), ("onWord(uint256)", [2**256 - 1], 99),
    ("noDefault(uint256)", [2], 12), ("noDefault(uint256)", [3], 13), ("noDefault(uint256)", [4], 5),
    ("noDefault(uint256)", [M64 + 2], 5),
    ("onBool(uint256)", [0], 21), ("onBool(uint256)", [5], 20), ("onBool(uint256)", [M64], 20),
    ("onCompare(uint256,uint256)", [1, 2], 31), ("onCompare(uint256,uint256)", [2, 1], 30),
    ("onCompare(uint256,uint256)", [M64, M64 + 1], 31),
    ("boolAgainstTwo(uint256)", [0], 40), ("boolAgainstTwo(uint256)", [1], 40),
    ("wideCase(uint256)", [M64], 51), ("wideCase(uint256)", [5], 55), ("wideCase(uint256)", [0], 50),
    ("wideCase(uint256)", [M64 + 5], 50),
    ("maxCase(uint256)", [M64 - 1], 61), ("maxCase(uint256)", [0], 60), ("maxCase(uint256)", [M64], 69),
    ("maxCase(uint256)", [1], 69), ("maxCase(uint256)", [2**128 - 1], 69),
    ("onSelector(bytes)", [bytes.fromhex("a9059cbb" + "00" * 32)], 71),
    ("onSelector(bytes)", [bytes.fromhex("70a08231" + "11" * 32)], 72),
    ("onSelector(bytes)", [bytes.fromhex("deadbeef" + "00" * 32)], 79),
    ("onceOnly()", [], 81001), ("onceOnly()", [], 82002), ("onceOnly()", [], 89003),
)


def test_yul_switch_words(harness, via_ir, profile):
    artifacts = harness.compile(SOURCE, via_yul_behavior=via_ir, extra_args=["--contract-abi", profile])
    app = harness.deploy(artifacts, "YulSwitchWords", fund_wei=20_000_000)
    wrong = []
    for signature, arguments, expected in CALLS:
        got = invoke(harness, app, profile, signature, arguments, ["uint256"])
        if got != (expected,):
            wrong.append((signature, arguments, got, expected))
    assert not wrong, wrong
