"""A copy from storage onto its own slot changes nothing; a copy between two slots builds its words from zero.

solc compares the destination's slot with the source's when a copy between two places in storage runs, and skips
the copy when they are equal, so a word of the array keeps every byte it had, the ones outside the elements too.
The copy is onto itself when the source names the destination, reaches it through a storage pointer or a function
that returns one, or is chosen when the call runs (a conditional, a mapping key, an index). A pointer of a shorter
array type set to the destination's slot counts as well: the elements past its length are not cleared. Each
contract stores a word with two elements and two bytes outside them, makes one copy and answers the word read
with `sload`. Expected values are solc 0.8.38's on py-evm, the same with both code generators.
"""
import pytest

from framework.dual import dual_call

SOURCE = "puyasolRegression/contracts/storage_copy_onto_itself.sol"
KEPT = 0x5500000000000000000000000000000000000000000000000000000000AA0807
ROWS = (  # contract, signature, arguments, the word read back
    ("Direct", "run()", (), KEPT),
    ("ThroughPointer", "run()", (), KEPT),
    ("ThroughFunction", "run()", (), KEPT),
    ("Conditional", "run(uint256)", (1,), KEPT),
    ("Conditional", "run(uint256)", (0,), 0x3),
    ("Tuple", "run()", (), KEPT),
    ("StructWhole", "run()", (), KEPT),
    ("StructMember", "run()", (), KEPT),
    ("Dynamic", "run()", (), KEPT),
    ("MappingElement", "run(uint256)", (1,), KEPT),
    ("MappingElement", "run(uint256)", (0,), 0x3),
    ("NestedElement", "run(uint256)", (1,), KEPT),
    ("NestedElement", "run(uint256)", (0,), 0x3),
    ("Wide", "run()", (), KEPT),
    ("ShorterTypeSameSlot", "run()", (), KEPT),
    ("StructArray", "run()", (), KEPT),
    ("Bytes", "run()", (), 0x313233AA00000000000000000000000000000000000000000000000000000006),
)


@pytest.mark.parametrize("contract, signature, arguments, word", ROWS,
                         ids=[row[0] + ("" if not row[2] else f"-{row[2][0]}") for row in ROWS])
def test_word_after_a_copy(harness, via_ir, profile, contract, signature, arguments, word):
    artifacts = harness.compile(SOURCE, via_yul_behavior=via_ir, extra_args=["--contract-abi", profile])
    app = harness.deploy(artifacts, contract, fund_wei=20_000_000)
    assert dual_call(harness, app, profile, signature, arguments, extra_fee=100_000) == (word,)
