"""`uint256 v = a.push() = 9;`: the value of an assignment to `arr.push()` is the assigned value. It was the new
element's storage slot (`keccak256(0)` for the first element), and a `bool[]` did not compile. The statement form,
`push() += v` and reference-typed elements keep their behaviour. Expectations measured on solc 0.8.38."""

import pytest

from framework.evm import evm_call

FIXTURE = "puyasolRegression/contracts/push_assignment_value.sol"


@pytest.mark.parametrize("via_ir", [True, False], ids=["via-ir", "legacy"])
def test_push_assignment_value(harness, via_ir):
    app = harness.compile_and_deploy(FIXTURE, contract_name="PushAssignmentValue", via_yul_behavior=via_ir,
                                     extra_args=["--contract-abi", "evm"])
    assert evm_call(harness, app, "word()") == (9,)
    assert evm_call(harness, app, "narrow()", returns=("uint8", "uint8")) == (7, 7)
    assert evm_call(harness, app, "signedNarrow()", returns=("int16",)) == (-3,)
    assert evm_call(harness, app, "fixedBytes()", returns=("bytes32",)) == ((5).to_bytes(32, "big"),)
    assert evm_call(harness, app, "flag()", returns=("bool", "uint256")) == (True, 1)
    assert evm_call(harness, app, "byteElement()", returns=("bytes1", "uint256")) == (b"A", 1)
    assert evm_call(harness, app, "chained()") == (555,)
    assert evm_call(harness, app, "argument(uint256)", (41,)) == (42,)
    assert evm_call(harness, app, "statement(uint256)", (41,), returns=("uint256", "uint256")) == (1, 41)
    assert evm_call(harness, app, "compound()", returns=("uint256", "uint256")) == (3, 0)
    assert evm_call(harness, app, "structElement()", returns=("uint256",) * 3) == (1, 3, 6)


def test_push_assignment_value_arc4(harness):
    app = harness.compile_and_deploy(FIXTURE, contract_name="PushAssignmentValue")
    assert int(harness.call(app, "word()").abi_return) == 9
    assert int(harness.call(app, "chained()").abi_return) == 555
    assert int(harness.call(app, "argument(uint256)", 41).abi_return) == 42
