"""Memory reference identity: solc's pointer semantics, one probe per test.

Memory-to-memory assignment copies the pointer, internal calls share the
object, storage and ABI crossings copy. Ported from the scratch-memory-model
experiment so the unified model can be checked probe by probe.
"""
import pytest

from framework import as_int

SOURCE = "puyasolRegression/contracts/memory_identity.sol"


def _ints(result):
    return tuple(as_int(item) for item in result)


@pytest.fixture
def app(harness):
    return harness.compile_and_deploy(SOURCE, "MemoryIdentity")


def test_alias_then_rebind(harness, app):
    assert _ints(harness.call(app, "aliasThenRebind()").abi_return) == (7, 42, 9)


def test_mutate_through_call(harness, app):
    assert as_int(harness.call(app, "mutateThroughCall()").abi_return) == 5


def test_struct_alias(harness, app):
    x, y, b = harness.call(app, "structAlias()").abi_return
    assert (as_int(x), as_int(y), b) == (2, 4, True)


def test_returned_reference(harness, app):
    assert _ints(harness.call(app, "returnedReference()").abi_return) == (0, 3)


def test_storage_copies(harness, app):
    assert _ints(harness.call(app, "storageCopies()").abi_return) == (1, 2)


def test_nested_shared(harness, app):
    assert _ints(harness.call(app, "nestedShared()").abi_return) == (5, 2)


def test_abi_boundary_copies(harness, app):
    assert list(map(as_int, harness.call(app, "echo(uint256[])", [4, 5]).abi_return)) == [5, 5]


def test_fill(harness, app):
    assert as_int(harness.call(app, "fill(uint256)", 6).abi_return) == 30


def test_fixed_narrow(harness, app):
    assert _ints(harness.call(app, "fixedNarrow()").abi_return) == (201, 201)


def test_named_return(harness, app):
    assert _ints(harness.call(app, "namedReturn()").abi_return) == (10, 3)


def test_nested_assign(harness, app):
    assert _ints(harness.call(app, "nestedAssign()").abi_return) == (1, 6, 0)


def test_string_member(harness, app):
    name, v = harness.call(app, "stringMember()").abi_return
    assert (name, as_int(v)) == ("hello", 5)


def test_unique_beside_shared(harness, app):
    assert _ints(harness.call(app, "uniqueBesideShared()").abi_return) == (2, 7)


def test_fresh_bound(harness, app):
    assert as_int(harness.call(app, "freshBound()").abi_return) == 8


def test_alias_via_return(harness, app):
    assert as_int(harness.call(app, "aliasViaReturn()").abi_return) == 9


def test_repeated_argument(harness):
    app = harness.compile_and_deploy(
        "puyasolRegression/contracts/memory_identity_repeated.sol", "MemoryIdentityRepeated")
    assert as_int(harness.call(app, "repeatedArgument()").abi_return) == 11
