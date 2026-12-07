"""A reference stored into an object that is reached through a call's result.

`same(h).p = y` stores `y`'s reference into the object `h` refers to: `h.p` and `y` are one object afterwards.
The builder holds a memory aggregate as a value only while it has one owner, so the store has to count as a
second name for `y`'s object. The walk that recorded bindings added the edge only when the target's path
started at a variable (`h.p = y`, `(c ? k : h).p = y`); a path that starts at a call's result recorded nothing,
`h` and `y` were held as two values, and a write through one was not seen through the other. A store now names
the stored object and what the target sits in, whatever the target's path starts at: here the result of
`same`, which is its parameter, which `h` is lent to.

The calls: a write through the stored reference and through the holder after the store, an array element, a
call inside the call, a call that returns a part of its argument, a holder that is a local, and the two forms
that were right (a path that starts at a variable, a conditional between variables).

Before the fix the first six calls differ from solc on both pipelines. Expected values are solc 0.8.38's on
py-evm, the same on both pipelines.
"""
SOURCE = "puyasolRegression/contracts/reference_store_through_call.sol"
PAIR, HOLDER = "(uint256,uint256)", "((uint256,uint256),uint256[])"
H, K, Y = [[1, 2], [5]], [[7, 8], [5]], [3, 4]
TWO, THREE = ("uint256",) * 2, ("uint256",) * 3
CASES = (  # signature, arguments, returned kinds, solc's values
    (f"thenSource({HOLDER},{PAIR})", [H, Y], TWO, [77, 77]),
    (f"thenHolder({HOLDER},{PAIR})", [H, Y], TWO, [88, 88]),
    (f"element({PAIR}[],{PAIR})", [[[1, 2], [5, 6]], Y], TWO, [77, 77]),
    (f"nestedCalls({HOLDER},{PAIR})", [H, Y], TWO, [77, 77]),
    (f"partOfArgument({HOLDER}[],{PAIR})", [[H, K], Y], TWO, [77, 77]),
    (f"localHolder({PAIR},{PAIR})", [[1, 2], Y], TWO, [66, 2]),
    (f"direct({HOLDER},{PAIR})", [H, Y], TWO, [77, 77]),
    (f"conditional({HOLDER},{HOLDER},{PAIR})", [H, K, Y], THREE, [77, 7, 77]),
    (f"conditional({HOLDER},{HOLDER},{PAIR})", [[[200, 2], [5]], K, Y], THREE, [200, 77, 77]),
)


def check(harness, via_ir, profile, call_values, extra=()):
    artifact = harness.compile(SOURCE, via_yul_behavior=via_ir, extra_args=["--contract-abi", profile, *extra])
    app = harness.deploy(artifact, "ReferenceStoreThroughCall")
    wrong = []
    for sig, args, kinds, expected in CASES:
        got = call_values(app, sig, args, kinds)
        if got != expected:
            wrong.append((sig, args, got, expected))
    assert not wrong, wrong


def test_a_store_through_a_call_result_shares_the_stored_object(harness, via_ir, profile, call_values):
    check(harness, via_ir, profile, call_values)


def test_with_every_object_held_by_reference(harness, via_ir, profile, call_values):
    check(harness, via_ir, profile, call_values, ["--no-memory-promotion"])
