"""A copy between two places in storage of which one lies inside the other, as solc 0.8.39 makes it.

Only a recursive struct type allows such a copy (`struct S { uint16 v; S[] x; }`: `s.x = s.x[1].x`, `s = s.x[1]`,
`s.x.push(s)`). solc stores an assigned value of such a type through a check at run time: a destination that holds
its source (`s = s.x[1]`, a tree replaced by one of its own nodes) takes the source as it was before the copy,
through a copy in memory. A tuple assignment stores each component that way, from its last to its first. Before
0.8.39 these copies ran in place: the destination array's new length was stored and the elements past it cleared
before any element was copied, so a source inside a cleared element was copied as zeros.

The copies the check finds nothing for still run in place, in that order: a copy between two places of which neither
holds the other, a pushed value (`push(x)` stores the new length before it copies x), and a source that holds its
destination (`s.x[1] = s`, `s.x.push(s)`), which is copied without end, until the call runs out of gas.

A node is written `value[children]`. Every contract loads a tree, makes one copy and answers the tree it leaves,
as a list: depth first, a node's value, the number of its children, each child (the contracts with two arrays or
an array of arrays say how they list theirs), two bytes per number so that a tree fits a call's 1 KiB of logs.
Expected trees are solc 0.8.39's on py-evm, the same with both code generators (recursive_struct_alias_copy_solc.py
--check measures them); None is a call that used all its gas there, which must fail here too: on the AVM the copy
stops at a limit of the platform (the opcode budget, references, the stack).
"""
import pytest

from framework.dual import compile_app, dual_call

T = "1[10[100[1000] 101 102[1020 1021]] 11[110[1100 1101]] 12[120 121[1210] 122 123]]"
DEEP = "1[2[3[4[5] 6]] 7[8[9[10 11] 12[13 14]] 15[16[17 18]]]]"
PUSHED = "1[10[100[1000] 101 102[1020 1021]] 11[110[1100 1101]] 12[120 121[1210] 122 123] 12[120 121[1210] 122 123]]"

ROWS = (  # contract, tree, call, arguments, the tree after (None: the call runs out of gas)
    # s.x = s.x[i].x: the source in an element past the new length, in a kept one (as long as the destination,
    # longer), and in a kept one that holds more of the tree.
    ("Tree", "0[0 0[7]]", "arrayFromChild(uint256)", (1,), "0[7]"),
    ("Tree", T, "arrayFromChild(uint256)", (0,), "1[100[1000] 101 102[1020 1021]]"),
    ("Tree", T, "arrayFromChild(uint256)", (1,), "1[110[1100 1101]]"),
    ("Tree", T, "arrayFromChild(uint256)", (2,), "1[120 121[1210] 122 123]"),
    ("Tree", DEEP, "arrayFromChild(uint256)", (1,), "1[8[9[10 11] 12[13 14]] 15[16[17 18]]]"),
    # s.x = s.x[i].x[j].x; s = s.x[i]; s.x[i] = s.x[i].x[j]; s.x[i].x = s.x[i].x[j].x
    ("Tree", T, "arrayFromGrandchild(uint256,uint256)", (2, 1), "1[1210]"),
    ("Tree", T, "rootFromChild(uint256)", (1,), "11[110[1100 1101]]"),
    ("Tree", T, "childFromGrandchild(uint256,uint256)", (0, 2),
     "1[102[1020 1021] 11[110[1100 1101]] 12[120 121[1210] 122 123]]"),
    ("Tree", T, "childArrayFromGrandchild(uint256,uint256)", (2, 1),
     "1[10[100[1000] 101 102[1020 1021]] 11[110[1100 1101]] 12[1210]]"),
    # The same copy through storage pointers, and with the source chosen when the call runs.
    ("Tree", T, "throughPointers(uint256)", (1,), "1[110[1100 1101]]"),
    ("Tree", T, "chosen(uint256,bool)", (1, True), "1[110[1100 1101]]"),
    # s.x[i] = s.x[j].x[k]: neither place inside the other.
    ("Tree", T, "childFromNephew(uint256,uint256,uint256)", (0, 1, 0),
     "1[110[1100 1101] 11[110[1100 1101]] 12[120 121[1210] 122 123]]"),
    # s.x[i].x = s.x; s.x[i] = s: the destination inside the source.
    ("Tree", T, "childArrayFromRoot(uint256)", (1,), None),
    ("Tree", T, "childFromRoot(uint256)", (1,), None),
    # s.x.push(s); s.x[i].x.push(s); s.x[i].x.push(s.x[i]); s.x.push() = s: the value contains the array.
    ("TreePush", "1[2]", "pushRoot()", (), None),
    ("TreePush", "1[2]", "pushRootIntoChild(uint256)", (0,), None),
    ("TreePush", "1[2[3]]", "pushChildIntoItself(uint256)", (0,), None),
    ("TreePush", "1[2]", "pushedRoot()", (), None),
    # s.x.push(s.x[s.x.length - 1]): the source is found before the length grows.
    ("TreePush", T, "pushLast()", (), PUSHED),
    # (s.x, marker) = (s.x[i].x, 7); (marker, s) = (7, s.x[i]); (s.x[j].x, s.x) = (s.x[i].x, s.x[i].x): the second
    # copy of the last one reads the child array the first has stored.
    ("TreeTuple", T, "arrayFromChild(uint256)", (0,), "1[100[1000] 101 102[1020 1021]]"),
    ("TreeTuple", T, "rootFromChild(uint256)", (1,), "11[110[1100 1101]]"),
    ("TreeTuple", T, "twoFromChild(uint256,uint256)", (0, 2), "1[100[1000] 101 102[1000]]"),
    # struct R { R[] x; uint16 v; }: r = r.x[i]; r.x[i] = r.x[i].x[j].
    ("ArrayFirst", T, "rootFromChild(uint256)", (1,), "11[110[1100 1101]]"),
    ("ArrayFirst", T, "childFromGrandchild(uint256,uint256)", (0, 2),
     "1[102[1020 1021] 11[110[1100 1101]] 12[120 121[1210] 122 123]]"),
    # struct Q { uint16 v; Q[][2] y; }: q.y = q.y[k][i].y; q.y[to] = q.y[k][i].y[from]; q = q.y[k][i]
    ("FixedPair", (1, 2, 2, 0, 0, 3, 1, 4, 0, 0, 0, 0), "pairFromChild(uint256,uint256)", (0, 1), (1, 1, 4, 0, 0, 0)),
    ("FixedPair", (1, 2, 2, 1, 3, 0, 0, 0, 4, 1, 5, 0, 0, 0, 0), "arrayFromChild(uint256,uint256,uint256,uint256)",
     (0, 0, 1, 0), (1, 1, 5, 0, 0, 0)),
    ("FixedPair", (1, 0, 2, 2, 0, 0, 3, 0, 1, 4, 0, 0), "rootFromChild(uint256,uint256)", (1, 1), (3, 0, 1, 4, 0, 0)),
    # struct N { uint16 v; N[][] z; }: n.z = n.z[k][i].z; n.z[to] = n.z[k][i].z[from]; n.z.push(n.z[k]);
    # n.z[k].push(n)
    ("Rows", (1, 2, 0, 1, 2, 1, 1, 3, 0), "rowsFromChild(uint256,uint256)", (1, 0), (1, 1, 1, 3, 0)),
    ("Rows", (1, 1, 2, 2, 0, 3, 1, 1, 4, 0), "rowFromChild(uint256,uint256,uint256,uint256)", (0, 0, 1, 0),
     (1, 1, 1, 4, 0)),
    ("Rows", (1, 2, 0, 1, 2, 1, 1, 3, 0), "pushRow(uint256)", (1,), (1, 3, 0, 1, 2, 1, 1, 3, 0, 1, 2, 1, 1, 3, 0)),
    ("Rows", (1, 1, 0), "pushRoot(uint256)", (0,), None),
    # struct D { D[] a; uint16 v; D[] b; }: d = d.b[i]; d.a = d.a[i].b
    ("TwoArrays", (1, 0, 2, 2, 0, 0, 3, 1, 4, 0, 0, 1, 5, 0, 0), "rootFromB(uint256)", (1,),
     (3, 1, 4, 0, 0, 1, 5, 0, 0)),
    ("TwoArrays", (1, 2, 2, 1, 3, 0, 0, 0, 4, 0, 1, 5, 0, 0, 0), "aFromOwnB(uint256)", (1,), (1, 1, 5, 0, 0, 0)),
)


def flat(tree):
    """`1[10 11[110]]` as the contracts list a tree: a node's value, the number of its children, then each child.
    A tree given as that list stands as it is."""
    if not isinstance(tree, str):
        return tuple(tree)
    out, parents = [], []
    for token in tree.replace("[", " [ ").replace("]", " ] ").split():
        if token == "[":
            parents.append(len(out) - 1)
        elif token == "]":
            parents.pop()
        else:
            if parents:
                out[parents[-1]] += 1
            out += [int(token), 0]
    return tuple(out)


def packed(values):
    """The list as the contracts take and answer it: two bytes per number, the high byte first."""
    return b"".join(value.to_bytes(2, "big") for value in values)


def numbers(data):
    """The inverse of packed()."""
    return tuple(int.from_bytes(data[at:at + 2], "big") for at in range(0, len(data), 2))


@pytest.mark.parametrize("contract", list(dict.fromkeys(row[0] for row in ROWS)))
def test_tree_after_a_copy_between_overlapping_places(harness, via_ir, profile, contract):
    app = harness.deploy(compile_app(harness, "recursive_struct_alias_copy", via_ir, profile), contract,
                         fund_wei=40_000_000)

    def call(signature, arguments, **options):
        return dual_call(harness, app, profile, signature, arguments, ("bytes",), extra_fee=300_000, budget_pool=16,
                         **options)

    differences = []
    for _, tree, signature, arguments, after in (row for row in ROWS if row[0] == contract):
        stored = packed(flat(tree))
        assert call("load(bytes)", (stored,)) == (stored,), (tree, "is not what load stored")
        if after is None:
            # Simulated: the copy must stop at a limit of the platform, whichever it reaches first.
            result = call(signature, arguments, raw=True, simulate=True)
            if not result.reverted:
                differences.append(f"{signature} {arguments} on {tree} returns; solc runs out of gas")
            continue
        got = numbers(call(signature, arguments)[0])
        if got != flat(after):
            differences.append(f"{signature} {arguments} on {tree} leaves {got}; solc leaves {flat(after)}")
    assert not differences, f"{len(differences)} copies differ from solc:\n" + "\n".join(differences)


def test_a_pushed_value_the_new_element_holds(harness, via_ir, profile):
    """solc 0.8.39's legacy pipeline stores a pushed value of a recursive struct type through its overlap check;
    its via-IR pipeline does not. The two differ where the element the push appends already holds the pushed
    value, which only assembly can arrange. Expected values: solc 0.8.39 on py-evm, each pipeline with the
    optimizer on and off; solc 0.8.38 gives the via-IR values under both pipelines."""
    def fresh():
        return harness.deploy(compile_app(harness, "recursive_struct_push_guard", via_ir, profile), "PushGuard",
                              fund_wei=40_000_000)

    def call(signature, count):
        return dual_call(harness, fresh(), profile, signature, (), ("uint256",) * count, extra_fee=300_000,
                         budget_pool=16)

    assert call("pushChildOfNewElement()", 4) == ((1, 0, 1, 0) if via_ir else (1, 7, 1, 9))
    assert call("pushInsideNewElement()", 3) == (1, 5, 0)


def test_memory_allocated_after_a_copy_through_memory_is_zero(harness, via_ir, profile):
    """The copy of the source that solc 0.8.39 makes in memory stays above the free memory pointer, which is put
    back: an array allocated next takes the same bytes and reads as zeros. The copies: an assigned struct and an
    assigned array, a component of a tuple assignment, a pushed value (through memory under the legacy pipeline
    only, so the pushed node's value differs) and a state variable's initializer followed by the constructor.
    Expected values: solc 0.8.39 on py-evm, each pipeline with the optimizer on and off."""
    compiled = compile_app(harness, "recursive_struct_copy_fresh_memory", via_ir, profile)

    def call(contract, signature, count=2):
        app = harness.deploy(compiled, contract, fund_wei=40_000_000)
        return dual_call(harness, app, profile, signature, (), ("uint256",) * count, extra_fee=300_000,
                         budget_pool=16)

    assert call("FreshMemory", "afterAssignment()") == (2, 0)
    assert call("FreshMemory", "afterArrayAssignment()") == (1, 0)
    assert call("FreshMemory", "afterTupleAssignment()") == (2, 0)
    assert call("FreshMemory", "afterPush()") == ((0, 0) if via_ir else (7, 0))
    assert call("FreshMemoryAtCreation", "total()", 1) == (100,)
    assert call("FreshMemoryAtCreation", "v()", 1) == (5,)


def test_a_storage_pointer_of_a_recursive_type_is_set(harness, via_ir, profile):
    """An assignment to a storage pointer copies nothing, so it is no copy that solc's overlap check is for: a
    pointer of a recursive struct type that holds a mapping, which no stored value's type may hold, is set alone
    and as a component of a tuple, and two pointers swap in a tuple. Expected values: solc 0.8.39 on py-evm, each
    pipeline with the optimizer on and off."""
    compiled = compile_app(harness, "recursive_struct_pointer_rebind", via_ir, profile)

    def call(signature):
        app = harness.deploy(compiled, "PointerRebind", fund_wei=40_000_000)
        return dual_call(harness, app, profile, signature, (), ("uint256",) * 3, extra_fee=300_000, budget_pool=16)

    assert call("rebindKeyed()") == (1, 3, 9)
    assert call("rebindKeyedInTuple()") == (0, 5, 1)
    assert call("rebindInTuple()") == (4, 3, 1)
