"""--revert-strings: solc's option. Expected revert data is solc's (0.8.37, via-IR and legacy; 0.8.34 via-IR also
stripped custom errors given to `require`)."""
import pytest

from framework.compile import CompileError
from framework.revert import Check, ErrorString, Panic, RawRevert

SOURCE = "puyasolRegression/contracts/revert_strings_strip.sol"


def reverts(harness, app, signature, *args, reason):
    result = harness.call(app, signature, *args, expect_revert=reason)
    assert result.reverted
    return result.revert_data


@pytest.mark.parametrize("codegen", ["via-ir", "legacy"])
def test_strip(harness, codegen):
    app = harness.deploy(harness.compile(SOURCE, extra_args=["--revert-strings", "strip", "--codegen", codegen]),
                         "Strip")
    assert reverts(harness, app, "req(bool)", False, reason=RawRevert(b"")) == b""
    assert reverts(harness, app, "rev()", reason=Check('nope')) == b""
    error = reverts(harness, app, "revErr()", reason=Check('E'))
    assert error[4:] == (7).to_bytes(32, "big")
    assert reverts(harness, app, "asrt(bool)", False, reason=Panic(0x01)) == bytes.fromhex("4e487b71") + (1).to_bytes(32, "big")
    assert reverts(harness, app, "reqErr(bool)", False, reason=Check('E')) == error[:4] + (1).to_bytes(32, "big")
    harness.call(app, "req(bool)", True)
    harness.call(app, "reqErr(bool)", True)


def test_default_keeps_strings(harness):
    app = harness.deploy(harness.compile(SOURCE, extra_args=["--revert-strings", "default"]), "Strip")
    data = reverts(harness, app, "req(bool)", False, reason=ErrorString('nope'))
    assert data[:4] == bytes.fromhex("08c379a0") and data[-32:].rstrip(b"\0") == b"nope"


def test_unknown_mode(harness):
    with pytest.raises(CompileError, match="--revert-strings expects default or strip"):
        harness.compile(SOURCE, extra_args=["--revert-strings", "debug"])
