"""Arena transport and scalar array encoding."""
import pytest

from framework import as_bytes, as_int

SOURCE = "puyasolRegression/contracts/memory_transport.sol"


@pytest.fixture
def app(harness):
    artifacts = harness.compile(SOURCE)
    return harness.deploy(artifacts, "MemoryTransport")


def test_large_read_only_arguments(harness, app):
    for method in ("largeReadOnly(uint256)", "localReadOnly(uint256)"):
        for length in (0, 10, 5000):
            assert as_int(harness.call(app, method, length).abi_return) == length


def test_named_return_keeps_the_argument_alias(harness, app):
    assert as_int(harness.call(app, "namedAlias()").abi_return) == 9


def test_scalar_array_transport(harness, app):
    assert list(harness.call(app, "words(uint256[])", [1, 2**255, 3]).abi_return) == [17, 2**255, 3]
    assert list(harness.call(app, "narrow(uint32[])", [1, 2**32 - 1, 3]).abi_return) == [17, 2**32 - 1, 3]
    assert list(harness.call(app, "signed(int32[])", [1, -2**31, 2**31 - 1]).abi_return) == [-17, -2**31, 2**31 - 1]
    values = [bytes.fromhex("aabbccdd"), bytes.fromhex("01234567")]
    actual = harness.call(app, "fixedBytes(bytes4[])", values).abi_return
    assert [as_bytes(v) for v in actual] == [bytes.fromhex("11223344"), values[1]]
    assert list(harness.call(app, "fixedArray(uint32[5])", [1, 2, 3, 4, 5]).abi_return) == [17, 2, 3, 4, 5]


def test_bit_packed_bool_array_keeps_element_conversion(harness, app):
    values = [True, False, True, True, False, False, True, False, True]
    assert list(harness.call(app, "bools(bool[])", values).abi_return) == [False, *values[1:]]
