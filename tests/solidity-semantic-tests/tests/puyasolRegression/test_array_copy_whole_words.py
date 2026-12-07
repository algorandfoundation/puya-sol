"""A copy into a storage array leaves every word of the destination holding the elements and zeros.

solc builds each word such a copy writes from zero and zeroes the words it leaves behind, so nothing a word held
outside the elements survives: the bytes past the last element, the bytes of a word no element uses (two of every
word of `uint24`, fifteen of a word of `uint136`), the words of a longer destination past what was copied. Only
assembly, or a storage layout reused after an upgrade, can leave bytes there and read them back. Array values
written one element at a time kept them: a converting copy at any size, a copy from memory or calldata of a value
that fits one AVM value, a same-type copy onto such a destination, an array that is a struct's member or is pushed.
Each contract puts ones in every byte of one word, makes one copy (or a delete or a pop) and answers a word read
with `sload`. Expected values are solc 0.8.38's on py-evm, the same with both code generators.
"""
import pytest

from framework.dual import dual_call

SOURCE = "puyasolRegression/contracts/array_copy_whole_words.sol"
TWENTY = [i + 1 for i in range(20)]
ROWS = (  # contract, signature, arguments, the word read back
    ("ConvertLarge", "run()", (), 0x9),
    ("ConvertSmall", "run()", (), 0x9000000000000),
    ("ConvertOdd", "run()", (), 0x9000000000000000000000007),
    ("SameLargeDirtySource", "run()", (), 0x9),
    ("SameSmallDirtySource", "run()", (), 0x9ffffffffffff),
    ("SameOddDirtySource", "run()", (), 0x9ffffffffffffffffff000007),
    ("SameLargeDirtyTarget", "run()", (), 0x9),
    ("SameSmallDirtyTarget", "run()", (), 0x9000000000000),
    ("MemoryLarge", "run()", (), 0x9),
    ("MemorySmall", "run()", (), 0x9000000000000),
    ("MemoryConvertSmall", "run()", (), 0x9000000000000),
    ("CalldataSmall", "run(uint16[20])", (TWENTY,), 0x14001300120011),
    ("DeleteLarge", "run()", (), 0x0),
    ("DeleteSmall", "run()", (), 0x0),
    ("DynamicConvert", "run()", (), 0x14001300120011),
    ("DynamicSameDirtySource", "run()", (), 0x14001300120011),
    ("ConvertOddFull", "run()", (), 0x9000000000000000000000000000000000000000000000000000007),
    ("SameOddFullDirtySource", "run()", (), 0x9ffffffffffffffffffffffffffffffffffffffffffffffff000007),
    ("SameOddFullDirtyTarget", "run()", (), 0x9000000000000000000000000000000000000000000000000000007),
    ("SameOddLargeDirtySource", "run()", (), 0x9ffffffffffffffffffffffffffffffffffffffffffffffff000007),
    ("MemoryOddFull", "run()", (), 0x9000000000000000000000000000000000000000000000000000007),
    ("DynamicSameDirtyTarget", "run()", (), 0x14001300120011),
    ("DynamicShrink", "run(uint256)", (1,), 0x14001300120011),
    ("DynamicShrink", "run(uint256)", (2,), 0x0),
    ("DynamicPop", "run()", (), 0x1110110),
    ("AddressSameDirtySource", "run()", (), 0x1234),
    ("AddressSameDirtyTarget", "run()", (), 0x1234),
    ("AddressDynamicDirtySource", "run()", (), 0x1234),
    ("BytesDirtyTarget", "run()", (), 0x3334353637383940410000000000000000000000000000000000000000000000),
    ("BytesMemoryDirtyTarget", "run()", (), 0x3334353637383940410000000000000000000000000000000000000000000000),
    ("CalldataDynamic", "run(uint16[])", (TWENTY,), 0x14001300120011),
    ("MemoryDynamic", "run()", (), 0x9000000000000),
    ("WideSame", "run()", (), 0x7),
    ("WideConvert", "run()", (), 0x7),
    ("LongerTarget", "run(uint256)", (1,), 0x9000000000000),
    ("LongerTarget", "run(uint256)", (2,), 0x0),
    ("LongerTargetConvert", "run(uint256)", (1,), 0x9000000000000),
    ("LongerTargetConvert", "run(uint256)", (2,), 0x0),
    ("ShortSame", "run()", (), 0x900000000000000000000000000000007),
    ("ShortMemory", "run()", (), 0x900000000000000000000000000000007),
    ("ShortConvert", "run()", (), 0x900000000000000000000000000000007),
    ("StructMember", "run()", (), 0x9000000000000),
    ("BoolArray", "run()", (), 0x100000000000000),
    ("PushedArray", "run()", (), 0x9000000000000),
)


@pytest.mark.parametrize("contract, signature, arguments, word", ROWS,
                         ids=[row[0] + ("" if row[1] != "run(uint256)" else f"-{row[2][0]}") for row in ROWS])
def test_word_of_a_copied_array(harness, via_ir, profile, contract, signature, arguments, word):
    artifacts = harness.compile(SOURCE, via_yul_behavior=via_ir, extra_args=["--contract-abi", profile])
    app = harness.deploy(artifacts, contract, fund_wei=80_000_000)
    assert dual_call(harness, app, profile, signature, arguments, extra_fee=600_000, budget_pool=16) == (word,)
