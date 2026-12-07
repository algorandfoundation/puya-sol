"""A program the network refuses for its size compiles with a warning: an application's approval and clear programs
hold 16,384 bytes together (8 pages of 2,048), a LogicSig program 16,000. The limits are those of the pinned Puya
(`algo_constants.MAX_APP_TOTAL_PROGRAM_SIZE`) and of go-algorand's consensus (`MaxAbsoluteLogicSigProgramSize`).

The backend here is a script that writes program files of a chosen size, which puts a program exactly at a limit."""

import stat
import subprocess

import pytest

from framework.paths import COMPILER

APPLICATION = "contract Sized { function one() external pure returns (uint256) { return 1; } }"
LOGIC_SIG = """import {LogicSig} from "libs/AVM.sol";
contract Sized is LogicSig { function approve() public pure logicsig returns (bool) { return true; } }"""
BACKEND = """#!/usr/bin/env python3
import pathlib, sys
out = pathlib.Path(sys.argv[sys.argv.index("--awst") + 1]).parent
for name, size in {files!r}.items():
    (out / name).write_bytes(b"{{}}" if name.endswith(".json") else b"\\x0b" * size)
"""


def compile_with_sizes(tmp_path, source, files):
    """Compile `source` with a backend that writes each of `files` (name: bytes). Returns (exit status, output)."""
    path = tmp_path / "Main.sol"
    path.write_text("// SPDX-License-Identifier: MIT\npragma solidity ^0.8.20;\n" + source)
    backend = tmp_path / "backend.py"
    backend.write_text(BACKEND.format(files=files))
    backend.chmod(backend.stat().st_mode | stat.S_IXUSR)
    result = subprocess.run([str(COMPILER), "--source", str(path), "--import-path", str(tmp_path), "--output-dir",
                             str(tmp_path / "output"), "--puya-path", str(backend)],
                            text=True, capture_output=True, timeout=180)
    return result.returncode, result.stdout + result.stderr


def application(approval, clear):
    return {"Sized.approval.bin": approval, "Sized.clear.bin": clear, "Sized.approval.teal": 8,
            "Sized.clear.teal": 8, "Sized.arc56.json": 2}


@pytest.mark.parametrize("approval,clear", [(16_380, 4), (8_192, 8_192), (1, 16_383)])
def test_an_application_at_the_limit_has_no_warning(tmp_path, approval, clear):
    status, output = compile_with_sizes(tmp_path, APPLICATION, application(approval, clear))
    assert status == 0 and "warning" not in output, output


@pytest.mark.parametrize("approval,clear", [(16_381, 4), (8_193, 8_192), (21_196, 4)])
def test_an_application_over_the_limit_compiles_with_a_warning(tmp_path, approval, clear):
    status, output = compile_with_sizes(tmp_path, APPLICATION, application(approval, clear))
    assert status == 0 and f"built Sized: approval {approval} bytes, clear {clear} bytes" in output, output
    warning = next(line for line in output.splitlines() if "warning: " in line)
    assert "Sized" in warning and f"{approval + clear} bytes" in warning and "16384" in warning, output
    assert "Completed with 1 warning(s)" in output, output


@pytest.mark.parametrize("size,warns", [(16_000, False), (16_001, True)])
def test_a_logic_sig_over_its_limit_compiles_with_a_warning(tmp_path, size, warns):
    status, output = compile_with_sizes(tmp_path, LOGIC_SIG, {"Sized.bin": size, "Sized.teal": 8})
    assert status == 0, output
    warnings = [line for line in output.splitlines() if "warning: " in line]
    assert len(warnings) == warns, output
    assert not warns or ("Sized" in warnings[0] and "16001 bytes" in warnings[0] and "16000" in warnings[0]), output
