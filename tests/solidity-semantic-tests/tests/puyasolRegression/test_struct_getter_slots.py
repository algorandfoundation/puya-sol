"""The public getter of a struct that is reached through a mapping, two mappings, an array, a fixed array or an array
inside a mapping returns several members, each read at the struct's first slot: whole words, packed fields, a string
between two words, and a struct of which the getter returns one member. Unset entries and indices past the end
included. Expectations: solc 0.8.38 on an EVM."""
from framework.dual import compile_app, dual_call

REVERTS = None  # in place of results: the call reverts
UINT256 = ("uint256",)
UINT256_STRING_UINT256 = ("uint256", "string", "uint256")
UINT256_UINT256_UINT256 = ("uint256", "uint256", "uint256")

STRUCT_GETTER_SLOTS = (  # signature, arguments, result types, results
    ("byId(uint256)", (1,), UINT256_UINT256_UINT256, (10, 20, 30)),
    ("byId(uint256)", (2,), UINT256_UINT256_UINT256, (40, 50, 60)),
    ("byId(uint256)", (3,), UINT256_UINT256_UINT256, (0, 0, 0)),
    ("nested(uint256,uint256)", (1, 2), UINT256_UINT256_UINT256, (11, 21, 31)),
    ("nested(uint256,uint256)", (2, 3), UINT256_UINT256_UINT256, (41, 51, 61)),
    ("nested(uint256,uint256)", (1, 1), UINT256_UINT256_UINT256, (0, 0, 0)),
    ("packed(uint256)", (1,), ("uint64", "bytes20", "uint32", "uint256", "bool"), (10,
     bytes.fromhex("000000000000000000000000000000000000001e"), 20, 60, True)),
    ("packed(uint256)", (2,), ("uint64", "bytes20", "uint32", "uint256", "bool"), (40,
     bytes.fromhex("000000000000000000000000000000000000003c"), 50, 150, True)),
    ("packed(uint256)", (3,), ("uint64", "bytes20", "uint32", "uint256", "bool"), (0, bytes(20), 0, 0, False)),
    ("texts(uint256)", (1,), UINT256_STRING_UINT256, (10, "name", 30)),
    ("texts(uint256)", (5,), UINT256_STRING_UINT256, (0, "", 0)),
    ("ones(uint256)", (1,), UINT256, (40,)),
    ("ones(uint256)", (2,), UINT256, (100,)),
    ("list(uint256)", (0,), UINT256_UINT256_UINT256, (10, 20, 30)),
    ("list(uint256)", (1,), UINT256_UINT256_UINT256, (40, 50, 60)),
    ("list(uint256)", (2,), UINT256_UINT256_UINT256, REVERTS),
    ("single()", (), UINT256_UINT256_UINT256, (60, 50, 40)),
    ("lists(uint256,uint256)", (1, 0), UINT256_UINT256_UINT256, (10, 10, 10)),
    ("lists(uint256,uint256)", (1, 1), UINT256_UINT256_UINT256, (20, 20, 20)),
    ("lists(uint256,uint256)", (2, 1), UINT256_UINT256_UINT256, (50, 50, 50)),
    ("lists(uint256,uint256)", (1, 2), UINT256_UINT256_UINT256, REVERTS),
    ("fixedList(uint256)", (0,), UINT256_UINT256_UINT256, (0, 0, 0)),
    ("fixedList(uint256)", (1,), UINT256_UINT256_UINT256, (30, 30, 30)),
    ("fixedList(uint256)", (2,), UINT256_UINT256_UINT256, (60, 60, 60)),
    ("fixedList(uint256)", (3,), UINT256_UINT256_UINT256, REVERTS),
    ("set(uint256,uint256,uint256,uint256)", (3, 7, 8, 9), UINT256, (3,)),
    ("byId(uint256)", (3,), UINT256_UINT256_UINT256, (7, 8, 9)),
    ("list(uint256)", (2,), UINT256_UINT256_UINT256, (7, 8, 9)),
    ("lists(uint256,uint256)", (3, 1), UINT256_UINT256_UINT256, (8, 8, 8)),
    ("single()", (), UINT256_UINT256_UINT256, (9, 8, 7)),
    ("fixedList(uint256)", (0,), UINT256_UINT256_UINT256, (9, 9, 9)),
    ("packed(uint256)", (3,), ("uint64", "bytes20", "uint32", "uint256", "bool"), (7,
     bytes.fromhex("0000000000000000000000000000000000000009"), 8, 24, True)),
    ("nested(uint256,uint256)", (3, 4), UINT256_UINT256_UINT256, (8, 9, 10)),
    ("ones(uint256)", (3,), UINT256, (16,)),
    ("texts(uint256)", (3,), UINT256_STRING_UINT256, (7, "name", 9)),
)


def test_struct_getter_slots(harness, profile):
    app = harness.deploy(compile_app(harness, "struct_getter_slots", True, profile), "StructGetterSlots")
    wrong = []
    for sig, args, kinds, values in STRUCT_GETTER_SLOTS:
        try:
            got = dual_call(harness, app, profile, sig, args, kinds, reverts=values is REVERTS)
        except Exception as error:  # the harness raises on another outcome than the row's
            got = f"{type(error).__name__}: {error}"[:300]
        if got != values:
            wrong.append((sig, args, got, values))
    assert not wrong, (len(wrong), wrong[:20])
