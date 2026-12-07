"""Where a storage operand is copied to memory.

A storage reference names its slot where it is evaluated. Its contents are copied where solc's code generator
converts the operand, and that can be after the other operands of the construct ran:

- under both pipelines the components of a `return` or a tuple and the arguments of an ABI encoding are
  converted after all of them ran, a storage aggregate assigned to a storage destination is copied when it is
  stored, after the destination's index ran, and the arguments of a modifier and the components of an inline
  array are converted one by one;
- legacy converts the arguments of a struct constructor or an internal call, and the source of an assignment to
  a memory destination, as it evaluates them; via-IR after every argument ran, and after the destination's
  index ran;
- the value an internal function attached to a type is called on is converted where legacy evaluates it, after
  the arguments, and under via-IR at the member access, before them (a public library function:
  test_bound_library_receiver.py).

The builder read some of these operands at the wrong moment: a struct constructor that is built in memory (when
the struct keeps a memory argument, when assembly observes memory, with `--no-memory-promotion`) copied a storage
argument where it was evaluated; one built as a value named the slot of `m[k]` when the struct was assembled and
copied a conditional between storage references at once; a returned tuple did the same when every result is a
value; the value a bound function is called on was copied after the arguments; an assignment copied its storage
source before the destination's index ran. Each function of the fixture has a storage operand beside an operand
that writes that storage or changes what the operand names.

Before the fix, 27 of the 52 calls differ from solc under via-IR and 4 under legacy; with every object by
reference 24 and 1. Expected values are solc 0.8.38's on py-evm, per pipeline (29 calls differ between the two).
"""
import pytest
from eth_abi import encode

SOURCE = "puyasolRegression/contracts/storage_operand_copies.sol"
ONE, ARRAY_AND_ONE, BYTES = ("uint256",), ("uint256[]", "uint256"), ("bytes",)


def encoded(array, number):
    return encode(["uint256[]", "uint256"], [array, number])


def words(*values):
    return b"".join(value.to_bytes(32, "big") for value in values)


CASES = {  # contract: (signature, arguments, returned kinds, solc's values under via-IR, under legacy)
    "StructArguments": (
        ("arrayFirst()", [], ONE, [2], [1]),
        ("arrayLast()", [], ONE, [2], [1]),
        ("named()", [], ONE, [2], [1]),
        ("two()", [], ONE, [23], [11]),
        ("between()", [], ONE, [23], [11]),
        ("structFirst()", [], ONE, [50], [1]),
        ("bytesFirst()", [], ONE, [147], [18]),
        ("fixedFirst()", [], ONE, [70], [2]),
        ("designator()", [], ONE, [210], [110]),
        ("pointer()", [], ONE, [2], [1]),
        ("conditional(bool)", [True], ONE, [2], [1]),
        ("conditional(bool)", [False], ONE, [3], [1]),
        ("nested()", [], ONE, [23], [13]),
        ("returned()", [], ONE, [2], [1]),
        ("length_()", [], ONE, [2], [1]),
        ("argument()", [], ONE, [2], [1]),
        ("keeps()", [], ONE, [24], [14]),
        ("withAssembly()", [], ONE, [2], [1]),
        ("independent()", [], ONE, [2401], [1401]),
    ),
    "OtherOperands": (
        ("call_()", [], ONE, [2], [1]),
        ("callDesignator()", [], ONE, [210], [110]),
        ("callConditional(bool)", [True], ONE, [2], [1]),
        ("callConditional(bool)", [False], ONE, [3], [1]),
        ("callWritten()", [], ONE, [29], [19]),
        ("bound()", [], ONE, [1], [2]),
        ("tupleDecl()", [], ONE, [21], [21]),
        ("tupleAssign()", [], ONE, [21], [21]),
        ("tupleDesignator()", [], ONE, [1210], [1210]),
        ("ret()", [], ARRAY_AND_ONE, [[1, 7], 1], [[1, 7], 1]),
        ("retDesignator()", [], ARRAY_AND_ONE, [[10, 11], 1], [[10, 11], 1]),
        ("retConditional(bool)", [True], ARRAY_AND_ONE, [[1, 7], 1], [[1, 7], 1]),
        ("retConditional(bool)", [False], ARRAY_AND_ONE, [[5, 8, 9], 1], [[5, 8, 9], 1]),
        ("encoded()", [], BYTES, [encoded([1, 7], 1)], [encoded([1, 7], 1)]),
        ("encodedDesignator()", [], BYTES, [encoded([10, 11], 1)], [encoded([10, 11], 1)]),
        ("encodedConditional(bool)", [True], BYTES, [encoded([1, 7], 1)], [encoded([1, 7], 1)]),
        ("encodedConditional(bool)", [False], BYTES, [encoded([5, 8, 9], 1)], [encoded([5, 8, 9], 1)]),
        ("packed()", [], BYTES, [words(1, 7, 1)], [words(1, 7, 1)]),
        ("external_()", [], ONE, [2], [2]),
        ("modified()", [], ONE, [1], [1]),
        ("concat()", [], BYTES, [bytes.fromhex("010203aa")], [bytes.fromhex("010203aa")]),
        ("inlineArray()", [], ONE, [13], [13]),
        ("elementStore()", [], ONE, [2], [1]),
        ("memberStore()", [], ONE, [21], [21]),
    ),
    "AssignmentSources": (
        ("storageArray()", [], ONE, [2], [2]),
        ("storageMapping()", [], ONE, [2], [2]),
        ("storageStruct()", [], ONE, [50], [50]),
        ("storageBytes()", [], ONE, [3], [3]),
        ("memoryArray()", [], ONE, [2], [1]),
        ("memoryStruct()", [], ONE, [50], [1]),
        ("memoryBytes()", [], ONE, [3], [2]),
        ("memoryLocal()", [], ONE, [21], [21]),
        ("designator()", [], ONE, [0], [0]),
    ),
}


def check(harness, via_ir, profile, call_values, contract, extra=()):
    artifact = harness.compile(SOURCE, via_yul_behavior=via_ir, extra_args=["--contract-abi", profile, *extra])
    app = harness.deploy(artifact, contract)
    wrong = []
    for sig, args, kinds, ir, legacy in CASES[contract]:
        expected = ir if via_ir else legacy
        got = call_values(app, sig, args, kinds)
        if got != expected:
            wrong.append((sig, args, got, expected))
    assert not wrong, wrong


@pytest.mark.parametrize("contract", CASES)
def test_a_storage_operand_is_copied_where_solc_converts_it(harness, via_ir, profile, call_values, contract):
    check(harness, via_ir, profile, call_values, contract)


@pytest.mark.parametrize("contract", CASES)
def test_with_every_object_held_by_reference(harness, via_ir, profile, call_values, contract):
    check(harness, via_ir, profile, call_values, contract, ["--no-memory-promotion"])
