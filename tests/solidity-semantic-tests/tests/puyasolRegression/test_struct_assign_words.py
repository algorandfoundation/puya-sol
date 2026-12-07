"""Assigning into a packed storage struct keeps the bytes no member owns, in both solc pipelines.

A whole-struct assignment from a literal, a memory value or another storage struct, a member assignment, an
array element assignment, a storage-to-storage array copy and a push all update each member inside its word,
so a sentinel written with `sstore` into the unused bytes of a packed word survives them. Expected values are
solc's on py-evm (0.8.37, both pipelines).
"""
from framework.dual import dual_call

SOURCE = "puyasolRegression/contracts/struct_assign_words.sol"
PAD = 0x0AAA << 128
PACKED_WORD = PAD | (0x22 << 64) | 0x11
ELEM_PAD = 0x0CCC << 128
ELEM_WORD = ELEM_PAD | (4 << 64) | 3


def test_struct_assign_words(harness, via_ir):
    app = harness.deploy(harness.compile(SOURCE, via_yul_behavior=via_ir), "StructAssignWords",
                         extra_funding_microalgos=3_000_000)

    def run(sig, args=(), returns=()):
        return dual_call(harness, app, "arc4", sig, args, returns, extra_fee=60_000)

    def set_word(slot, value):
        run("setWord(uint256,uint256)", (slot, value))

    def words(first, count):
        return [run("word(uint256)", (first + i,), ("uint256",))[0] for i in range(count)]

    run("seedOther()")
    packed, _other, mixed, _arr = run("slots()", (), ("uint256",) * 4)
    data = run("arrData()", (), ("uint256",))[0]

    for sig, y, z in (("assignLiteral()", 5, 6), ("assignMemory()", 7, 8), ("assignStorage()", 0x55, 0x66),
                      ("assignMembers()", 1, 2)):
        set_word(packed, PACKED_WORD)
        run(sig)
        assert words(packed, 1) == [PAD | (z << 64) | y], sig

    for sig, a, b, c in (("assignMixed()", 1, 2, 3), ("assignMixedMemory()", 4, 5, 6)):
        set_word(mixed, 0xDD00 | 0x01)
        set_word(mixed + 2, 0xEE0000 | 0x0002)
        run(sig)
        assert words(mixed, 3) == [0xDD00 | a, b, 0xEE0000 | c], sig

    run("pushElement()")
    set_word(data, PACKED_WORD)
    set_word(data + 1, ELEM_WORD)
    run("assignArray()")
    assert words(data, 2) == [PAD | (12 << 64) | 11, ELEM_PAD | (14 << 64) | 13]

    set_word(data, PACKED_WORD)
    run("setElement(uint256)", (0,))
    assert words(data, 1) == [PAD | (22 << 64) | 21]

    set_word(data, PACKED_WORD)
    run("pushElement()")
    assert words(data, 3) == [PACKED_WORD, ELEM_PAD | (14 << 64) | 13, (2 << 64) | 1]
    assert run("values()", (), ("uint64", "uint64", "uint8", "uint256", "uint16")) == (1, 2, 4, 5, 6)
