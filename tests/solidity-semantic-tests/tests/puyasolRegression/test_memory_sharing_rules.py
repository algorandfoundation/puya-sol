"""Sharing rules: function-pointer dispatch, delete through an alias, clean
copies, struct-constructor aliases. Expected values measured on solc 0.8.26
legacy through the EVM oracle."""
import pytest

from framework import as_int

SOURCE = "puyasolRegression/contracts/memory_sharing_rules.sol"


@pytest.fixture
def app(harness):
    return harness.compile_and_deploy(SOURCE, "MemorySharingRules")


def test_mutation_through_function_pointer(harness, app):
    assert as_int(harness.call(app, "throughPointer()").abi_return) == 2


def test_delete_rebinds_not_clears(harness, app):
    b0, blen, alen = harness.call(app, "deleteThroughAlias()").abi_return
    assert (as_int(b0), as_int(blen), as_int(alen)) == (5, 2, 0)


def test_clean_copy_reads(harness, app):
    b0, a0 = harness.call(app, "cleanCopyReads()").abi_return
    assert (as_int(b0), as_int(a0)) == (3, 0)


def test_struct_constructor_alias(harness, app):
    assert as_int(harness.call(app, "structCtorAlias()").abi_return) == 9


def test_bytes_through_function_pointer(harness, app):
    assert as_int(harness.call(app, "bytesThroughPointer()").abi_return) == 0x11
