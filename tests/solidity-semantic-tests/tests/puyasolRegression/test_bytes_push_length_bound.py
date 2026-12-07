"""Element operations on storage bytes whose length slot holds 40, 2^64 - 1, 2^64 or 2^200, and `push` on storage
arrays whose length word holds 2^256 - 1.

solc keeps the length of storage bytes as a full word: `push`, `pop`, an element read or write and `.length` work at
any of these lengths, except that its IR pipeline panics 0x41 on a `push` when the length is not below 2^64 (its
legacy pipeline has no such check and writes length + 1). The runtime here held the length as a uint64: every
operation reverted from 2^64 on, and a `push` at 2^64 - 1 reverted on the addition. A `pop` clears the popped byte
under solc's IR pipeline and that byte and those after it in its word under the legacy pipeline. The length is set
through `sstore(data.slot, 2 * n + 1)` before each call, so a data word keeps what an earlier call wrote there: the
calls run in the order of the table. Each result is the length slot and the data word of the byte touched (the byte
for a read, the length for `.length`). Results are solc 0.8.38's on py-evm.

Over bytes that assembly wrote past the length, `push(v)` replaces one byte in its word (also the first byte of a data
word), `push()` writes no byte, and `push() = v` is `push()` followed by the write (solc 0.8.39 on py-evm).

A `push` on a `T[]` at length 2^256 - 1 panics 0x41 under solc's IR pipeline; its legacy pipeline stores the element
at index 2^256 - 1 and a length of 0 (the sum mod 2^256), and the word after the length word keeps its value. Results
are solc 0.8.39's on py-evm.
"""
from framework.dual import compile_app
from framework.evm import evm_call
from framework.revert import Panic

FORMS = (("pushOnly", ("uint256", "uint256")), ("pushValue", ("uint256", "uint256")),
         ("pushAssign", ("uint256", "uint256")), ("setLast", ("uint256", "uint256")), ("getLast", ("bytes1",)),
         ("popLast", ("uint256", "uint256")), ("length", ("uint256",)))
PUSHED = 0x61 << 184, 0x62 << 184, 0x6362 << 184  # bytes 8, 8 and 7..8 of the second data word
TOP = 0x61 << 248, 0x62 << 248
RESULTS = {  # code generator -> forged length -> the result of each form (None: reverts)
    True: {
        40: ((0x53, 0), (0x53, PUSHED[0]), (0x53, PUSHED[1]), (0x51, PUSHED[2]), b"c", (0x4f, PUSHED[1]), (40,)),
        2**64 - 1: ((2**65 + 1, 0), (2**65 + 1, 0x61), (2**65 + 1, 0x62), (2**65 - 1, 0x6362), b"c",
                    (2**65 - 3, 0x62), (2**64 - 1,)),
        2**64: (None, None, None, (2**65 + 1, 0x63), b"c", (2**65 - 1, 0), (2**64,)),
        2**200: (None, None, None, (2**201 + 1, 0x63), b"c", (2**201 - 1, 0), (2**200,)),
    },
    False: {
        40: ((0x53, 0), (0x53, PUSHED[0]), (0x53, PUSHED[1]), (0x51, PUSHED[2]), b"c", (0x4f, 0), (40,)),
        2**64 - 1: ((2**65 + 1, 0), (2**65 + 1, 0x61), (2**65 + 1, 0x62), (2**65 - 1, 0x6362), b"c",
                    (2**65 - 3, 0), (2**64 - 1,)),
        2**64: ((2**65 + 3, 0), (2**65 + 3, TOP[0]), (2**65 + 3, TOP[1]), (2**65 + 1, 0x63), b"c", (2**65 - 1, 0),
                (2**64,)),
        2**200: ((2**201 + 3, 0), (2**201 + 3, TOP[0]), (2**201 + 3, TOP[1]), (2**201 + 1, 0x63), b"c",
                 (2**201 - 1, 0), (2**200,)),
    },
}


def test_bytes_element_operations_at_forged_lengths(harness, via_ir):
    app = harness.deploy(compile_app(harness, "evm/bytes_push_length_bound", via_ir, "evm"), "BytesPushLengthBound")
    wrong = []
    for length, results in RESULTS[via_ir].items():
        for (form, returns), expected in zip(FORMS, results, strict=True):
            evm_call(harness, app, "forge(uint256)", (length,), ())
            signature, arguments = (form + "()", ()) if form == "length" else (form + "(uint256)", (length,))
            if expected is None:
                evm_call(harness, app, signature, arguments, reverts=Panic(0x41))
                continue
            try:
                got = evm_call(harness, app, signature, arguments, returns, extra_fee=60_000, budget_pool=12)
            except Exception as error:  # noqa: BLE001 (every wrong call is listed, then the test fails once)
                got = type(error).__name__
            if got != (expected if isinstance(expected, tuple) else (expected,)):
                wrong.append((form, hex(length), got, expected))
    assert not wrong, "\n".join(map(repr, wrong))


ONES = 2**256 - 1
SHORT = int("4142" + "ff" * 29 + "04", 16)  # length 2; bytes 2 to 30 written past it
DIRTY_PUSHES = (  # set-up, form, index, (slot word, data word) under the IR pipeline, the same under the legacy one
    (("header", SHORT), "pushValue", 2, (int("414261" + "ff" * 28 + "06", 16), 0), None),
    (("header", SHORT), "pushOnly", 2, (int("4142ff" + "00" * 28 + "06", 16), 0),
     (int("4142" + "ff" * 29 + "06", 16), 0)),
    (("header", SHORT), "pushAssign", 2, (int("414262" + "00" * 28 + "06", 16), 0),
     (int("414262" + "ff" * 28 + "06", 16), 0)),
    (("forge", 32), "pushValue", 32, (67, 0x61 << 248 | ONES >> 8), None),
    (("forge", 64), "pushOnly", 64, (131, ONES), None),
    (("forge", 96), "pushAssign", 96, (195, 0x62 << 248 | ONES >> 8), None),
    (("forge", 40), "pushOnly", 40, (83, ONES), None),
    (("forge", 72), "pushAssign", 72, (147, int("ff" * 8 + "62" + "ff" * 23, 16)), None),
)


def test_bytes_push_over_bytes_assembly_wrote(harness, via_ir):
    """`push(v)` replaces one byte; `push()` writes none, so the new element is the byte already there, and under
    the IR pipeline a short value loses the bytes after its new length; `push() = v` is `push()` and then the write."""
    app = harness.deploy(compile_app(harness, "evm/bytes_push_length_bound", via_ir, "evm"), "BytesPushLengthBound")
    wrong = []
    for (setup, value), form, index, ir, legacy in DIRTY_PUSHES:
        if setup == "header":
            evm_call(harness, app, "header(uint256)", (value,), ())
        else:
            evm_call(harness, app, "forge(uint256)", (value,), ())
            evm_call(harness, app, "dirty(uint256,uint256)", (value // 32, ONES), ())
        got = evm_call(harness, app, form + "(uint256)", (index,), ("uint256", "uint256"), extra_fee=60_000,
                       budget_pool=12)
        expected = ir if via_ir or legacy is None else legacy
        if got != expected:
            wrong.append((form, index, hex(got[0]), hex(got[1])))
    assert not wrong, "\n".join(map(repr, wrong))


P, Q, M = (int(digit * 64, 16) for digit in "123")  # the words after the lengths, and the struct member
TOP = 2**256 - 1
PUSH_CALLS = (  # signature, returns, result under the legacy pipeline, under the IR pipeline (Panic: reverts)
    ("forge(uint256)", (0,), (), (), ()),
    ("pushValue()", (), ("uint256",) * 3, (0, P, 7), Panic(0x41)),
    ("length()", (), ("uint256",), (0,), (TOP,)),
    ("first()", (), ("uint256",), Panic(0x32), (0,)),
    ("pop()", (), ("uint256",), Panic(0x31), (TOP - 1,)),
    ("afterAll()", (), ("uint256", "uint256"), (P, Q), (P, Q)),
    ("forge(uint256)", (0,), (), (), ()),
    ("pushValue()", (), ("uint256",) * 3, (0, P, 7), Panic(0x41)),
    ("pushValue()", (), ("uint256",) * 3, (1, P, 7), Panic(0x41)),
    ("first()", (), ("uint256",), (7,), (0,)),
    ("forge(uint256)", (0,), (), (), ()),
    ("pushEmpty()", (), ("uint256",) * 3, (0, P, 7), Panic(0x41)),
    ("forge(uint256)", (1,), (), (), ()),
    ("pushMember()", (), ("uint256",) * 3, (0, M, 9), Panic(0x41)),
    ("memberB()", (), ("uint256",), (M,), (M,)),
    ("forge(uint256)", (2,), (), (), ()),
    ("pushNested()", (), ("uint256",) * 3, (0, Q, 0), Panic(0x41)),
    ("forge(uint256)", (2,), (), (), ()),
    ("pushNestedArray()", (), ("uint256",) * 3, (0, Q, 1), Panic(0x41)),
    ("afterAll()", (), ("uint256", "uint256"), (P, Q), (P, Q)),
)


def test_array_push_at_the_largest_length(harness, via_ir):
    app = harness.deploy(compile_app(harness, "evm/array_push_length_wrap", via_ir, "evm"), "ArrayPushLengthWrap")
    for signature, arguments, returns, legacy, ir in PUSH_CALLS:
        expected = ir if via_ir else legacy
        if isinstance(expected, Panic):
            evm_call(harness, app, signature, arguments, reverts=expected)
            continue
        assert evm_call(harness, app, signature, arguments, returns, extra_fee=60_000, budget_pool=12) == expected, \
            signature
