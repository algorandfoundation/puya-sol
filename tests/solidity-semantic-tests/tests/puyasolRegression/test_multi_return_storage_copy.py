"""`return (st, pushIt())` with `st` a storage aggregate returned to memory: solc converts the storage component at
the return, after every component ran, so the copy holds what the later components wrote. The copy was made when
the component was reached wherever the position is a memory reference (a result bound by an internal caller, a
function that observes memory, `--no-memory-promotion`). Expectations measured on solc 0.8.38, both pipelines."""

import pytest

from framework.evm import evm_call

FIXTURE = "puyasolRegression/contracts/multi_return_storage_copy.sol"

MODES = {
    "via-ir": (True, []),
    "legacy": (False, []),
    "no-promotion": (True, ["--no-memory-promotion"]),
}


@pytest.mark.parametrize("mode", MODES)
def test_storage_component_is_copied_after_later_components(harness, mode):
    via_ir, extra = MODES[mode]
    app = harness.compile_and_deploy(FIXTURE, contract_name="MultiReturnStorageCopy", via_yul_behavior=via_ir,
                                     extra_args=["--contract-abi", "evm", *extra])
    three = ("uint256",) * 3
    assert evm_call(harness, app, "bound()", returns=three) == (2, 2, 99)
    assert evm_call(harness, app, "boundTwo()", returns=("uint256",) * 4) == (2, 2, 4, 708)
    assert evm_call(harness, app, "boundBytes()", returns=("uint256", "uint256", "bytes1")) == (2, 2, b"\x42")
    assert evm_call(harness, app, "boundStruct()", returns=three) == (1, 1, 1)
    assert evm_call(harness, app, "boundMapped(uint256)", (4,), returns=("uint256", "uint256")) == (1, 1)
    assert evm_call(harness, app, "boundQuiet()", returns=("uint256", "uint256")) == (1, 1)
    assert evm_call(harness, app, "plain()", returns=("uint256[]", "uint256")) == ((1, 99), 2)


def test_memory_observing_function(harness):
    app = harness.compile_and_deploy(FIXTURE, contract_name="MultiReturnStorageCopyObserved",
                                     extra_args=["--contract-abi", "evm"])
    assert evm_call(harness, app, "observed()", returns=("uint256[]", "uint256")) == ((1, 99), 2)
