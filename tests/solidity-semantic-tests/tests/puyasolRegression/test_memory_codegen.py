"""Arena optimizations retain allocations, effects, aliases and raw memory semantics."""
import pytest

from framework import as_bytes, as_int
from framework.revert import Check


def test_fresh_values_and_shared_codecs(harness):
    app = harness.compile_and_deploy(
        "puyasolRegression/contracts/memory_codegen_values.sol", "MemoryCodegenValues")
    assert as_int(harness.call(app, "once()").abi_return) == 34
    assert as_int(harness.call(app, "evaluations()").abi_return) == 1
    assert tuple(map(as_int, harness.call(app, "zeros(uint256)", 300).abi_return)) == (7, 0)
    b, s = harness.call(app, "strings(bytes,string)", b"xyz", "uvw").abi_return
    assert as_bytes(b) == b"ayz" and s == "bvw"
    a, c = harness.call(app, "nested(bytes,string)", b"xyz", "uvw").abi_return
    assert as_bytes(a[0]) == b"xyz" and c[0] == "uvw"


def test_readonly_memory_proofs(harness):
    app = harness.compile_and_deploy(
        "puyasolRegression/contracts/memory_codegen_readonly.sol", "MemoryCodegenReadonly")
    assert tuple(map(as_int, harness.call(app, "retained()").abi_return)) == (32, 192, 7)
    assert tuple(map(as_int, harness.call(app, "zeroAndUnaligned()").abi_return)) == (256, 0)
    assert as_int(harness.call(app, "crossPage()").abi_return) == 0x1234 << 240


def test_dirty_and_unaligned_memory(harness):
    app = harness.compile_and_deploy(
        "puyasolRegression/contracts/memory_codegen_dirty.sol", "MemoryCodegenDirty")
    assert as_int(harness.call(app, "dirty()").abi_return) == 0
    assert as_bytes(harness.call(app, "unaligned()").abi_return) == bytes.fromhex("010203")
    assert harness.call(app, "wide()", expect_revert=Check('EVM free-memory pointer exceeds uint64')).reverted
    b, s = harness.call(app, "aliases()").abi_return
    assert as_bytes(b) == bytes.fromhex("016203") and s == "\x01b\x03"


def test_reference_rebinding_dirties_future_allocations(harness):
    app = harness.compile_and_deploy(
        "puyasolRegression/contracts/memory_codegen_rebound.sol", "MemoryCodegenRebound")
    assert as_int(harness.call(app, "rebound()").abi_return) == 0


@pytest.mark.parametrize("via_ir", [False, True], ids=["legacy", "via-ir"])
def test_native_scratch_stores_invalidate_memory_proofs(harness, via_ir):
    app = harness.compile_and_deploy(
        "puyasolRegression/contracts/memory_codegen_native.sol", "MemoryCodegenNative", via_yul_behavior=via_ir)
    assert as_int(harness.call(app, "dirty()").abi_return) == 0
    assert as_bytes(harness.call(app, "unaligned()").abi_return) == bytes.fromhex("010203")
    assert harness.call(app, "wide()", expect_revert=Check('EVM free-memory pointer exceeds uint64')).reverted


def test_native_scratch_reads_retain_memory_objects(harness):
    index = 159
    app = harness.compile_and_deploy(
        "puyasolRegression/contracts/memory_native_observer.sol", "MemoryNativeObserver")
    assert as_bytes(harness.call(app, "observe(uint256)", index).abi_return) == b"\x34"
    assert as_bytes(harness.call(app, "observe(uint256)", index - 1).abi_return) == b"\x12"
