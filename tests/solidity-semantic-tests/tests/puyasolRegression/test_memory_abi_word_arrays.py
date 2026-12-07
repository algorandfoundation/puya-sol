"""Word-array copies retain ABI shape, page boundaries, and raw alias semantics."""
import pytest
from eth_abi import encode

from framework import as_bytes, as_int


@pytest.fixture
def app(harness, via_ir):
    return harness.compile_and_deploy(
        "puyasolRegression/contracts/memory_abi_word_arrays.sol", "MemoryAbiWordArrays",
        via_yul_behavior=via_ir)


def test_word_array_pages(harness, app):
    for n in (0, 1, 2, 63, 64, 127, 128, 150, 260):
        for kind, overhead in ((0, 64), (1, 1), (2, 68)):
            result = harness.call(app, "words(uint256,uint256)", n, kind)
            length, first, middle, last, unchanged = result.abi_return
            values = [0] * n
            if n:
                values[0], values[-1] = 0x12, 0x34
            if n > 2:
                values[n // 2] = 0x56
            expected = [values[0], values[n // 2], values[-1]] if n else [0] * 3
            assert as_int(length) == 32 * n + overhead
            assert [as_bytes(v)[0] for v in (first, middle, last)] == expected
            assert as_int(unchanged) == (values[0] if n else 0)


def test_native_word_arrays(harness, app):
    for values in ([], [0], [0, 1, (1 << 256) - 1], list(range(20))):
        for packed in (False, True):
            expected = b"\xab" + b"".join(v.to_bytes(32, "big") for v in values) if packed else encode(["uint256[]"], [values])
            assert as_bytes(harness.call(app, "native(uint256[],bool)", values, packed).abi_return) == expected
    signed = [-(1 << 255), -1, 0, (1 << 255) - 1]
    assert as_bytes(harness.call(app, "signed(int256[])", signed).abi_return) == encode(["int256[]"], [signed])
    fixed = [bytes(range(32)), b"\xff" * 32]
    assert as_bytes(harness.call(app, "fixedBytes(bytes32[])", fixed).abi_return) == encode(["bytes32[]"], [fixed])
    encoded, _ = harness.call(app, "fixedArray(uint256[3])", [1, 2, 3]).abi_return
    assert as_bytes(encoded) == encode(["uint256[3]"], [[1, 2, 3]])


def test_array_raw_memory_fallback(harness, via_ir):
    app = harness.compile_and_deploy(
        "puyasolRegression/contracts/memory_abi_array_overlap.sol", "MemoryAbiArrayOverlap",
        via_yul_behavior=via_ir)
    assert tuple(map(as_int, harness.call(app, "overlap()").abi_return)) == (11,) * 4
    for value in (0, 255, 256, (1 << 256) - 1):
        assert as_bytes(harness.call(app, "dirty(uint256)", value).abi_return) == encode(["uint8[]"], [[value & 255]])


def test_array_copy_memory_extent(harness, via_ir):
    app = harness.compile_and_deploy(
        "puyasolRegression/contracts/memory_abi_array_msize.sol", "MemoryAbiArrayMsize",
        via_yul_behavior=via_ir)
    for n in (0, 1, 127, 150):
        for method, overhead in (("canonical", 64), ("packed", 1), ("selector", 68)):
            result = harness.call(app, method + "(uint256)", n)
            before = 160 + 32 * n
            size = 32 * n + overhead
            free = before + 32 + size
            after = (free + 31) // 32 * 32
            assert tuple(map(as_int, result.abi_return)) == (after, after if via_ir else free)
