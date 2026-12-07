"""A write whose base is a temporary: the result of a call or a struct constructor.

`fresh().a = 5`, `s.pair(4).b = 9`, `Holder(x, ys).p.a = 77`: solc accepts each and the write goes to the object
the temporary holds, which is observable when that object is shared (`x.a` is 77 afterwards) and otherwise only
through what the statement evaluates: the call runs once, an index out of range is Panic 0x32, the assignment has
a value.

The destination was resolved as if the base were a variable. A result held as one value has no address in
memory, which stopped the compiler ("Cannot resolve memory assignment destination"); a result that is not a
memory object was assigned to in place, and an assignment whose target is a call is not valid AWST (Puya:
"deserialization failed: 'SubroutineCallExpression'"). A temporary held by reference is written through its
address now, and one held as a value is first bound to a local.

Expected values are solc 0.8.38's on py-evm, the same on both pipelines; the counters show that each call ran
once, the traces the order of evaluation (the assigned value, then the base, then the index).
"""

from framework.dual import invoke
from framework.revert import Panic

SOURCE = "puyasolRegression/contracts/write_through_temporary.sol"
PANIC = None
CALLS = (  # function, takes the other contract, solc's values (PANIC: Panic 0x32)
    ("internalMember", False, (10, 20, 1)),
    ("internalNestedMember", False, (10, 2)),
    ("internalElement", False, (3,)),
    ("internalElementOutOfRange", False, PANIC),
    ("internalFixedElement", False, (4,)),
    ("internalByte", False, (5,)),
    ("internalCompound", False, (10, 6)),
    ("internalIncrement", False, (10, 7)),
    ("internalDelete", False, (10, 8)),
    ("internalAssignedValue", False, (5, 9)),
    ("internalCompoundValue", False, (13, 10)),
    ("internalOrder", False, (21,)),
    ("internalElementOrder", False, (213,)),
    ("internalReferenceMember", False, (10, 7, 13)),
    ("selfMember", False, (10, 20)),
    ("externalMember", True, (1,)),
    ("externalNestedMember", True, (2,)),
    ("externalElement", True, (3,)),
    ("externalElementOutOfRange", True, PANIC),
    ("externalFixedElement", True, (4,)),
    ("externalByte", True, (5,)),
    ("externalInnerElement", True, (6,)),
    ("externalInnerElementOutOfRange", True, PANIC),
    ("externalCompound", True, (7, 7)),
    ("externalIncrement", True, (8,)),
    ("externalDelete", True, (9,)),
    ("externalAssignedValue", True, (9, 10)),
    ("externalOrder", True, (23,)),
    ("externalReferenceMember", True, (7, 12)),
    ("constructorAlias", False, (77, 2)),
    ("constructorFresh", False, (1, 2)),
    ("constructorElement", False, (8,)),
    ("allocationElement", False, (1,)),
    ("allocationElementOutOfRange", False, PANIC),
)


def test_write_through_temporary(harness, via_ir, profile):
    artifacts = harness.compile(SOURCE, via_yul_behavior=via_ir, extra_args=["--contract-abi", profile])
    other = harness.deploy(artifacts, "TemporarySource", fund_wei=20_000_000)
    app = harness.deploy(artifacts, "WriteThroughTemporary", fund_wei=20_000_000)
    address = other.app_id.to_bytes(32, "big")
    wrong = []
    for name, external, expected in CALLS:
        signature, arguments = (f"{name}(address)", [address]) if external else (f"{name}()", [])
        if expected is PANIC:
            invoke(harness, app, profile, signature, arguments, reverts=Panic(0x32))
            continue
        got = invoke(harness, app, profile, signature, arguments, ["uint256"] * len(expected))
        if got != expected:
            wrong.append((name, got, expected))
    assert not wrong, wrong
