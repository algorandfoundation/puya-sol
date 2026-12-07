"""Memory objects whose size is not known at compile time.

One AVM value holds at most 4,096 bytes: 127 words of a `uint256[]`. A memory object that has no proven bound,
an allocation of run-time size (`new uint256[](n)`, `new bytes(n)`) or a copy of a storage array, therefore
lives in the modelled memory, and the variable it lands in is planned that way. The builder nevertheless built
the object as one value first wherever it was not the direct initializer, right-hand side or argument, and
copied it into memory afterwards, so the program stopped at `assert` above 127 elements: as a modifier's
argument, a branch of a conditional (as initializer, right-hand side, argument, returned value, struct member,
struct constructor argument, nested), a component of a tuple declaration or assignment, an argument of a struct
constructor or an element of an inline array, `push` of a fresh allocation, the base of `.length` or of an
index, and `return f()` of a function that returns a storage pointer beside another result. With a storage
array as the source a tuple component, a modifier's argument and that `return` failed with
`--no-memory-promotion` too. A loud failure, never a wrong value.

The rule is one predicate now (`mayExceedOneValue`), shared by the analysis that plans where an object lives
and by the lowering that creates it, and the function that copies a value into memory cannot be called without
a statement of why the value fits (`OneValue`): for a value built from a source expression that the predicate
flags, the compiler stops.

Before the fix 48 of the 98 calls stop in the default build and 12 with `--no-memory-promotion`, the same ones on
both pipelines, and none returns a wrong value: 34 of the first four contracts' 66 (5 of them by reference as
well), `returnBoth()` and `tupleFromCall()` of `StorageResults` in both builds, 6 of `BoundaryAllocations`' 12
(none by reference) and 6 of `LibraryCopies`' 11 (5 by reference). The others are the neighbours that were
right: the direct forms, storage destinations, loops. `BoundaryAllocations` has constant sizes on both sides of
what one value holds (4,096 and 4,097 bytes, 127 and 128 words), where the analysis and the lowering have to
make the same choice.

`LibraryCopies`: a public library function is reached by DELEGATECALL, so it owns a copy of each memory
argument. Lowered in place, its parameter was planned without looking at the argument and the copy was made by
reading the caller's object as one value: before the fix `words(130)`, `wordsAlone(130)`, `wordsBound(130)`,
`wordsFresh(130)`, `wordsStored()` and `byteString(4200)` stop in the default build, and all but `wordsStored()`
with `--no-memory-promotion`. The parameter is now held by reference and the copy is made memory to memory,
unless every argument is known to be one value (`small`).

The arrays have 130 elements, just over the limit, to keep the calls cheap. Expected values are solc 0.8.38's
on py-evm, the same on both pipelines.
"""
import pytest

from framework.dual import dual_call

SOURCE = "puyasolRegression/contracts/runtime_sized_allocations.sol"
CASES = {  # contract: (signature, arguments, solc's value)
    "FreshAllocations": (
        ("modifierArgument(uint256)", [130], 1309),
        ("modifierArgument(uint256)", [3], 39),
        ("modifierBytes(uint256)", [4200], 42009),
        ("modifierConditional(bool,uint256)", [True, 130], 1309),
        ("conditional(bool,uint256)", [True, 130], 1307),
        ("conditional(bool,uint256)", [False, 130], 37),
        ("conditionalAssigned(bool,uint256)", [True, 130], 1307),
        ("conditionalBytes(bool,uint256)", [True, 4200], 42007),
        ("conditionalArgument(bool,uint256)", [True, 130], 1307),
        ("conditionalReturn(bool,uint256)", [True, 130], 1307),
        ("nestedConditional(uint256,uint256)", [1, 130], 1307),
        ("nestedConditional(uint256,uint256)", [2, 130], 57),
        ("tupleDeclared(uint256)", [130], 101307),
        ("tupleAssigned(uint256)", [130], 101307),
        ("inlineArray(uint256)", [130], 1307),
        ("directArgument(uint256)", [130], 1307),
        ("memberConditional(bool,uint256)", [True, 130], 1307),
        ("constructedConditional(bool,uint256)", [True, 130], 1307),
        ("storageOrFresh(bool)", [True], 1307),
        ("storageOrFresh(bool)", [False], 37),
        ("stores(uint256)", [130], 1307),
        ("baseArgument()", [], 1309),
    ),
    "AllocationConsumers": (
        ("assignLocal(uint256)", [130], 1307),
        ("assignFresh(uint256)", [130], 1300),
        ("pushLocal(uint256)", [130], 1307),
        ("pushFresh(uint256)", [130], 1300),
        ("elementFresh(uint256)", [130], 1300),
        ("mappingFresh(uint256)", [130], 1300),
        ("memberFresh(uint256)", [130], 1300),
        ("structFresh(uint256)", [130], 1301),
        ("bytesFresh(uint256)", [4200], 4200),
        ("lengthOf(uint256)", [130], 130),
        ("elementOf(uint256)", [130], 130),
        ("compared(uint256)", [100], 1),
        ("loopFresh(uint256)", [130], 3906),
    ),
    "StorageCopies": (
        ("structFromStorage()", [], 1300),
        ("structFromEither(bool)", [True], 1300),
        ("structFromEither(bool)", [False], 30),
        ("structTwo(uint256)", [130], 301307),
        ("inlineConditional(bool,uint256)", [True, 130], 1307),
        ("inlineStorage()", [], 1300),
        ("tupleConditional(bool,uint256)", [True, 130], 101307),
        ("tupleStorage()", [], 101300),
        ("tupleAssignStorage()", [], 101300),
        ("tupleAssignConditional(bool)", [True], 101300),
        ("modifierEither(bool)", [True], 1309),
        ("modifierEither(bool)", [False], 39),
        ("modifierStorage()", [], 1309),
        ("argumentStorage()", [], 1300),
        ("conditionalStorageTwo(bool)", [True], 1300),
        ("returnStorage()", [], 1300),
        ("castBytes(uint256)", [4200], 4200),
        ("conditionalCast(bool,uint256)", [True, 4200], 4200),
        ("conditionalCast(bool,uint256)", [False, 4200], 3),
        ("compoundLength(bool,uint256)", [True, 130], 130),
        ("whileFresh(uint256)", [130], 1307),
    ),
    "StorageCopyDestinations": (
        ("memberFromStorage()", [], 1300),
        ("elementFromStorage()", [], 1300),
        ("tupleMember()", [], 101300),
        ("tupleElement()", [], 101300),
        ("memberFromLocal(uint256)", [130], 1307),
        ("structFromStorageStruct()", [], 301300),
        ("storageToStorage()", [], 1300),
        ("tupleReturned()", [], 101300),
        ("ternaryMember(bool)", [True], 1300),
        ("ternaryMember(bool)", [False], 30),
    ),
    "StorageResults": (
        ("returnPointer()", [], 1300),
        ("returnBoth()", [], 101300),
        ("declaredFromCall()", [], 1300),
        ("assignedFromCall()", [], 1300),
        ("tupleFromCall()", [], 101300),
        ("memberFromCall()", [], 1300),
        ("argumentFromCall()", [], 1300),
        ("nestedStorage()", [], 201300),
        ("structArrayStorage()", [], 301300),
    ),
    "BoundaryAllocations": (
        ("tupleBytesFits()", [], 140967),
        ("tupleBytesOver()", [], 140977),
        ("tupleWordsFits()", [], 101277),
        ("tupleWordsOver()", [], 101287),
        ("conditionalBytesFits(bool)", [True], 40967),
        ("conditionalBytesOver(bool)", [True], 40977),
        ("conditionalWordsFits(bool)", [True], 1277),
        ("conditionalWordsOver(bool)", [True], 1287),
        ("modifierWordsFits()", [], 1279),
        ("modifierWordsOver()", [], 1289),
        ("lengthFits()", [], 4223),
        ("lengthOver()", [], 4225),
    ),
    "LibraryCopies": (
        ("words(uint256)", [130], 1301307),
        ("wordsAlone(uint256)", [130], 1301307),
        ("wordsBound(uint256)", [130], 1301307),
        ("wordsFresh(uint256)", [130], 1001300),
        ("wordsStored()", [], 1101300),
        ("byteString(uint256)", [4200], 1342007),
        ("pair()", [], 1300094),
        ("nestedArrays()", [], 1300023),
        ("smallFresh()", [], 30),
        ("smallLocal()", [], 300037),
        ("words(uint256)", [3], 1300037),
    ),
}


@pytest.mark.parametrize("contract", CASES)
def test_an_object_of_unknown_size_is_built_in_memory(harness, via_ir, profile, contract):
    artifact = harness.compile(SOURCE, via_yul_behavior=via_ir, extra_args=["--contract-abi", profile])
    app = harness.deploy(artifact, contract)
    wrong = []
    for sig, args, expected in CASES[contract]:
        got = dual_call(harness, app, profile, sig, args, extra_fee=300_000, budget_pool=15)
        if got != (expected,):
            wrong.append((sig, args, got, expected))
    assert not wrong, wrong
