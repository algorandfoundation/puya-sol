"""Bounded encodings preserve live operands, identity and observed arena effects."""
import hashlib

import pytest
from Crypto.Hash import keccak
from eth_abi import encode

from framework import as_bytes, as_int
from framework.values import evm_selector as selector


@pytest.fixture
def recovered(harness, via_ir):
    return harness.compile_and_deploy(
        "puyasolRegression/contracts/memory_encoding_recovery.sol", "MemoryEncodingRecovery",
        via_yul_behavior=via_ir, extra_args=["--evm-selectors"])


def test_scalar_and_literal_encodings(harness, recovered):
    args = [2**200 + 7, -2, b"\x12\x34\x56"]
    body = encode(["uint256", "int16", "bytes3"], args)
    prefix = selector("take(uint256,int16,bytes3)")
    for kind in range(5):
        expected = args[0].to_bytes(32, "big") + b"\xff\xfe" + args[2] if kind == 1 else body
        if kind >= 2:
            expected = prefix + body
        assert as_bytes(harness.call(recovered, "scalars(uint256,uint256,int16,bytes3)", kind, *args).abi_return) == expected
    for packed in (False, True):
        expected = b"abc\x12\x34\x00\xff" if packed else encode(["string", "uint16", "bytes"], ["abc", 0x1234, b"\x00\xff"])
        assert as_bytes(harness.call(recovered, "literals(bool)", packed).abi_return) == expected
        assert as_bytes(harness.call(recovered, "fixedArray(bool,uint16)", packed, 7).abi_return) == encode(["uint16[3]"], [[7, 0x1234, 0xffff]])
    assert as_bytes(harness.call(recovered, "concatenate()").abi_return) == b"abcde"


def test_bounded_live_values_and_aliases(harness, recovered):
    assert as_bytes(harness.call(recovered, "staticEffects()").abi_return) == encode(
        ["(uint16,uint16[2],bytes3)", "uint8"], [(9, [2, 10], b"\x12\x34\x56"), 11])
    assert as_bytes(harness.call(recovered, "scalarEffects()").abi_return) == encode(["uint16"] * 3, [1, 2, 3])
    a, b = harness.call(recovered, "aliasResult()").abi_return
    assert as_bytes(a) == as_bytes(b) == encode(["uint256"], [9])
    assert as_bytes(harness.call(recovered, "signature(string,uint256)", "take(uint256)", 17).abi_return) == (
        selector("take(uint256)") + encode(["uint256"], [17]))


def test_value_capacity_and_streaming_fallback(harness, recovered):
    for selected in (False, True):
        result = harness.call(recovered, "boundary(bool)", selected)
        size, first, last = result.abi_return
        assert (as_int(size), as_bytes(first), as_bytes(last)) == (4096 + 4 * selected, b"\x12", b"\x34")
    expected = bytes(32)
    for i in range(5):
        expected = hashlib.sha256(encode(["bytes32", "uint256", "uint16"], [expected, i, 0x1234])).digest()
    assert as_bytes(harness.call(recovered, "hashLoop(uint256)", 5).abi_return) == expected


def test_forwarded_value_keeps_observed_memory_and_allocation(harness, via_ir):
    app = harness.compile_and_deploy(
        "puyasolRegression/contracts/memory_encoding_recovery.sol", "MemoryEncodingForwarding",
        via_yul_behavior=via_ir, extra_args=["--evm-selectors"])
    body = encode(["bytes3", "uint16", "string"], [b"\x12\x34\x56", 0xabcd, "xy"])
    for kind in range(5):
        data = b"\x12\x34\x56\xab\xcdxy" if kind == 1 else body
        if kind >= 2:
            data = selector("take(bytes3,uint16,string)") + body
        result = harness.call(app, "observedHash(uint256)", kind)
        digest, extent, first_word = result.abi_return
        assert as_bytes(digest) == keccak.new(digest_bits=256, data=data).digest()
        expected_extent = ((len(data) + 63) // 32) * 32 if via_ir else len(data) + 32
        assert as_int(extent) == expected_extent
        assert as_bytes(first_word) == data[:32].ljust(32, b"\x00")


def test_forged_free_pointer_reads_final_overlapping_writes(harness, via_ir):
    app = harness.compile_and_deploy(
        "puyasolRegression/contracts/memory_encoding_recovery.sol", "MemoryEncodingForged",
        via_yul_behavior=via_ir)
    for offset in (0, 32, 64, 96, 128, 4063):
        expected = encode(["uint256"], [96 if offset == 32 else 0x12])
        if offset == 32 and not via_ir:
            expected = bytes(14) + expected
        if offset == 64:
            expected += bytes(96)
        assert as_bytes(harness.call(app, "forgedPointer(uint256)", offset).abi_return) == (
            keccak.new(digest_bits=256, data=expected).digest())


@pytest.mark.needs_promotion("a 1 MB object that only promotion keeps out of the 20 KB modelled memory")
def test_observers_follow_call_contexts(harness, via_ir):
    artifacts = harness.compile(
        "puyasolRegression/contracts/memory_observer_contexts.sol", via_yul_behavior=via_ir)
    app = harness.deploy(artifacts, "MemoryObserverContexts")
    assert as_int(harness.call(app, "constructed()").abi_return) == 32752
    assert as_int(harness.call(app, "compact()").abi_return) == 32753
    assert as_int(harness.call(app, "observer()").abi_return) == 128
    length, first, extent = harness.call(app, "observeCallee()").abi_return
    assert (as_int(length), as_bytes(first), as_int(extent)) == (3, b"q", 64)
    for next_byte in (False, True):
        assert as_int(harness.call(app, "observeCaller(bool)", next_byte).abi_return) == 512 + (0x34 if next_byte else 0x12)
    assert as_int(harness.call(app, "modifierAllocation()").abi_return) == 3
    for name, expected in [("MemoryObserverBase", 256), ("MemoryObserverDerived", 342)]:
        other = harness.deploy(artifacts, name)
        assert as_int(harness.call(other, "run()").abi_return) == expected
    creation = harness.deploy(artifacts, "MemoryCreationObserver")
    assert as_int(harness.call(creation, "baseByte()").abi_return) == 0x71
    initialization = harness.deploy(artifacts, "MemoryInitializerObserver")
    for method, expected in [("initializerByte()", 0x72), ("initialized()", 3)]:
        assert as_int(harness.call(initialization, method).abi_return) == expected
