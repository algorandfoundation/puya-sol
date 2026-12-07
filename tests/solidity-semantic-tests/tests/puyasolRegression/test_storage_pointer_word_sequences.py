"""`S storage s = m[k]; x = s.b; s.a = 5; s.b = x + 7;`: read a word, write another word of the same hashed page,
write the first word. The write of the first word was placed where the read had found it, although the write in
between had created, grown or shifted the page's box: a new staker's `stake` reverted (`box_put wrong size`), the
write in between was lost, or the value landed in another word. Expectations measured on solc 0.8.38, both
pipelines."""

import pytest

from framework.evm import evm_call

FIXTURE = "puyasolRegression/contracts/storage_pointer_word_sequences.sol"
THREE = ("uint256",) * 3
TWO = ("uint256",) * 2


def deploy(harness, name, via_ir):
    return harness.compile_and_deploy(FIXTURE, contract_name=name, via_yul_behavior=via_ir,
                                      extra_args=["--contract-abi", "evm"])


@pytest.mark.parametrize("via_ir", [True, False], ids=["via-ir", "legacy"])
def test_fields_of_a_mapping_entry(harness, via_ir):
    app = deploy(harness, "FieldSequences", via_ir)
    assert evm_call(harness, app, "f(uint256)", (1,), returns=TWO) == (5, 7)
    assert evm_call(harness, app, "get(uint256)", (1,), returns=THREE) == (5, 7, 0)
    evm_call(harness, app, "setC(uint256,uint256)", (2, 9), returns=())
    assert evm_call(harness, app, "g(uint256)", (2,), returns=THREE) == (5, 0, 10)
    assert evm_call(harness, app, "get(uint256)", (2,), returns=THREE) == (5, 0, 10)
    assert evm_call(harness, app, "f(uint256)", (3,), returns=TWO) == (5, 7)
    assert evm_call(harness, app, "f(uint256)", (3,), returns=TWO) == (5, 14)
    assert evm_call(harness, app, "get(uint256)", (3,), returns=THREE) == (5, 14, 0)
    assert evm_call(harness, app, "grow(uint256)", (4,)) == (1,)
    assert evm_call(harness, app, "get(uint256)", (4,), returns=THREE) == (5, 6, 1)
    assert evm_call(harness, app, "viaYul(uint256)", (5,)) == (1,)
    assert evm_call(harness, app, "get(uint256)", (5,), returns=THREE) == (5, 7, 0)


@pytest.mark.parametrize("via_ir", [True, False], ids=["via-ir", "legacy"])
def test_elements_stake_and_namespaced_root(harness, via_ir):
    app = deploy(harness, "StakeAndNamespace", via_ir)
    evm_call(harness, app, "init()", returns=())
    assert evm_call(harness, app, "elements()", returns=TWO) == (5, 7)
    assert evm_call(harness, app, "arrAt(uint256)", (0,)) == (5,)
    assert evm_call(harness, app, "arrAt(uint256)", (1,)) == (7,)
    assert evm_call(harness, app, "structElement(uint256)", (0,)) == (1,)
    assert evm_call(harness, app, "listAt(uint256)", (0,), returns=THREE) == (5, 7, 0)
    evm_call(harness, app, "stake(uint256,uint256,uint256)", (1, 100, 1_700_000_000), returns=())
    assert evm_call(harness, app, "stakeOf(uint256)", (1,), returns=TWO) == (100, 1_700_000_000)
    evm_call(harness, app, "stake(uint256,uint256,uint256)", (1, 50, 1_700_000_500), returns=())
    assert evm_call(harness, app, "stakeOf(uint256)", (1,), returns=TWO) == (150, 1_700_000_500)
    assert evm_call(harness, app, "nsBump()", returns=TWO) == (5, 7)
    assert evm_call(harness, app, "nsGet()", returns=TWO) == (5, 7)
