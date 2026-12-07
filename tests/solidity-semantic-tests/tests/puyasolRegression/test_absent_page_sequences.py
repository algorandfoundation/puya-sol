"""Straight-line reads and writes over neighbouring words of one mapping entry whose storage box does not exist.

Each sequence starts on a key that was never written, so the page box of the entry is absent when the function
starts: a read of any word is zero, a write creates the box, a neighbour read after it is still zero, a zero
write and a `delete` leave no word behind. Every sequence runs twice, the second time on the box the first run
left, and the stored words are read back after each run. A sequence over two entries and one over a
`uint256[4]` value cover neighbouring boxes and array elements.

Expected values are solc 0.8.38's on py-evm, the same on both pipelines.
"""
from framework.dual import invoke

SOURCE = "puyasolRegression/contracts/absent_page_sequences.sol"
CALLS = (  # signature, arguments, solc's values
    ("get(uint256)", [1], (0, 0, 0, 0, 0)),
    ("writeThenReadNeighbours(uint256)", [100], (0, 7, 0)),
    ("get(uint256)", [100], (0, 7, 0, 0, 0)),
    ("writeThenReadNeighbours(uint256)", [100], (0, 7, 0)),
    ("get(uint256)", [100], (0, 7, 0, 0, 0)),
    ("readWriteRead(uint256)", [110], (0, 5, 0)),
    ("get(uint256)", [110], (5, 0, 0, 0, 0)),
    ("readWriteRead(uint256)", [110], (5, 10, 0)),
    ("get(uint256)", [110], (10, 0, 0, 0, 0)),
    ("interleaved(uint256)", [120], (12402,)),
    ("get(uint256)", [120], (12, 0, 3, 9, 12)),
    ("interleaved(uint256)", [120], (19008,)),
    ("get(uint256)", [120], (18, 0, 9, 9, 18)),
    ("zeroWrites(uint256)", [130], (0, 0, 0)),
    ("get(uint256)", [130], (0, 0, 0, 0, 0)),
    ("zeroWrites(uint256)", [130], (0, 0, 0)),
    ("get(uint256)", [130], (0, 0, 0, 0, 0)),
    ("writeThenClear(uint256)", [140], (11, 0, 0)),
    ("get(uint256)", [140], (0, 0, 0, 0, 0)),
    ("writeThenClear(uint256)", [140], (11, 0, 0)),
    ("get(uint256)", [140], (0, 0, 0, 0, 0)),
    ("writeDeleteRead(uint256)", [150], (0, 0)),
    ("get(uint256)", [150], (0, 1, 0, 0, 0)),
    ("writeDeleteRead(uint256)", [150], (0, 0)),
    ("get(uint256)", [150], (0, 1, 0, 0, 0)),
    ("twoEntries(uint256)", [160], (1221,)),
    ("get(uint256)", [160], (1, 12, 0, 0, 0)),
    ("get(uint256)", [161], (21, 2, 0, 0, 0)),
    ("twoEntries(uint256)", [160], (331221,)),
    ("get(uint256)", [160], (1, 12, 0, 0, 0)),
    ("quadSequence(uint256)", [5], (1010,)),
    ("quad(uint256)", [5], (10, 5, 0, 10)),
    ("quadSequence(uint256)", [5], (2525,)),
    ("quad(uint256)", [5], (25, 5, 0, 25)),
    ("quad(uint256)", [6], (0, 0, 0, 0)),
)


def test_absent_page_sequences(harness, via_ir, profile):
    artifacts = harness.compile(SOURCE, via_yul_behavior=via_ir, extra_args=["--contract-abi", profile])
    app = harness.deploy(artifacts, "AbsentPageSequences", fund_wei=20_000_000)
    wrong = []
    for signature, arguments, expected in CALLS:
        got = invoke(harness, app, profile, signature, arguments, ["uint256"] * len(expected))
        if got != expected:
            wrong.append((signature, arguments, got, expected))
    assert not wrong, wrong
