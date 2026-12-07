"""An element of a memory object is read or written once its index has run.

solc takes the reference of the base, runs the index, then reads or writes the object the reference leads to as it
is by then (`contracts/index_runs_before_access.sol`). So what the index writes into the object is what the access
finds (`a[(a[5] = 7) - 2]` reads 7), and a base variable the index points at another object still gives the object
it referred to. That holds for a base that is a variable, a member or an element of one, and for a base that is no
variable: a conditional between two (`(c ? a : b)[(a[1] = 5) - 4]`), an inline array, a struct built in place, a
conversion. The last rows are other operands read after later code ran: the receiver of an attached function, an
argument, a mapping key, a tuple component.

Every row is a call that answers three numbers. Expected numbers are solc 0.8.39's on py-evm, the same with the
optimizer on and off; where solc's two code generators run the operands in another order the row has the numbers of
each (index_runs_before_access_solc.py --check measures them).
"""
from framework.dual import compile_app, dual_call

ROWS = (  # call, arguments, the three numbers: one tuple, or one per code generator
    ("idxReadWrite()", (), (7, 7, 0)),
    ("idxReadWriteDynamic()", (), (7, 7, 8)),
    ("idxReadRepoint()", (), (1, 4, 0)),
    ("idxWriteWrite()", (), (2, 3, 0)),
    ("idxWriteWriteDynamic()", (), (2, 3, 0)),
    ("idxWriteRepoint()", (), (4, 0, 0)),
    ("idxIncrement()", (), (2, 1, 0)),
    ("idxCompound()", (), (10, 0, 0)),
    ("idxCompoundIndex()", (), (0, 7, 0)),
    ("idxDelete()", (), (2, 0, 0)),
    ("idxTupleTarget()", (), (2, 3, 4)),
    ("idxConditionalIndex(bool)", (True,), (2, 2, 0)),
    ("idxConditionalIndex(bool)", (False,), (0, 1, 0)),
    ("idxConditionalBase(bool)", (True,), (5, 5, 3)),
    ("idxConditionalBase(bool)", (False,), (3, 5, 3)),
    ("bytesReadWrite()", (), (3, 3, 8)),
    ("bytesWriteWrite()", (), (2, 9, 100)),
    ("memberReadWrite()", (), (9, 9, 0)),
    ("memberWriteWrite()", (), (2, 3, 0)),
    ("memberWriteOther()", (), (2, 3, 0)),
    ("memberRepoint()", (), (1, 4, 0)),
    ("nestedReadWrite()", (), (7, 7, 0)),
    ("nestedWriteWrite()", (), (2, 3, 0)),
    ("nestedOuterIndex()", (), (2, 2, 0)),
    ("nestedOuterIndexWrite()", (), (5, 0, 0)),
    ("nestedDynamicRepoint()", (), (1, 4, 0)),
    ("structElementReadWrite()", (), (7, 7, 0)),
    ("structElementWriteWrite()", (), (1, 4, 0)),
    ("deepReadWrite()", (), (7, 7, 0)),
    ("receiverReadWrite()", (), (7, 7, 13)),
    ("receiverRepoint()", (), {"ir": (13, 4, 0), "legacy": (0, 4, 0)}),
    ("receiverWriteWrite()", (), (2, 3, 13)),
    ("argumentReadWrite()", (), (7, 7, 13)),
    ("keyThenWrite()", (), (5, 0, 122)),
    ("keyThenRead()", (), (6, 122, 0)),
    ("lengthThenWrite()", (), {"ir": (12, 4, 0), "legacy": (8, 4, 0)}),
    ("valueThenWrite()", (), (11, 5, 0)),
    ("returnedList()", (), (5, 5, 11)),
    ("conditionalBaseCall(bool)", (True,), (5, 5, 3)),
    ("conditionalBaseCall(bool)", (False,), (3, 5, 3)),
    ("conditionalBaseRepoint(bool)", (True,), (13, 4, 13)),
    ("conditionalBaseRepoint(bool)", (False,), (13, 4, 13)),
    ("conditionalBaseTarget(bool)", (True,), (2, 3, 0)),
    ("conditionalBaseTarget(bool)", (False,), (2, 0, 3)),
    ("conditionalMemberBase(bool)", (True,), (5, 5, 3)),
    ("conditionalMemberBase(bool)", (False,), (3, 5, 3)),
    ("conditionalElementBase(bool)", (True,), (5, 5, 3)),
    ("conditionalElementBase(bool)", (False,), (3, 5, 3)),
    ("conditionalNestedBase(bool)", (True,), (5, 5, 3)),
    ("conditionalNestedBase(bool)", (False,), (3, 5, 3)),
    ("conditionalBytesBase(bool)", (True,), (3, 3, 68)),
    ("conditionalBytesBase(bool)", (False,), (68, 3, 68)),
    ("conditionalMemberRead(bool)", (True,), (15, 7, 3)),
    ("conditionalMemberRead(bool)", (False,), (13, 7, 3)),
    ("conditionalReceiver(bool)", (True,), (7, 7, 12)),
    ("conditionalReceiver(bool)", (False,), (12, 7, 12)),
    ("inlineArrayBase()", (), (5, 5, 0)),
    ("structBase()", (), (5, 5, 0)),
    ("structBaseDynamic()", (), (5, 5, 0)),
    ("conversionBase()", (), (3, 3, 8)),
)


def expected_numbers(expected, via_ir):
    return expected["ir" if via_ir else "legacy"] if isinstance(expected, dict) else expected


def test_an_element_is_read_or_written_once_its_index_has_run(harness, via_ir, profile):
    app = harness.deploy(compile_app(harness, "index_runs_before_access", via_ir, profile), fund_wei=20_000_000)
    differences = []
    for signature, arguments, expected in ROWS:
        expected = expected_numbers(expected, via_ir)
        got = dual_call(harness, app, profile, signature, arguments, ("uint256",) * 3, extra_fee=100_000)
        if got != expected:
            differences.append(f"{signature} {arguments} answers {got}; solc answers {expected}")
    assert not differences, f"{len(differences)} calls differ from solc:\n" + "\n".join(differences)
