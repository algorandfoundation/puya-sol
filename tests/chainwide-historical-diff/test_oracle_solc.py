"""The EVM side's default compiler is the solc puya-sol is built on (the `solidity` submodule)."""
import re

from chd_common import ORACLE_SOLC, REPO


def pinned_solc() -> str:
    return re.search(r'set\(PROJECT_VERSION "([0-9.]+)"\)', (REPO / "solidity" / "CMakeLists.txt").read_text())[1]


def test_the_oracle_solc_is_the_pinned_solidity_version():
    assert ORACLE_SOLC == pinned_solc()


def test_the_probe_oracle_uses_the_pinned_version_too():
    source = (REPO / "tests" / "solar" / "solc-divergence" / "evm_oracle.py").read_text()
    assert re.search(r'^SOLC_VERSION = "([0-9.]+)"', source, re.M)[1] == pinned_solc()
