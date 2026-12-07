"""`block.coinbase` and the assembly builtin `coinbase()` are one value.

The AVM exposes no proposer for the current block, so the value is an accepted difference from the EVM, not solc's:
the zero address under `--allow-divergence block-coinbase`, or the address given with `--evm-coinbase`, which needs
no acknowledgement. The Solidity member and the assembly builtin used to be built apart (the builtin took the 20
bytes as a number and did not warn of a keyless account); both now read the one value.
"""
import pytest

from framework.dual import dual_call

SOURCE = "puyasolRegression/contracts/coinbase_member_and_builtin.sol"
CONFIGURED = 0x1111111111111111111111111111111111111111
CASES = (  # the flags, the value both read
    (("--allow-divergence", "block-coinbase"), 0),
    (("--evm-coinbase", f"0x{CONFIGURED:040x}"), CONFIGURED),
)


@pytest.mark.parametrize("flags, value", CASES, ids=["accepted", "configured"])
def test_member_and_builtin_read_one_value(harness, via_ir, profile, flags, value):
    artifacts = harness.compile(SOURCE, via_yul_behavior=via_ir, extra_args=["--contract-abi", profile, *flags])
    app = harness.deploy(artifacts, "CoinbaseBoth")
    assert dual_call(harness, app, profile, "member()") == (value,)
    assert dual_call(harness, app, profile, "builtin()") == (value,)
