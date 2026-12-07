"""A copy between two places in storage whose words overlap runs in solc's order, whatever its size.

The source is a storage pointer set in assembly a few words below or above its destination (`copy(below, above)`).
solc's copy functions read and write in one fixed order (both code generators share them, legacy copies a struct
member by member as well): a struct member by member, each value member read and then written into its bytes; a
value array a word at a time, the next source word read before the word before it is written (a source one word
below copies as it was, one two words below sees its third word overwritten); elements of another type converted
into the lanes of a word built from zero, a source word read when the one before it is used up; an array's new
length stored and the elements past it cleared (with a packed array, the bytes of the last kept word past the
elements) before the first element is copied; bytes data one word at a time, the last keeping only the value's
bytes, the slot word last, a short value read from its slot after the old data words are cleared. A state
variable initializer and `push` copy the same way.

The compiler read a source that fits one AVM value whole and wrote it whole (a struct, a static array, a dynamic
array from a static one, an initializer, `push(x)`), moved value arrays a storage page run at a time, cleared an
array's tail after its copy, and wrote a bytes slot word first and every data word whole.

Each contract writes the words it reads, makes one copy and answers the words the copy leaves. Expected values are
solc 0.8.38's (1835d247) on py-evm, the same with both code generators.
"""
import pytest

from framework.dual import compile_app, dual_call

ROWS = (  # contract, signature, arguments, the words after
    # struct S { uint256 a; b; c; d; } at slots 4..7, slot i holding 100 + i.
    ("StructCopy", "copy(uint256,uint256)", (1, 0), (103, 103, 103, 103)),
    ("StructCopy", "copy(uint256,uint256)", (2, 0), (102, 103, 102, 103)),
    ("StructCopy", "copy(uint256,uint256)", (3, 0), (101, 102, 103, 101)),
    ("StructCopy", "copy(uint256,uint256)", (0, 1), (105, 106, 107, 108)),
    ("StructCopy", "tuple(uint256,uint256)", (1, 0), (103, 103, 103, 103)),
    # struct P { uint128 a; uint128 b; uint256 c; uint64 d; uint64 e; uint128 f; }, word i four lanes of i + 1.
    ("PackedStructCopy", "copy(uint256,uint256)", (1, 0),
     (0x30000000000000003, 0x30000000000000003, 0x3000000000000000300000000000000030000000000000003, 3, 3,
      0x30000000000000003)),
    ("PackedStructCopy", "copy(uint256,uint256)", (0, 1),
     (0x50000000000000005, 0x50000000000000005, 0x6000000000000000600000000000000060000000000000006, 7, 7,
      0x70000000000000007)),
    # struct N { uint256 x; Inner { p; q; } inner; uint256[2] arr; uint256 y; }: (x, p, q, arr[0], arr[1], y)
    ("NestedStructCopy", "copy(uint256,uint256)", (1, 0), (105, 105, 105, 105, 109, 109)),
    ("NestedStructCopy", "copy(uint256,uint256)", (2, 0), (104, 105, 104, 105, 104, 105)),
    # uint256[4] at slots 4..7; a uint256[2] source into it.
    ("ArrayCopy", "copy(uint256,uint256)", (1, 0), (103, 104, 105, 106)),
    ("ArrayCopy", "copy(uint256,uint256)", (2, 0), (102, 103, 102, 103)),
    ("ArrayCopy", "copy(uint256,uint256)", (3, 0), (101, 102, 103, 101)),
    ("ArrayCopy", "copy(uint256,uint256)", (0, 1), (105, 106, 107, 108)),
    ("ArrayCopy", "shorter(uint256,uint256)", (0, 2), (0, 0, 0, 0)),
    ("ArrayCopy", "shorter(uint256,uint256)", (1, 0), (103, 104, 0, 0)),
    # uint128[5] at slots 3..5: the three words.
    ("PackedArrayCopy", "copy(uint256,uint256)", (2, 0), (101, 102, 101)),
    ("PackedArrayCopy", "copy(uint256,uint256)", (0, 1), (104, 105, 106)),
    # uint256[2][3] at slots 6..11.
    ("NestedArrayCopy", "copy(uint256,uint256)", (1, 0), (105, 106, 106, 108, 108, 110)),
    ("NestedArrayCopy", "copy(uint256,uint256)", (2, 0), (104, 105, 104, 105, 104, 105)),
    # uint256[] of `old` elements 200 + i; a uint256[2] around its data: (length, data words 0..3).
    ("DynamicArrayCopy", "copy(uint256,uint256,uint256)", (4, 0, 2), (2, 0, 0, 0, 0)),
    ("DynamicArrayCopy", "copy(uint256,uint256,uint256)", (4, 0, 1), (2, 201, 0, 0, 0)),
    ("DynamicArrayCopy", "copy(uint256,uint256,uint256)", (4, 1, 0), (2, 0, 200, 0, 0)),
    # uint64[] of 7 elements 0x11 * (i + 1); a uint64[5] or uint64[2] at its second data word: (length, words 0, 1).
    ("PackedDynamicCopy", "copy(uint256,uint256)", (5, 1), (5, 0x55, 0)),
    ("PackedDynamicCopy", "copy(uint256,uint256)", (2, 1), (2, 0, 0)),
    # uint16[40] at slots 3..5 from a uint8[40], slot i holding i + 1 in each byte: the three words.
    ("ConvertingCopy", "copy(uint256,uint256)", (1, 0),
     (0x3000300030003000300030003000300030003000300030003000300030003,
      0x3000300030003000300030003000300030003000300030003000300030003, 0x3000000030000000300000003)),
    ("ConvertingCopy", "copy(uint256,uint256)", (0, 1),
     (0x5000500050005000500050005000500050005000500050005000500050005,
      0x5000500050005000500050005000500050005000500050005000500050005, 0x60006000600060006000600060006)),
    # uint64[40] from a uint8[40]: (wide[0], wide[31], wide[32], wide[39]).
    ("WideningCopy", "copy(uint256,uint256)", (1, 0), (3, 3, 3, 0)),
    # uint16[] of 20 elements shrunk to 17 from a uint8[17] at its second data word: (length, words 0..2).
    ("DynamicConvertingCopy", "copy(uint256)", (1,), (17, 0x110011, 0, 0)),
    # struct T { uint256 x; uint256 y; }: T[3] at slots 6..11; T[] of (10, 11), (12, 13), (14, 15).
    ("StructArrayCopy", "copyFixed(uint256,uint256)", (1, 0), (105, 105, 105, 105, 105, 105)),
    ("StructArrayCopy", "copyFixed(uint256,uint256)", (2, 0), (104, 105, 104, 105, 104, 105)),
    ("StructArrayCopy", "copyDynamic(uint256,uint256)", (1, 0), (2, 0, 0, 0, 0, 0)),
    ("StructArrayCopy", "copyDynamic(uint256,uint256)", (0, 1), (2, 11, 12, 13, 0, 0)),
    ("StructArrayCopy", "element()", (), (0, 0, 3)),
    ("StructArrayCopy", "pushed(bool)", (False,), (3, 4, 4)),
    ("StructArrayCopy", "pushed(bool)", (True,), (3, 4, 4)),
    # bytes: the slot word after the copy, and data words.
    ("BytesCopy", "shortFromData()", (), (6,)),
    ("BytesCopy", "headLast()", (),
     (141, 0x3031323334353637383930313233343536373839303132333435363738393031,
      0x7879000000000000000000000000000000000000000000000000000000000004)),
    ("BytesCopy", "dirtyShort()", (), (0x6869000000000000000000000000000000000000000000000000000000000004,)),
    # S t = pick(), pick() the struct one slot below t (w0 = 10, w1 = 11).
    ("InitializerCopy", "get()", (), (11, 11, 11)),
)


@pytest.mark.parametrize("contract", list(dict.fromkeys(row[0] for row in ROWS)))
def test_overlapping_storage_copy_in_solc_order(harness, via_ir, profile, contract):
    app = harness.deploy(compile_app(harness, "storage_copy_overlap", via_ir, profile), contract,
                         fund_wei=40_000_000)
    differences = []
    for _, signature, arguments, after in (row for row in ROWS if row[0] == contract):
        got = dual_call(harness, app, profile, signature, arguments, ("uint256",) * len(after), extra_fee=300_000,
                        budget_pool=16)
        if got != after:
            differences.append(f"{signature} {arguments} leaves {got}; solc leaves {after}")
    assert not differences, f"{len(differences)} copies differ from solc:\n" + "\n".join(differences)
