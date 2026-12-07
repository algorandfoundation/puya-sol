"""Expectations: solc 0.8.34 on the EVM.

Precompile 3 returns the RIPEMD-160 digest left-padded to 32 bytes (ripemd160("abc") = 8eb208f7…0bfc, "" = 9c1185a5…8d31).
A child-program box key never has a storage-slot key length (32 bytes: it is cut by one, with a warning); delegate
copies warn on `Txn` fields of the inner call; a diagnostic in code shared by two deployable contracts is printed once.
"""
from pathlib import Path

import pytest
from framework.compile import CompileError
from framework import as_bytes
from framework.dual import compile_source

CONTRACTS = "puyasolRegression/contracts/"
ABC = bytes.fromhex("8eb208f7e05d987a9b044a8e98c6b087f15a0bfc")
EMPTY = bytes.fromhex("9c1185a5c5e9fc54612808977ee8f548b2258d31")


def test_staticcall_precompile_3_is_ripemd160(harness):
    app = harness.compile_and_deploy(CONTRACTS + "ripemd160_precompile.sol", "Precompile3")
    for data, digest in ((b"abc", ABC), (b"", EMPTY)):
        ok, word = harness.call(app, "viaStaticcall(bytes)", data).abi_return
        assert ok and as_bytes(word) == bytes(12) + digest
        assert as_bytes(harness.call(app, "viaBuiltin(bytes)", data).abi_return) == digest


def _error(harness, source, extra):
    with pytest.raises(CompileError) as error:
        harness.compile(CONTRACTS + source, extra_args=extra)
    return error.value.stdout + error.value.stderr


def test_child_box_key_avoids_slot_key_lengths(tmp_path):
    source = (Path(__file__).parent / "contracts" / "child_box_key_length.sol").read_text()
    result, roots, _ = compile_source(tmp_path, source, extra=("--child-programs-via-box",))
    assert result.returncode == 0 and roots, result.stderr[-400:]
    message = result.stdout + result.stderr
    assert 'goes in the box "__cp_TwentySevenCharacterChildX"' in message
    assert '"__cp_TwentySevenCharacterChildXy" has a storage-slot key length' in message


def test_delegate_copy_warns_on_inner_call_txn_fields(tmp_path):
    source = (Path(__file__).parent / "contracts" / "delegate_copy_txn_fields.sol").read_text()
    result, roots, _ = compile_source(tmp_path, source, extra=("--delegatable", "--delegate-calls",))
    message = result.stdout + result.stderr
    assert result.returncode == 0 and roots, message
    assert "Txn.note() in a program that runs as a delegate copy" in message
    for field in ("applicationId", "firstValid", "lastValid"):
        assert f"Txn.{field}()" not in message


def test_shared_code_diagnostic_printed_once(harness):
    message = _error(harness, "shared_code_diagnostic.sol", [])
    lines = [line for line in message.splitlines() if "shared_code_diagnostic.sol:6" in line and "error" in line]
    assert len(lines) == 1, message
