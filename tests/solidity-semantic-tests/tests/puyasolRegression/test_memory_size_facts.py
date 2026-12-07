"""Constant allocation bounds and nominal types sharing an encoding."""
import pytest

from framework import as_bytes, as_int
from framework.compile import CompileError


@pytest.mark.needs_promotion("a 1 MB object that only promotion keeps out of the 20 KB modelled memory")
def test_memory_size_facts(harness):
    app = harness.deploy(harness.compile(
        "puyasolRegression/contracts/memory_size_facts.sol"), "MemorySizeFacts")
    assert list(harness.call(app, "constantSmall()").abi_return) == [0, 0, 7]
    assert as_int(harness.call(app, "constantLarge()").abi_return) == 42
    assert as_int(harness.call(app, "literalLarge()").abi_return) == 5000
    assert as_int(harness.call(app, "packedBoolCapacity()").abi_return) == 32752
    a, b = harness.call(app, "nominal((uint32,bytes4),(uint32,bytes4))",
                        [3, bytes.fromhex("11223344")], [8, bytes.fromhex("aabbccdd")]).abi_return
    assert as_int(a[0]) == 4 and as_bytes(a[1]) == bytes.fromhex("11223344")
    assert as_int(b[0]) == 10 and as_bytes(b[1]) == bytes.fromhex("aabbccdd")


def test_observed_word_bool_capacity_requires_arena_storage(harness, tmp_path):
    # A unique, unobserved bool array fits an AVM value. Once assembly
    # observes its address, word geometry requires over 1 MiB.
    source = tmp_path / "ObservedBool.sol"
    source.write_text("pragma solidity ^0.8.0; contract C { function f() external pure returns(uint p) {"
                      "bool[] memory a = new bool[](32752); assembly { p := a } } }")
    with pytest.raises(CompileError, match="memory object of 1048096 bytes exceeds the modeled EVM memory"):
        harness.compile(source)


def test_capacity_error_names_a_setting_only_when_one_holds_the_object(harness, tmp_path):
    # An observed bool array takes a 32-byte word per element: 1001 words fit from 8 slots of 4096 bytes, 32753 words
    # fit in no setting (234 slots at most).
    def compile_observed(length, *extra):
        source = tmp_path / f"Observed{length}.sol"
        source.write_text("pragma solidity ^0.8.0; contract C { function f() external pure returns(uint p) {"
                          f"bool[] memory a = new bool[]({length}); assembly {{ p := a }} }} }}")
        harness.compile(source, extra_args=list(extra))

    with pytest.raises(CompileError, match=r"memory object of 32032 bytes exceeds the modeled EVM memory of 20480 "
                                           r"bytes \(raise --evm-memory-slots to at least 8\)"):
        compile_observed(1000)
    compile_observed(1000, "--evm-memory-slots", "8")
    with pytest.raises(CompileError) as refused:
        compile_observed(32752, "--evm-memory-slots", "234")
    assert ("memory object of 1048096 bytes exceeds the modeled EVM memory of 958464 bytes (no --evm-memory-slots "
            "setting holds it: the largest, 234, models 958464 bytes; each element of a memory array takes 32 bytes)"
            in refused.value.stderr), refused.value.stderr
