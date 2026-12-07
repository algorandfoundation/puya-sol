"""Tests for the shanghai category."""
import pytest

from framework import as_int
from framework.compile import CompileError


def test_evmone_support(harness):
    # ShortReturn's constructor deploys 4 hand-written EVM bytes through assembly
    # return(0, 4). A constructor cannot choose an AVM application's program, so this is
    # a hard compile error (docs/src/content/docs/evm/, "return/stop during contract creation").
    with pytest.raises(CompileError, match="Yul return/stop during contract creation"):
        harness.compile_and_deploy('shanghai/contracts/evmone_support.sol')

def test_push0(harness):
    app = harness.compile_and_deploy("shanghai/contracts/push0.sol")
    # zero() -> 0
    assert as_int(harness.call(app, "zero()").abi_return) == 0
