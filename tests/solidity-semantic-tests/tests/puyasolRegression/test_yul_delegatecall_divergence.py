"""Yul delegatecall under --allow-divergence delegatecall."""
from pathlib import Path

from framework.dual import compile_source
from framework.values import as_int
from framework.revert import Check

CONTRACTS = "puyasolRegression/contracts/yul_delegatecall_divergence.sol"


def test_yul_delegatecall_follows_the_divergence_policy(harness, tmp_path):
    source = (Path(__file__).parent / "contracts" / "yul_delegatecall_divergence.sol").read_text().split("\n", 2)[2]
    denied, _, _ = compile_source(tmp_path, source)
    assert denied.returncode != 0
    assert "--allow-divergence delegatecall" in denied.stdout + denied.stderr
    app = harness.deploy(harness.compile(CONTRACTS, extra_args=["--allow-divergence", "delegatecall"]), "YulDelegate")
    assert as_int(app.call("plain()").abi_return) == 7
    app.call("viaYul(address)", bytes(32), expect_revert=Check('delegatecall is not supported on AVM'))
