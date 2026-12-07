"""Allocation traces checked against solc 0.8.34, with and without optimization."""
import pytest

from framework import as_int


@pytest.fixture(params=[False, True], ids=["legacy", "via-ir"])
def app(harness, request):
    return harness.compile_and_deploy(
        "puyasolRegression/contracts/memory_allocation_sequences.sol", "MemoryAllocationSequences",
        via_yul_behavior=request.param), request.param


@pytest.mark.parametrize("n", [0, 1, 32, 33, 5000])
def test_allocation_order_and_extent(harness, app, n):
    deployed, via_ir = app
    size = 32 + (n + 31) // 32 * 32
    assert as_int(harness.call(deployed, "unusedNew(uint256)", n).abi_return) == size
    concat_size = 32 + ((n + 33) // 32 * 32 if via_ir else n + 2)
    assert tuple(map(as_int, harness.call(deployed, "concatenate(uint256)", n).abi_return)) == (
        0, size, size + concat_size, n + 2)
    expected = (size + 96, 0, size, size + 160) if via_ir else (0, 64, 64 + size, size + 160)
    assert tuple(map(as_int, harness.call(deployed, "structure(uint256)", n).abi_return)) == expected


def test_literal_and_inline_allocations(harness, app):
    deployed, _ = app
    for method, expected in [("inlineArray", (0, 64, 128, 192)), ("literal", (0, 64)), ("emptyConcat", (0, 32))]:
        assert tuple(map(as_int, harness.call(deployed, method + "()").abi_return)) == expected
