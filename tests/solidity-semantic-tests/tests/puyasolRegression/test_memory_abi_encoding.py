"""Internal ABI output spans pages without materializing entire memory operands."""
import pytest
from eth_abi import encode

from framework import as_bytes, as_int
from framework.values import evm_selector as selector
from framework.revert import Trap


@pytest.fixture
def large(harness, via_ir):
    return harness.compile_and_deploy(
        "puyasolRegression/contracts/memory_abi_large.sol", "MemoryAbiLarge",
        via_yul_behavior=via_ir, extra_args=["--evm-selectors"])


@pytest.mark.parametrize("kind", range(5))
def test_large_byte_encodings(harness, large, kind):
    for n in (3, 4095, 4096, 4097, 5000):
        result = harness.call(large, "inspect(uint256,uint256)", n, kind)
        size, *items = result.abi_return
        expected = n + 4 if kind == 1 else 96 + ((n + 31) // 32) * 32 + (4 if kind > 1 else 0)
        assert as_int(size) == expected
        assert list(map(as_bytes, items)) == [b"\x12", b"\x34", b"\x56", b"\x78"]
    actual = as_bytes(harness.call(large, "small(uint256)", kind).abi_return)
    body = encode(["bytes", "uint256"], [b"\x12\x00\x34", 0x5678])
    expected = b"\xab\xcd\x12\x00\x34\x56\x78" if kind == 1 else body
    if kind > 1:
        expected = selector("take(bytes,uint256)") + body
    assert actual == expected


def test_large_encoding_discarded_and_nested(harness, large):
    assert as_int(harness.call(large, "discarded(uint256)", 5000).abi_return) == 42
    result = harness.call(large, "nested(uint256)", 5000)
    size, *items = result.abi_return
    assert as_int(size) == 416 + 5024
    assert list(map(as_bytes, items)) == [b"\xfe", b"\x34", b"\x34", b"\xab"]


def test_array_encoding_expands_past_one_avm_value(harness, large):
    for packed in (False, True):
        result = harness.call(large, "arrays(uint256,bool)", 150, packed)
        size, *items = result.abi_return
        assert as_int(size) == 4800 + (0 if packed else 64)
        assert list(map(as_bytes, items)) == [b"\x12", b"\x34", b"\x00", b"\x00"]
    result = harness.call(large, "nativeArray(uint8[])", [0x12] + [0] * 148 + [0x34])
    size, first, last = result.abi_return
    assert (as_int(size), as_bytes(first), as_bytes(last)) == (4864, b"\x12", b"\x34")


@pytest.fixture
def observation(harness, via_ir):
    return harness.compile_and_deploy(
        "puyasolRegression/contracts/memory_abi_observation.sol", "MemoryAbiObservation",
        via_yul_behavior=via_ir)


def test_encoding_reads_live_arguments(harness, observation):
    first, second = harness.call(observation, "effects()").abi_return
    assert as_bytes(first) == encode(["bytes", "bytes1"], [b"qb", b"q"])
    assert as_bytes(second) == b"qrr"
    assert as_bytes(harness.call(observation, "callEffects()").abi_return) == (
        selector("take(bytes,bytes1)") + encode(["bytes", "bytes1"], [b"qb", b"q"]))
    assert as_bytes(harness.call(observation, "rebind()").abi_return) == b"abcdcd"
    assert as_bytes(harness.call(observation, "signatureEffects()").abi_return) == (
        selector("b()") + encode(["bytes1"], [b"b"]))
    assert as_bytes(harness.call(observation, "signatureThenAllocate(string)", "a" * 80).abi_return) == b"\x00"


@pytest.mark.parametrize("kind", range(5))
def test_encoding_padding_and_fmp(harness, observation, via_ir, kind):
    for n in (0, 1, 31, 32, 33):
        result = harness.call(observation, "padding(uint256,uint256)", kind, n)
        size, allocation, tail, next_word = result.abi_return
        size = as_int(size)
        expected_size = n if kind == 1 else 2 if kind >= 3 else 64 + ((n + 31) // 32) * 32 + (4 if kind == 2 else 0)
        assert size == expected_size
        expected_allocation = ((size + 63) // 32) * 32 if via_ir else size + 32
        assert as_int(allocation) == expected_allocation
        zeros = 30 if kind >= 3 else 32 if kind == 1 else n % 32 or 32
        assert as_bytes(tail) == bytes(zeros) + b"\xff" * (32 - zeros)
        assert as_bytes(next_word) == b"\xff" * 32


def test_encoding_crosses_pages_at_unaligned_offsets(harness, observation, via_ir):
    for offset, n in ((4063, 29), (4064, 31), (4095, 33), (8190, 3000)):
        for selector_enabled in (False, True):
            result = harness.call(observation, "boundary(uint256,uint256,bool)", offset, n, selector_enabled)
            size, last, after = result.abi_return
            size = as_int(size)
            assert size == (68 + ((n + 31) // 32) * 32 if selector_enabled else n)
            assert as_bytes(last) == b"q"
            extent = ((size + 63) // 32) * 32 if via_ir else size + 32
            assert as_int(after) == offset + extent


@pytest.mark.parametrize("pages", [89, 100, 234])
def test_extended_arena_reservations_and_bounds(harness, pages):
    app = harness.compile_and_deploy(
        "puyasolRegression/contracts/memory_scratch_capacity.sol", "MemoryScratchCapacity",
        extra_args=["--evm-memory-slots", str(pages)])
    # The old shadow page (99) becomes ordinary memory at 100 pages.
    offsets = {4096 * (pages - 1), 4096 * pages - 32}
    if pages >= 100:
        offsets.add(4096 * 99)
    for offset in offsets:
        result = harness.call(app, "check(uint256)", offset)
        assert tuple(map(as_int, result.abi_return)) == (1, 0x1234, 0x5678)
    for offset in (4096 * pages - 31, 4096 * pages):
        assert harness.call(app, "overrun(uint256)", offset, expect_revert=Trap('invalid scratch index 256')).reverted


def test_group_scratch_and_the_maximum_memory(harness):
    """Memory takes the top slots and group scratch the fixed 11..20: AVM.sol Scratch compiles at the
    maximum of 234 memory slots, and one more is rejected."""
    from framework.compile import CompileError
    source = "puyasolRegression/contracts/memory_native_observer.sol"
    harness.compile(source, extra_args=["--evm-memory-slots", "234"])
    with pytest.raises(CompileError, match="evm-memory-slots"):
        harness.compile(source, extra_args=["--evm-memory-slots", "235"])
