"""Large internal results stay in the arena until a bounded value is required."""
import pytest

from framework import as_bytes, as_int


@pytest.fixture
def app(harness, via_ir):
    return harness.compile_and_deploy(
        "puyasolRegression/contracts/memory_large_consumers.sol", "MemoryLargeConsumers",
        via_yul_behavior=via_ir)


@pytest.mark.parametrize("n,m", [(2, 3), (2500, 2500), (5000, 2)])
def test_large_concatenation(harness, app, n, m):
    size, *items = harness.call(app, "concatenate(uint256,uint256)", n, m).abi_return
    assert as_int(size) == n + m
    assert list(map(as_bytes, items)) == [b"\x11", b"\x22", b"\x33", b"\x44"]


def test_large_string_and_fixed_byte_concatenation(harness, app):
    size, a, b = harness.call(app, "strings(uint256)", 5000).abi_return
    assert (as_int(size), as_bytes(a), as_bytes(b)) == (5002, b"a", b"c")
    size, *items = harness.call(app, "fixedParts(uint256)", 5000).abi_return
    assert as_int(size) == 5004
    assert list(map(as_bytes, items)) == [b"\x12", b"a", b"\xef"]


def test_large_reference_queries_and_concat_evaluation(harness, app):
    for pick in (False, True):
        actual = harness.call(app, "selectedLength(uint256,bool)", 5000, pick).abi_return
        assert tuple(map(as_int, actual)) == (5000 if pick else 2, 5000)
    assert as_bytes(harness.call(app, "evaluation()").abi_return) == b"qbr"


def test_large_temporary_and_returned_concatenation(harness, app):
    assert as_int(harness.call(app, "discarded(uint256)", 5000).abi_return) == 42
    size, last = harness.call(app, "returnedLength(uint256)", 5000).abi_return
    assert (as_int(size), as_bytes(last)) == (5001, b"q")
