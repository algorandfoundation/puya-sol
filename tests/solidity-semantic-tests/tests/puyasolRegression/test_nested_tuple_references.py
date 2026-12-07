"""References bound through a tuple inside a tuple.

`((l, m), k) = ((y, x), 1)` makes `m` one more name of the object `x` refers to. Two places matched tuple
positions one level deep:

- the walk that records which declarations share an object. A target inside an inner tuple was matched against
  the outer tuple's position and got no source, so `m` and `x` were held as two values and a write through one
  was not seen through the other. A tuple at any depth now passes its components on to the binding, which
  gives both sides a second name (test_memory_use_rules.py); the walk that feeds the other analyses carries the
  whole position path.
- the lowering of the right side. An inner component that stands for several values was lowered as a reference
  carrier only when it was written as a tuple; a call's results or a conditional between tuples were read as
  values, so the targets received copies even when every object is held by reference. Every component with a
  tuple type now takes the path of the outer tuple.

The calls: the inner tuple on the left and on the right, two levels deep, an inner tuple that is a call's
results, a conditional between nested tuples and one inside the outer tuple, the one-level forms of the same
(a conditional, a call, single-value components that are a call and a conditional), an array element as a
target, the returned object written by a modifier after the body, and storage references (slot values, bound
when the assignment runs).

Before the fixes 16 of the 22 memory calls differ from solc on both pipelines (the one-level forms were right);
with `--no-memory-promotion` 6 do. Expected values are solc 0.8.38's on py-evm, the same on both pipelines.
"""
SOURCE = "puyasolRegression/contracts/nested_tuple_references.sol"
PAIRS = "((uint256,uint256),(uint256,uint256))"
THREE, FOUR = ("uint256",) * 3, ("uint256",) * 4
CASES = (  # function, x, returned kinds, solc's values (y is (3, 4))
    ("left", [1, 2], THREE, [77, 88, 1]),
    ("left", [200, 2], THREE, [77, 88, 1]),
    ("right", [1, 2], THREE, [77, 88, 1]),
    ("right", [200, 2], THREE, [77, 88, 1]),
    ("deep", [1, 2], THREE, [77, 88, 3]),
    ("deep", [200, 2], THREE, [77, 88, 3]),
    ("fromCall", [1, 2], THREE, [77, 88, 1]),
    ("fromCall", [200, 2], THREE, [77, 88, 1]),
    ("conditional", [1, 2], FOUR, [77, 2, 3, 88]),
    ("conditional", [200, 2], FOUR, [200, 88, 77, 4]),
    ("innerConditional", [1, 2], FOUR, [77, 2, 3, 88]),
    ("innerConditional", [200, 2], FOUR, [200, 88, 77, 4]),
    ("flatConditional", [1, 2], FOUR, [77, 2, 3, 88]),
    ("flatConditional", [200, 2], FOUR, [200, 88, 77, 4]),
    ("flatCall", [1, 2], FOUR, [77, 2, 3, 88]),
    ("flatCall", [200, 2], FOUR, [77, 2, 3, 88]),
    ("components", [1, 2], FOUR, [77, 2, 3, 88]),
    ("components", [200, 2], FOUR, [77, 88, 3, 4]),
    ("element", [1, 2], THREE, [77, 88, 1]),
    ("element", [200, 2], THREE, [77, 88, 1]),
    ("late", [1, 2], ("(uint256,uint256)",), [[77, 2]]),
    ("late", [200, 2], ("(uint256,uint256)",), [[77, 2]]),
)


def check(harness, via_ir, profile, call_values, extra=()):
    artifact = harness.compile(SOURCE, via_yul_behavior=via_ir, extra_args=["--contract-abi", profile, *extra])
    app = harness.deploy(artifact, "NestedTupleReferences")
    wrong = []
    for name, x, kinds, expected in CASES:
        got = call_values(app, f"{name}{PAIRS}", [x, [3, 4]], kinds)
        if got != expected:
            wrong.append((name, x, got, expected))
    got = call_values(app, "stored()", [], THREE)
    if got != [1, 2, 1]:
        wrong.append(("stored", got))
    assert not wrong, wrong


def test_a_target_inside_an_inner_tuple_shares_its_source(harness, via_ir, profile, call_values):
    check(harness, via_ir, profile, call_values)


def test_with_every_object_held_by_reference(harness, via_ir, profile, call_values):
    check(harness, via_ir, profile, call_values, ["--no-memory-promotion"])
