"""Regression coverage for the EVM feature policy."""

import pytest
from algosdk.encoding import encode_address

from framework import as_int
from framework.compile import CompileError


def test_configured_evm_environment(harness):
    app = harness.compile_and_deploy(
        "puyasolRegression/contracts/evm_feature_policy.sol",
        contract_name="EvmFeaturePolicyRegression",
        extra_args=[
            "--evm-chain-id", "11155111",
            "--evm-block-gas-limit", "30000000",
            "--evm-coinbase", "0x1111111111111111111111111111111111111111",
        ],
    )

    assert bool(as_int(
        harness.call(app, "configuredEnvironmentMatches()").abi_return
    )) is True


def test_evm_bytecode_introspection_is_a_hard_error(harness):
    # type(C).creationCode/runtimeCode have no AVM meaning; both direct use
    # and the folded consumers (.length, keccak256) must fail the compile.
    with pytest.raises(CompileError, match=r"unsupported EVM feature: type\(C\)\.creationCode"):
        harness.compile_and_deploy(
            "puyasolRegression/contracts/evm_feature_policy_code.sol",
            contract_name="BytecodeObserver",
        )


def test_gas_call_option_warns(harness, tmp_path):
    """`c.f{gas: g}(...)`: the amount is evaluated and ignored (the EVM would stop the call at `g` gas), which the
    compiler reports as a warning without an --allow-divergence token."""
    source = tmp_path / "gas_option.sol"
    source.write_text("""// SPDX-License-Identifier: MIT
pragma solidity ^0.8.20;
contract Callee { uint256 public stored; function set(uint256 v) external returns (uint256) { stored = v; return v; } }
contract Caller {
    uint256 public evaluated;
    function amount() internal returns (uint256) { evaluated += 1; return 100000; }
    function typed(Callee c) external returns (uint256) { return c.set{gas: amount()}(5); }
}
""")
    artifacts = harness.compile(source)
    log = (harness.out_dir / "puya-sol.log").read_text()
    assert "[allowed AVM adaptation: call option gas]" in log
    line = log.split("[allowed AVM adaptation: call option gas]")[1].split("\n")[0]
    assert "fail-closed" not in line and "--allow-divergence call-gas acknowledges it" in line
    callee = harness.deploy(artifacts, "Callee")
    caller = harness.deploy(artifacts, "Caller")
    target = encode_address(callee.app_id.to_bytes(32, "big"))
    assert as_int(harness.call(caller, "typed(address)", target, extra_fee=40_000).abi_return) == 5
    assert as_int(harness.call(caller, "evaluated()").abi_return) == 1
