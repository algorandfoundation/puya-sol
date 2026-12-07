"""Deleting a storage struct clears the words solc's selected pipeline clears, and no others.

Both solc pipelines skip a mapping member: its root word keeps whatever inline assembly put there. The legacy
pipeline (GenericStorageItem::setToZero) masks each packed member's bytes out of its word, so bytes no member
owns survive; the IR pipeline (clearStorageStructFunction) stores zero to every word that holds a member. The
same clears run for `pop` and `delete` on arrays of structs; shrinking an array by assignment goes through
solc's shared Yul copy in both pipelines, which zeroes the whole word. Sentinels are written and read with
`sstore`/`sload`. Expected values are solc's on py-evm (0.8.37, both pipelines).
"""
from framework.dual import dual_call

SOURCE = "puyasolRegression/contracts/struct_delete_words.sol"
PAD = 0x0AAA << 128
PACKED_WORD = PAD | (0x22 << 64) | 0x11
TAIL_WORD = 0xBB00 | 0xAA
ELEM_PAD = 0x0CCC << 128
ELEM_WORD = ELEM_PAD | (4 << 64) | 3


def test_struct_delete_words(harness, via_ir):
    app = harness.deploy(harness.compile(SOURCE, via_yul_behavior=via_ir), "StructDeleteWords",
                         extra_funding_microalgos=3_000_000)

    def run(sig, args=(), returns=()):
        return dual_call(harness, app, "arc4", sig, args, returns, extra_fee=60_000)

    def set_word(slot, value):
        run("setWord(uint256,uint256)", (slot, value))

    def words(first, count):
        return [run("word(uint256)", (first + i,), ("uint256",))[0] for i in range(count)]

    kept = 0 if via_ir else 1  # legacy keeps the bytes no member owns
    packed, with_map, outer, packed_arr, map_arr = run("slots()", (), ("uint256",) * 5)
    data = run("arrData()", (), ("uint256",))[0]

    # Words never written: the legacy form reads them before writing.
    run("deletePacked()")
    run("deleteOuter()")
    assert words(packed, 1) + words(outer, 4) == [0] * 5

    run("seed()")

    set_word(packed, PACKED_WORD)
    run("deletePacked()")
    assert words(packed, 1) == [PAD * kept]

    set_word(with_map + 1, 0x5EED)
    run("deleteWithMap()")
    assert words(with_map, 3) == [0, 0x5EED, 0]

    set_word(outer + 2, 0x5EED2)
    set_word(outer + 3, TAIL_WORD)
    run("deleteOuter()")
    assert words(outer, 4) == [0, 0, 0x5EED2, 0xBB00 * kept]

    set_word(data + 1, ELEM_WORD)
    run("popPacked()")
    assert run("arrLength()", (), ("uint256",)) == (1,)
    assert words(data, 2) == [(2 << 64) | 1, ELEM_PAD * kept]

    set_word(data + 1, ELEM_WORD)
    set_word(packed_arr, 2)
    run("assignShorter()")
    assert run("arrLength()", (), ("uint256",)) == (1,)
    assert words(data, 2) == [(8 << 64) | 9, 0]

    set_word(data, PACKED_WORD)
    set_word(data + 1, ELEM_WORD)
    set_word(packed_arr, 2)
    run("deleteArr()")
    assert run("arrLength()", (), ("uint256",)) == (0,)
    assert words(data, 2) == [PAD * kept, ELEM_PAD * kept]

    set_word(map_arr + 1, 0x5EED3)
    set_word(map_arr + 4, 0x5EED4)
    run("deleteMapArr()")
    assert words(map_arr, 6) == [0, 0x5EED3, 0, 0, 0x5EED4, 0]

    assert run("mapValues()", (), ("uint256",) * 4) == (3, 4, 6, 10)
    assert run("values()", (), ("uint64", "uint64", "uint256", "uint256", "uint256", "uint256", "uint8")) == (0,) * 7
