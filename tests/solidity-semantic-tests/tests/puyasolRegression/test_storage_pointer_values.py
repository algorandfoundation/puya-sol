"""A storage pointer's slot handle reaching a value or memory place, and storage pointers bound
through conditional tuples and modifier chains.

A `T storage` local, parameter or call result lowers to a slot handle (a biguint slot, or a
(bytes[32], uint64) anchor handle). Wherever solc converts it to memory it copies the stored value:
writing the copy leaves storage alone and writing storage leaves the copy alone. A storage
pointer bound through a conditional tuple or returned through a modifier chain writes the slot
it names. Before the copy, ternary and modifier fixes (StoragePointerCopies / Ternaries / Modifiers) and before the
conversion-site fix (StoragePointerConversions) these failed to compile: puya's "cannot encode
(bytes[32],uint64,) to (...)", "assignment target type differs from expression value type" or
"Tuple type mismatch". Expectations: solc 0.8 semantics, legacy and via-IR agree; each function
re-initialises the state it reads, so one deployment serves every call. Both memory models
(promoted values and --no-memory-promotion arena pointers) take different conversion paths.
"""

from itertools import product

import pytest

from framework import as_int

VALUES = "puyasolRegression/contracts/storage_pointer_values.sol"
CONVERSIONS = "puyasolRegression/contracts/storage_pointer_conversions.sol"
PROMOTION = pytest.mark.parametrize("promotion", [True, False], ids=["promoted", "no-promotion"])


def deploy(harness, source, contract, via_ir, promotion):
    artifacts = harness.compile(source, via_yul_behavior=via_ir,
                                extra_args=[] if promotion else ["--no-memory-promotion"])
    return harness.deploy(artifacts, contract, extra_funding_microalgos=10_000_000)


def returns(harness, app, signature, *args):
    result = harness.call(app, signature, *args, budget_pool=16).abi_return
    return tuple(map(as_int, result)) if isinstance(result, (list, tuple)) else (as_int(result),)


@pytest.mark.parametrize("via_ir", [False, True])
@PROMOTION
def test_storage_pointer_copies(harness, via_ir, promotion):
    """`m = p` / `m = f()` into a memory local, array element, struct field or parameter copies."""
    app = deploy(harness, VALUES, "StoragePointerCopies", via_ir, promotion)
    # (copy.a after writing the copy, copy.b, copy.c, storage a, storage c after writing storage)
    assert returns(harness, app, "assignLocal()") == (100, 2, 3, 1, 33)
    assert returns(harness, app, "assignCall()") == (100, 2, 3, 1, 33)
    # ma[0] and ma[1] are separate copies, both taken before storage changed.
    assert returns(harness, app, "assignElement()") == (100, 3, 1, 3, 1)
    assert returns(harness, app, "assignFixedElement()") == (1, 99, 3, 2, 0)
    # w copied before the storage write, v after it.
    assert returns(harness, app, "assignField()") == (100, 3, 1, 33, 1)
    # Rebinding a memory parameter to a copy leaves the caller's object alone.
    assert returns(harness, app, "assignParam()") == (100, 1, 50)
    # `m = n = p`: n is a copy, m is n; a later storage write reaches neither.
    assert returns(harness, app, "assignChain()") == (1, 1, 3, 77)
    # Dynamic and fixed arrays: (mu.length, mu[0], u1[0], u1.length, m3[1], f1[1]).
    assert returns(harness, app, "assignArrays()") == (3, 100, 1, 4, 100, 8)
    # bytes and string: (mb.length, mb[0], b1[0], ms.length, s1.length after rewriting s1).
    assert returns(harness, app, "assignBytes()") == (2, 0xff, 1, 3, 6)
    # A struct with dynamic members, and an element of a storage array local.
    assert returns(harness, app, "assignNested()") == (1, 99, 11, 100, 10)


@pytest.mark.parametrize("via_ir", [False, True])
@PROMOTION
def test_storage_pointer_ternaries(harness, via_ir, promotion):
    """A storage pointer bound through a conditional tuple writes the chosen slot, whatever the
    shape of each branch's place (state struct, member, mapping entry, array element, local, call)."""
    app = deploy(harness, VALUES, "StoragePointerTernaries", via_ir, promotion)
    for c in (True, False):
        # (n, first place's a, second place's a): the chosen one becomes 50.
        assert returns(harness, app, "tupleState(bool)", c) == ((1, 50, 4) if c else (2, 1, 50))
        assert returns(harness, app, "tupleStateMap(bool)", c) == ((1, 50, 7) if c else (2, 1, 50))
        assert returns(harness, app, "tupleElementLocal(bool)", c) == ((1, 50, 1) if c else (2, 10, 50))
        assert returns(harness, app, "tupleCallMap(bool)", c) == ((1, 50, 7) if c else (2, 1, 50))
        assert returns(harness, app, "tupleSingle(bool)", c) == ((1, 50, 4) if c else (2, 13, 50))
        # (single.a, mp[1].a, arr[0].a, s.q.a): two storage components chosen together.
        assert returns(harness, app, "tupleTwo(bool)", c) == ((50, 60, 10, 4) if c else (13, 7, 50, 60))
        # A tuple assignment re-points an existing storage local.
        assert returns(harness, app, "tupleReassign(bool)", c) == ((1, 1, 50, 7) if c else (2, 1, 4, 50))
        # (a.a, b.a, b.c, s.p.c, s.q.c): b is a copy made at the binding, a the chosen slot.
        assert returns(harness, app, "tupleStorageAndMemory(bool)", c) == (
            (1, 77, 3, 55, 6) if c else (4, 77, 6, 3, 55))
        # (x, m.a, m.c, s.p.a, s.p.c): a memory binding of a storage tuple is a copy.
        expected = (1, 77, 3, 1, 55) if c else (2, 77, 6, 1, 55)
        assert returns(harness, app, "tupleMemory(bool)", c) == expected
        assert returns(harness, app, "tupleAssignMemory(bool)", c) == expected
        # (n, b1.length, b2.length), (u1.length, u2.length, pushed), (m1[5], m2[5]).
        assert returns(harness, app, "tupleBytes(bool)", c) == ((1, 3, 1) if c else (2, 2, 2))
        assert returns(harness, app, "tupleArray(bool)", c) == ((4, 2, 1) if c else (3, 3, 2))
        assert returns(harness, app, "tupleMapping(bool)", c) == ((11, 0) if c else (0, 12))
        # (n, md.xs.length, md.n, d1.xs[0] + d2.xs[0]): the copy's write stays in memory.
        assert returns(harness, app, "tupleDynamicMemory(bool)", c) == ((1, 1, 1, 32) if c else (2, 2, 2, 32))
        assert returns(harness, app, "tupleArrayMemory(bool)", c) == ((1, 3, 1, 4) if c else (2, 2, 1, 4))
    for c1, c2 in product((True, False), repeat=2):
        # (n, s.p.a, s.q.a, mp[1].a)
        nested = (1, 50, 4, 7) if c1 else (2, 1, 50, 7) if c2 else (3, 1, 4, 50)
        assert returns(harness, app, "tupleNested(bool,bool)", c1, c2) == nested
        inner = ((1, 50, 4, 7) if c2 else (1, 1, 50, 7)) if c1 else (2, 1, 4, 50)
        assert returns(harness, app, "tupleInnerTernary(bool,bool)", c1, c2) == inner


@pytest.mark.parametrize("via_ir", [False, True])
@PROMOTION
def test_storage_pointer_modifiers(harness, via_ir, promotion):
    """Storage returns and storage parameters of functions with modifiers name the right slot."""
    app = deploy(harness, VALUES, "StoragePointerModifiers", via_ir, promotion)
    assert returns(harness, app, "modTuple()") == (1, 1, 50)
    assert returns(harness, app, "modNamed()") == (1, 50)
    assert returns(harness, app, "modUnnamed()") == (50, 1)
    assert returns(harness, app, "modParam()") == (5, 5, 1)
    assert returns(harness, app, "modPass()") == (50, 1)
    assert returns(harness, app, "modLibrary()") == (30, 0, 3, 9)
    assert returns(harness, app, "modList()") == (3, 3)
    assert returns(harness, app, "modTwo()") == (1, 50, 60)
    assert returns(harness, app, "modBytes()") == (2, 2)
    # `_; _;`: the body runs twice (s.q.a 4 -> 6) and returns s.q.
    assert returns(harness, app, "modTwice()") == (6, 60, 1)
    for c in (True, False):
        assert returns(harness, app, "modTernaryCall(bool)", c) == ((50, 4) if c else (7, 50))
        assert returns(harness, app, "modTernaryReturn(bool)", c) == ((50, 7) if c else (1, 50))
    # (m.a, m.c, n.a, n.c, mp[1].a): both copies taken before mp[1].c changed.
    assert returns(harness, app, "modToMemory()") == (100, 9, 7, 9, 7)
    assert returns(harness, app, "modStorageArgument()") == (1, 50)
    assert returns(harness, app, "modListTuple()") == (3, 1)
    assert returns(harness, app, "modDyn()") == (2, 4)
    assert returns(harness, app, "modMapping()") == (0, 33)
    assert returns(harness, app, "modMemoryReturn()") == (100, 1, 1)


@pytest.mark.parametrize("via_ir", [False, True])
@PROMOTION
def test_storage_pointer_conversions(harness, via_ir, promotion):
    """Struct constructor arguments, inline array elements, memory components of conditional
    tuples, tuple conditionals returned to memory, and memory modifier parameters copy storage."""
    app = deploy(harness, CONVERSIONS, "StoragePointerConversions", via_ir, promotion)
    # (w.k, w.inner.a, w.inner.c, s.p.a, s.p.c)
    assert returns(harness, app, "constructNamed()") == (1, 100, 3, 1, 33)
    # (w.k, w.inner.b, v.inner.b, s.p.b, v.k): w and v hold separate copies.
    assert returns(harness, app, "constructPositional()") == (2, 99, 2, 2, 3)
    assert returns(harness, app, "constructString()") == (3, 1, 6)
    assert returns(harness, app, "constructDynamic()") == (1, 99, 11, 1, 1)
    # (a2[0].a, a2[0].c, a2[1].a, s.p.a, s.p.c)
    assert returns(harness, app, "inlineArray()") == (100, 3, 4, 1, 33)
    assert returns(harness, app, "inlineArrayCall()") == (1, 4, 6)
    assert returns(harness, app, "inlineArrayBytes()") == (3, 2, 2, 1)
    assert returns(harness, app, "returnTupleFromCall()") == (1, 100, 3, 1)
    # The snapshot modifier's parameter is a copy taken at entry (its require holds after the body
    # wrote storage); the shared guard reads copies too: (r, s.p.a, s.q.c, s.p.b). Twice in a row.
    for _ in range(2):
        assert returns(harness, app, "modifierMemoryArgument()") == (7, 7, 6, 2)
    for c in (True, False):
        assert returns(harness, app, "constructTernary(bool)", c) == ((100, 3, 1, 4) if c else (100, 6, 1, 4))
        # (x, m.a, m.c, s.p.b, s.p.c): the storage branch is a copy, the memory branch the object itself.
        expected = (1, 1, 3, 2, 55) if c else (2, 20, 22, 2, 55)
        assert returns(harness, app, "tupleStorageOrMemory(bool)", c) == expected
        assert returns(harness, app, "tupleAssignStorageOrMemory(bool)", c) == expected
        assert returns(harness, app, "tupleCallOrMemory(bool)", c) == ((1, 1, 3, 2) if c else (2, 20, 22, 2))
        assert returns(harness, app, "tupleStringMemory(bool)", c) == ((3, 1) if c else (1, 2))
        # (n, m.a, m.c, s.p.a, s.q.a)
        assert returns(harness, app, "returnTupleTernary(bool)", c) == (
            (1, 100, 3, 1, 4) if c else (2, 100, 6, 1, 4))


@pytest.mark.parametrize("via_ir", [False, True])
@PROMOTION
@pytest.mark.parametrize("contract", ["StoragePointerHashes", "StoragePointerHashesRawSlots"],
                         ids=["anchor-handles", "slot-handles"])
def test_storage_pointer_hash_arguments(harness, via_ir, promotion, contract):
    """keccak256/sha256/abi.decode of a `bytes storage` local or call result read the bytes, not the
    handle (anchor mode failed to compile; biguint-slot mode hashed and decoded the slot number)."""
    app = deploy(harness, CONVERSIONS, contract, via_ir, promotion)
    assert returns(harness, app, "hashes()") == (1, 1, 1)
    assert returns(harness, app, "decoded()") == (77,)
