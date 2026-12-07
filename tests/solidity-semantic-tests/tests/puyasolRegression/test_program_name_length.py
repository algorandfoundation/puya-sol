"""A program whose name is too long for its output files is a compile error that states the limit.

The backend writes `<name>.approval.teal`, `.clear.teal`, `.approval.bin`, `.clear.bin` and `.arc56.json` for each
program, and a file name holds at most 255 bytes: a contract name of 241 characters compiles, one of 242 used to stop
the backend with an unhandled `OSError: [Errno 36] File name too long`. Each program is checked under its own name,
so the `<C>__runtime` program of --creation-runtime-separation, 9 characters longer, has the lower limit.
"""
import pytest

from framework.compile import CompileError, compile_sol

MESSAGE = "is too long for its output files"


def source(tmp_path, length, constructor=""):
    name = "C" + "a" * (length - 1)
    path = tmp_path / "long_name.sol"
    path.write_text("// SPDX-License-Identifier: MIT\npragma solidity ^0.8.20;\n"
                    f"contract {name} {{ {constructor}"
                    "function f() external pure returns (uint256) { return 1; } }\n")
    return path


# A constructor with an argument is deferred, which is what the option builds a runtime program for.
DEFERRED = "uint256 public v; constructor(uint256 a) { v = a; } "


def test_the_longest_name_that_fits_compiles(tmp_path):
    compile_sol(source(tmp_path, 241), tmp_path / "out")


@pytest.mark.parametrize(("length", "extra_args"), [
    pytest.param(242, [], id="contract"),
    pytest.param(233, ["--creation-runtime-separation"], id="runtime-program"),
    pytest.param(5_000, [], id="very-long"),
])
def test_a_name_too_long_for_its_files_is_refused(tmp_path, length, extra_args):
    with pytest.raises(CompileError) as excinfo:
        compile_sol(source(tmp_path, length, DEFERRED if extra_args else ""), tmp_path / "out",
                    extra_args=extra_args)
    output = excinfo.value.stdout + excinfo.value.stderr
    assert "File name too long" not in output
    error = next(line for line in output.splitlines() if MESSAGE in line)
    assert f"({length if not extra_args else length + len('__runtime')} characters)" in error
    assert "a" * 100 not in error  # the message does not repeat the name in full
