"""A memory object assigned to storage is stored as it is once the left side has run.

solc takes the right side's reference, runs the left side, then copies the object the reference leads to
(`contracts/stored_after_left_side.sol`). So what the left side writes into the object is stored
(`ps[bump(p)] = p`, `lists[a[0] = 7] = a`), whether the right side is a variable, a member of one, a conditional
between two or the result of a call that returns its argument, and whatever the destination is: an element of a
mapping or of an array, a member, a component of a tuple (also of one inside another, whose later components
run before the store as the left side does), a place a called function returns. A variable the left
side points at another object still gives the object it referred to (`ps[(p = P(3, 4)).a] = p` stores (1, 2)), and
a struct built on the right side holds what its arguments were when it was built. A pushed value is the other
order (solc runs the base before the argument), and `x.push() = v` is an assignment.

Every row is a call that makes one such assignment and answers three numbers of what storage holds after it.
Expected numbers are solc 0.8.39's on py-evm, the same with both code generators and with the optimizer on and off
(stored_after_left_side_solc.py --check measures them).
"""
from framework.dual import compile_app, dual_call

ROWS = (  # call, arguments, the three numbers after it
    ("structWrite()", (), (7, 2, 7)),
    ("structCall()", (), (7, 2, 7)),
    ("structRepoint()", (), (1, 2, 3)),
    ("structMemberTarget()", (), (7, 2, 7)),
    ("structElementTarget()", (), (7, 2, 7)),
    ("structPointerTarget()", (), (7, 2, 7)),
    ("structTuple()", (), (7, 2, 5)),
    ("structTupleWrite()", (), (7, 2, 5)),
    ("structNestedSource()", (), (7, 2, 7)),
    ("structConditional(bool)", (True,), (7, 2, 7)),
    ("structConditional(bool)", (False,), (7, 4, 7)),
    ("structCallResult()", (), (7, 2, 7)),
    ("structAlias()", (), (7, 2, 7)),
    ("nestedTupleWrite()", (), (7, 3, 7)),
    ("nestedTupleRepoint()", (), (1, 3, 5)),
    ("structIncrement()", (), (1, 2, 1)),
    ("structBuiltInPlace()", (), (1, 2, 7)),
    ("listWrite()", (), (2, 7, 2)),
    ("listCall()", (), (2, 7, 2)),
    ("listRepoint()", (), (2, 1, 3)),
    ("listTuple()", (), (2, 7, 5)),
    ("listPush()", (), (2, 7, 2)),
    ("listPushAssigned()", (), (2, 7, 2)),
    ("structPush()", (), (7, 2, 7)),
    ("structPushAssigned()", (), (7, 2, 7)),
    ("structPushAssignedWrite()", (), (7, 2, 7)),
    ("pairWrite()", (), (7, 2, 7)),
    ("pairCall()", (), (7, 2, 7)),
    ("bytesWrite()", (), (2, 7, 2)),
    ("textCall()", (), (3, 122, 98)),
    ("dynamicStructWrite()", (), (7, 2, 1)),
    ("dynamicStructCall()", (), (7, 2, 8)),
)


def test_a_memory_object_is_stored_as_the_left_side_leaves_it(harness, via_ir, profile):
    app = harness.deploy(compile_app(harness, "stored_after_left_side", via_ir, profile), fund_wei=20_000_000)
    differences = []
    for signature, arguments, expected in ROWS:
        got = dual_call(harness, app, profile, signature, arguments, ("uint256",) * 3, extra_fee=100_000)
        if got != expected:
            differences.append(f"{signature} {arguments} stores {got}; solc stores {expected}")
    assert not differences, f"{len(differences)} assignments differ from solc:\n" + "\n".join(differences)
