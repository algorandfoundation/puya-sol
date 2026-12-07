"""Two things some of these unit tests need are not in a clone: the EVM environment (.evmvenv) and the cached CCTP
histories. A test that needs one asks for its fixture, and is skipped with how to get it when it is absent."""

import pytest

from chd_common import CASES, EVM_PY


@pytest.fixture(scope="session")
def evm_environment():
    """The EVM side's Python (py-evm, eth-tester, py-solc-x, web3)."""
    if not EVM_PY.exists():
        pytest.skip("needs the EVM environment: python3 -m venv .evmvenv && .evmvenv/bin/pip install -r "
                    "requirements-evm.txt (README.md, 'EVM environment')")
    return EVM_PY


@pytest.fixture(scope="session")
def cctp_history():
    """The cached CCTP histories under cases/cctp_*, which are not tracked."""
    if not (CASES / "cctp_transmitter" / "case.json").exists():
        pytest.skip("needs the cached CCTP histories under cases/cctp_*, which a clone does not have: fetch.py "
                    "downloads them (README.md)")
    return CASES
