"""Independent applications may give the same library different memory placements."""
from pathlib import Path

import pytest
from eth_abi import encode

from framework import as_bytes, as_int


@pytest.mark.parametrize("via_ir", [False, True], ids=["legacy", "via-ir"])
def test_memory_program_scope(harness, tmp_path, via_ir):
    compiled = harness.compile(
        "puyasolRegression/contracts/memory_program_scope.sol",
        via_yul_behavior=via_ir)
    plain = harness.deploy(compiled, "PlainMemoryProgram")
    observing = harness.deploy(compiled, "ObservingMemoryProgram")
    typed = harness.deploy(compiled, "TypedMemoryProgram")
    raw = harness.deploy(compiled, "RawMemoryProgram")
    for value in (0, 19, (1 << 256) - 1):
        expected = encode(["uint256[]"], [[value, 17, 29]])
        assert as_bytes(harness.call(plain, "encode(uint256)", value).abi_return) == expected
        result, extent = harness.call(observing, "encode(uint256)", value).abi_return
        assert as_bytes(result) == expected
        assert as_int(extent) == 4128
        assert tuple(map(as_int, harness.call(typed, "values(uint256)", value).abi_return)) == (value, value ^ 0x55)
        assert tuple(map(as_int, harness.call(raw, "values(uint256)", value).abi_return)) == (value, value ^ 0xaa)

    plain_teal = (harness.out_dir / "PlainMemoryProgram.approval.teal").read_text()
    observing_teal = (harness.out_dir / "ObservingMemoryProgram.approval.teal").read_text()
    assert "__puyasol_memory_touch" not in plain_teal
    assert "__puyasol_memory_touch" in observing_teal

    # Adding unrelated programs must not alter this application's bytecode.
    combined = (harness.out_dir / "PlainMemoryProgram.approval.bin").read_bytes()
    source = tmp_path / "memory_program_scope.sol"
    fixture = Path(__file__).parent / "contracts/memory_program_scope.sol"
    source.write_text(fixture.read_text().split("contract ObservingMemoryProgram")[0])
    harness.compile(source, via_yul_behavior=via_ir)
    assert (harness.out_dir / "PlainMemoryProgram.approval.bin").read_bytes() == combined
