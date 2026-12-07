"""bytes/string reference identity through calls, aliases and casts."""
import pytest

from framework import as_int

SOURCE = "puyasolRegression/contracts/memory_bytes_identity.sol"


@pytest.fixture
def app(harness):
    return harness.compile_and_deploy(SOURCE, "MemoryBytesIdentity")


def test_callee_write_is_visible(harness, app):
    assert as_int(harness.call(app, "throughCall()").abi_return) == 0x11


def test_alias_write_then_rebind(harness, app):
    b1, c0 = harness.call(app, "throughAlias()").abi_return
    assert (as_int(b1), as_int(c0)) == (0x22, 0x33)


def test_string_cast_aliases(harness, app):
    assert as_int(harness.call(app, "stringCast()").abi_return) == 0x7a


def test_pointer_identity_without_mutation(harness):
    artifacts = harness.compile(SOURCE)
    app = harness.deploy(artifacts, "MemoryBytesIdentity")
    assert harness.call(app, "repeatedPointer()").abi_return is True
    assert harness.call(app, "distinctPointers()").abi_return is False
    assert harness.call(app, "aliasedPointer()").abi_return is True
