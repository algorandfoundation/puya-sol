"""Uses of a memory reference that one rule of the memory analysis alone decides.

The builder holds a memory aggregate as a stack value only while the object has one owner, and decides that from
what every reference to it is used for (test_memory_use_rules.py pins the list). Removing one piece of that
analysis at a time showed pieces that no test exercised: with the piece gone every other test still passed. Each
contract here is a program whose result depends on one of them:

- assembly that runs after the body, reaching the returned object by address and by name (also from a helper):
  the result is read at the exit, not copied at the `return`;
- a struct built from a variable and consumed in the same expression, where a later operand writes the variable:
  the struct holds the variable's object, both for an encoder and for an internal call;
- an assignment used as a value whose right side is a new object, lent to a helper that writes, and written
  through directly: the write reaches the assigned variable;
- a member and an element of what a conditional selects, and a member of a struct built in place, lent to a
  helper that writes: the write reaches the object the path starts at, whichever branch ran;
- a base constructor's argument: the base's write through its parameter is seen by the derived constructor;
- an indirect call whose candidates would be held differently: they take one representation.

Expected values are solc 0.8.38's on py-evm, the same on both pipelines.
"""
SOURCE = "puyasolRegression/contracts/memory_use_cases.sol"
PAIR, HOLDER = "(uint256,uint256)", "((uint256,uint256),uint256[])"
H, HIGH, K = [[1, 2], [5]], [[200, 2], [5]], [[7, 8], [6]]
ONE, TWO, THREE = ("uint256",), ("uint256",) * 2, ("uint256",) * 3
CASES = (  # contract, constructor arguments, (signature, arguments, returned kinds, solc's values)
    ("AssemblyByAddressAfterBody", None, (("f()", [], (PAIR,), [[77, 2]]),)),
    ("AssemblyByNameAfterBody", None, ((f"f({PAIR})", [[1, 2]], (PAIR,), [[77, 2]]),
                                       (f"g({PAIR})", [[1, 2]], (PAIR,), [[1, 88]]))),
    ("StructBuiltInPlace", None, ((f"encoded({PAIR})", [[1, 2]], ONE, [505]),
                                  (f"lent({PAIR})", [[1, 2]], ONE, [505]))),
    ("AssignmentAsArgument", None, (("f(uint256)", [1], ONE, [77]),)),
    ("AssignmentAsWriteBase", None, (("f(uint256)", [1], ONE, [77]),)),
    ("PartOfConditional", None, ((f"f({HOLDER},{HOLDER})", [H, K], TWO, [77, 7]),
                                 (f"f({HOLDER},{HOLDER})", [HIGH, K], TWO, [200, 77]),
                                 (f"g({PAIR}[],{PAIR}[])", [[[1, 2]], [[3, 4]]], TWO, [77, 3]),
                                 (f"g({PAIR}[],{PAIR}[])", [[[200, 2]], [[3, 4]]], TWO, [200, 77]))),
    ("PartOfBuiltStruct", None, ((f"f({PAIR})", [[1, 2]], ONE, [77]),)),
    ("BaseConstructorArgument", [[1, 2]], (("inBase()", [], ONE, [5]), ("inDerived()", [], ONE, [5]))),
    ("IndirectCallCandidates", None, ((f"f({PAIR},bool)", [[1, 2], False], THREE, [3, 2, 77]),
                                      (f"f({PAIR},bool)", [[1, 2], True], THREE, [4, 2, 77]))),
)


def check(harness, via_ir, profile, call_values, extra=()):
    artifact = harness.compile(SOURCE, via_yul_behavior=via_ir, extra_args=["--contract-abi", profile, *extra])
    wrong = []
    for contract, ctor_args, calls in CASES:
        app = harness.deploy(artifact, contract, ctor_args=ctor_args)
        for sig, args, kinds, expected in calls:
            got = call_values(app, sig, args, kinds)
            if got != expected:
                wrong.append((contract, sig, args, got, expected))
    assert not wrong, wrong


def test_each_use_gives_solc_values(harness, via_ir, profile, call_values):
    check(harness, via_ir, profile, call_values)


def test_with_every_object_held_by_reference(harness, via_ir, profile, call_values):
    check(harness, via_ir, profile, call_values, ["--no-memory-promotion"])
