"""Assembly that derives two storage slots from scratch memory in one statement list (`mstore` the key,
`keccak256` the scratch words, `sload` / `sstore`): the two slots were taken for one word, so a token transfer
written this way left the sender's balance untouched and gave the receiver the sender's old balance (100 and 100
where solc gives 70 and 80). Expectations measured on solc 0.8.38, both pipelines."""

import pytest

from framework.evm import evm_call
from framework.revert import RawRevert

FIXTURE = "puyasolRegression/contracts/yul_memory_derived_slots.sol"
OTHER = "0x" + "00" * 19 + "a1"
THIRD = "0x" + "00" * 19 + "b2"


@pytest.mark.parametrize("via_ir", [True, False], ids=["via-ir", "legacy"])
def test_two_slots_derived_from_memory(harness, via_ir):
    app = harness.compile_and_deploy(FIXTURE, contract_name="MemoryDerivedSlots", via_yul_behavior=via_ir,
                                     extra_args=["--contract-abi", "evm"])
    evm_call(harness, app, "mintSelf(uint256)", (100,), returns=())
    evm_call(harness, app, "mint(address,uint256)", (OTHER, 50), returns=())
    assert evm_call(harness, app, "transfer(address,uint256)", (OTHER, 30), returns=("bool",)) == (True,)
    assert evm_call(harness, app, "balanceSelf()") == (70,)
    assert evm_call(harness, app, "balanceOf(address)", (OTHER,)) == (80,)
    evm_call(harness, app, "move(address,address,uint256)", (OTHER, THIRD, 20), returns=())
    assert evm_call(harness, app, "balanceOf(address)", (OTHER,)) == (60,)
    assert evm_call(harness, app, "balanceOf(address)", (THIRD,)) == (20,)
    evm_call(harness, app, "transfer(address,uint256)", (OTHER, 71), reverts=RawRevert(b""))
    assert evm_call(harness, app, "balanceSelf()") == (70,)
    assert evm_call(harness, app, "setTwo(address,address,uint256,uint256)", (OTHER, THIRD, 7, 9),
                    returns=("uint256", "uint256")) == (7, 9)
    assert evm_call(harness, app, "balanceOf(address)", (OTHER,)) == (7,)
    assert evm_call(harness, app, "balanceOf(address)", (THIRD,)) == (9,)
