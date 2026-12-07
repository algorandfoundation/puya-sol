"""tests/self-calls.txt names the test sources with a contract that calls itself; a compile of one of them passes
--self-calls, and no other compile does."""

import pytest

from framework import compile as compile_module
from framework.compile import CompileError, compile_sol, self_calling_sources, self_calls_from_list

PLAIN = "// SPDX-License-Identifier: MIT\npragma solidity ^0.8.20;\ncontract Plain { function f() external {} }\n"
CALLS_ITSELF = ("// SPDX-License-Identifier: MIT\npragma solidity ^0.8.20;\ncontract CallsItself {\n"
                "    function f() external {}\n    function g() external { this.f(); }\n}\n")


@pytest.fixture
def listed(tmp_path, monkeypatch):
    """A list of its own, beside two sources: `listed(name, ...)` writes the entries and returns the folder."""
    (tmp_path / "Plain.sol").write_text(PLAIN)
    (tmp_path / "CallsItself.sol").write_text(CALLS_ITSELF)
    monkeypatch.setattr(compile_module, "SELF_CALLS_LIST", tmp_path / "self-calls.txt")

    def write(*names):
        (tmp_path / "self-calls.txt").write_text("# a comment\n" + "".join(name + "\n" for name in names))
        monkeypatch.setattr(compile_module, "_self_calling", None)
        return tmp_path
    return write


def test_the_list_is_sorted_and_names_existing_sources():
    lines = [line for line in compile_module.SELF_CALLS_LIST.read_text().splitlines()
             if line and not line.startswith("#")]
    assert lines == sorted(set(lines))
    assert [str(path) for path in self_calling_sources() if not path.is_file()] == []


def test_only_a_listed_source_takes_the_option(listed):
    folder = listed("CallsItself.sol")
    assert self_calls_from_list(folder / "CallsItself.sol", None)
    assert self_calls_from_list(folder / "CallsItself.sol", ["--contract-abi", "evm"])
    assert not self_calls_from_list(folder / "Plain.sol", None)
    # A test that asks for the copies itself, for this contract or for every contract, is left as it is.
    assert not self_calls_from_list(folder / "CallsItself.sol", ["--self-calls"])
    assert not self_calls_from_list(folder / "CallsItself.sol", ["--delegatable", "--delegate-calls"])
    # --delegatable alone makes targets, which make no copies: the list still applies.
    assert self_calls_from_list(folder / "CallsItself.sol", ["--delegatable"])


def test_an_unlisted_source_that_calls_itself_does_not_compile(listed):
    folder = listed()
    with pytest.raises(CompileError) as error:
        compile_sol(folder / "CallsItself.sol", folder / "out")
    assert "With --self-calls" in error.value.stderr


def test_an_entry_that_does_not_call_itself_is_refused(listed):
    folder = listed("Plain.sol")
    with pytest.raises(CompileError, match="lists .*Plain.sol, but no contract of this compile calls itself"):
        compile_sol(folder / "Plain.sol", folder / "out")
