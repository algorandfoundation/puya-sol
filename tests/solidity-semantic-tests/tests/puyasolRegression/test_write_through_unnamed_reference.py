"""Writes whose path does not start at a variable.

`(pick ? ys : xs)[0].a = 77` writes an object that no variable of the path names: the conditional selects it.
The builder holds a memory aggregate as a value only while it has one owner. A value copy of what the
conditional selects would take the write and be dropped, so everything such a path can refer to has to be held
in memory. The rule looked only at the outermost expression of the written base: a conditional or a cast
directly under the written member was covered, one that sits further down the path was not.

What that gave, per shape: an element of the selected array then a member (`arrayElement`): the write was lost,
silently; a member of a member, `++`, `delete` and an element of a member array under a conditional, and an
element of an inline array: a compile error. The rule now asks whether the path starts at a variable at all.

The calls: a conditional directly under the write, one and two levels down, a conditional inside a conditional,
a conditional between members, `++` and `delete` through one, a cast of a member and of a conditional, an inline
array, and an assignment used as the base. Every shape runs with each branch selected.

Before the fix 2 of the 23 calls differ from solc and 5 of the 12 functions do not compile on their own.
Expected values are solc 0.8.38's on py-evm, the same on both pipelines.
"""
SOURCE = "puyasolRegression/contracts/write_through_unnamed_reference.sol"
PAIR, HOLDER = "(uint256,uint256)", "((uint256,uint256),uint256[])"
H, HIGH, K = [[1, 2], [5]], [[200, 2], [5]], [[7, 8], [6]]
TWO, THREE = ("uint256",) * 2, ("uint256",) * 3
CASES = (  # signature, arguments, returned kinds, solc's values
    (f"direct({PAIR},{PAIR})", [[1, 2], [3, 4]], TWO, [77, 3]),
    (f"direct({PAIR},{PAIR})", [[200, 2], [3, 4]], TWO, [200, 77]),
    (f"member({HOLDER},{HOLDER})", [H, K], TWO, [77, 7]),
    (f"member({HOLDER},{HOLDER})", [HIGH, K], TWO, [200, 77]),
    (f"element({HOLDER},{HOLDER})", [H, K], TWO, [77, 6]),
    (f"element({HOLDER},{HOLDER})", [HIGH, K], TWO, [5, 77]),
    (f"conditionalOfMembers({HOLDER},{HOLDER})", [H, K], TWO, [77, 7]),
    (f"conditionalOfMembers({HOLDER},{HOLDER})", [HIGH, K], TWO, [200, 77]),
    (f"increment({HOLDER},{HOLDER})", [H, K], TWO, [3, 8]),
    (f"increment({HOLDER},{HOLDER})", [HIGH, K], TWO, [2, 9]),
    (f"deleteMember({HOLDER},{HOLDER})", [H, K], TWO, [0, 8]),
    (f"deleteMember({HOLDER},{HOLDER})", [HIGH, K], TWO, [2, 0]),
    (f"arrayElement({PAIR}[],{PAIR}[])", [[[1, 2]], [[3, 4]]], TWO, [77, 3]),
    (f"arrayElement({PAIR}[],{PAIR}[])", [[[200, 2]], [[3, 4]]], TWO, [200, 77]),
    (f"nestedConditional({PAIR},{PAIR},{PAIR})", [[1, 2], [3, 4], [5, 6]], THREE, [77, 3, 5]),
    (f"nestedConditional({PAIR},{PAIR},{PAIR})", [[200, 2], [3, 4], [5, 6]], THREE, [200, 77, 5]),
    (f"nestedConditional({PAIR},{PAIR},{PAIR})", [[200, 200], [3, 4], [5, 6]], THREE, [200, 3, 77]),
    ("castMember((string,uint256))", [["AB", 1]], ("string",), ["wB"]),
    ("castOfConditional(string,string)", ["AB", "XY"], ("string", "string"), ["wB", "XY"]),
    ("castOfConditional(string,string)", ["ABC", "XY"], ("string", "string"), ["ABC", "wY"]),
    (f"inlineArray({PAIR},{PAIR})", [[1, 2], [3, 4]], TWO, [77, 3]),
    (f"assignmentBase({HOLDER},{HOLDER})", [H, K], TWO, [77, 7]),
    (f"assignmentBase({HOLDER},{HOLDER})", [HIGH, K], TWO, [200, 77]),
)


def check(harness, via_ir, profile, call_values, extra=()):
    artifact = harness.compile(SOURCE, via_yul_behavior=via_ir, extra_args=["--contract-abi", profile, *extra])
    app = harness.deploy(artifact, "WriteThroughUnnamedReference")
    wrong = []
    for sig, args, kinds, expected in CASES:
        got = call_values(app, sig, args, kinds)
        if got != expected:
            wrong.append((sig, args, got, expected))
    assert not wrong, wrong


def test_a_write_reaches_the_object_an_unnamed_path_selects(harness, via_ir, profile, call_values):
    check(harness, via_ir, profile, call_values)


def test_with_every_object_held_by_reference(harness, via_ir, profile, call_values):
    check(harness, via_ir, profile, call_values, ["--no-memory-promotion"])
