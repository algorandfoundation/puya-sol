"""The semantic suite's `harness` fixture, for the LocalNet tests under tests/solar.

    pytest tests/solar/solc-divergence          # needs a LocalNet or dev node (PUYASOL_ALGOD_PORT/KMD_PORT)
"""
from __future__ import annotations

import shutil
import sys
from pathlib import Path

import pytest

sys.path.insert(0, str(Path(__file__).resolve().parents[1] / "solidity-semantic-tests"))
from framework import Harness  # noqa: E402
from framework.localnet import LocalNet  # noqa: E402
from framework.paths import OUT_DIR  # noqa: E402


@pytest.fixture(scope="session")
def localnet() -> LocalNet:
    return LocalNet()


@pytest.fixture
def harness(localnet: LocalNet, request: pytest.FixtureRequest):
    nodeid = request.node.nodeid.replace("/", "_").replace("::", "_").replace("[", "_").replace("]", "_")
    out = OUT_DIR / "solar" / nodeid
    shutil.rmtree(out, ignore_errors=True)
    h = Harness(localnet, out)
    yield h
    report = getattr(request.node, "rep_call", None)
    if report is not None and report.passed:
        h.cleanup()


@pytest.hookimpl(tryfirst=True, hookwrapper=True)
def pytest_runtest_makereport(item, call):
    outcome = yield
    report = outcome.get_result()
    setattr(item, f"rep_{report.when}", report)
