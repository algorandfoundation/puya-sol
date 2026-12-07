"""Mutation through selected references, casts and indirect reference returns."""
import pytest

from framework import as_bytes, as_int


@pytest.fixture
def app(harness, via_ir):
    return harness.compile_and_deploy(
        "puyasolRegression/contracts/memory_reference_paths.sol", "MemoryReferencePaths",
        via_yul_behavior=via_ir)


@pytest.mark.parametrize("pick", [False, True])
def test_casts_through_selected_references(harness, app, pick):
    assert tuple(harness.call(app, "conditionalCast(bool)", pick).abi_return) == (
        ("Qbc", "xyz") if pick else ("abc", "Qyz"))
    assert tuple(harness.call(app, "castConditional(bool)", pick).abi_return) == (
        ("aQc", "xyz") if pick else ("abc", "xQz"))
    text, data = harness.call(app, "nestedCast(bool)", pick).abi_return
    assert text == ("aQc" if pick else "abc")
    assert as_bytes(data) == (b"\x01\x02\x03" if pick else b"\x01Q\x03")


@pytest.mark.parametrize("pick", [False, True])
def test_nested_and_indirect_reference_identity(harness, app, pick):
    assert tuple(map(as_int, harness.call(app, "nestedAlias(bool)", pick).abi_return)) == (
        (7, 0, 7) if pick else (0, 7, 7))
    a, b = map(as_bytes, harness.call(app, "indirect(bool)", pick).abi_return)
    assert (a, b) == ((b"Q\x02\x03", b"\x04\x05\x06") if pick else
                      (b"\x01\x02\x03", b"Q\x05\x06"))
    count, a, b = harness.call(app, "selectedOnce(bool)", pick).abi_return
    assert as_int(count) == 1
    assert (as_bytes(a), as_bytes(b)) == ((b"Q\x02", b"\x03\x04") if pick else
                                        (b"\x01\x02", b"Q\x04"))
