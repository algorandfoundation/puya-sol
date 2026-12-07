"""A `bytes` value decoded (abi.decode) or copied from calldata into memory: solc clears the word after its payload,
past the free memory pointer, so assembly that wrote there first reads zero after it. Expected values: solc 0.8.38
(1835d247) on py-evm, legacy and via-IR, optimizer off and on: tail 0, length 5, for both."""
import pytest
from eth_abi import encode

from framework.dual import dual_call

FIXTURE = "puyasolRegression/contracts/abi_input_trailing_word.sol"


@pytest.mark.parametrize("function, argument", [("decoded", encode(["bytes"], [b"hello"])), ("copied", b"hello")],
                         ids=["decoded", "copied"])
def test_the_word_after_the_payload_is_cleared(harness, via_ir, profile, function, argument):
    app = harness.deploy(harness.compile(FIXTURE, via_yul_behavior=via_ir, extra_args=["--contract-abi", profile]),
                         "AbiInputTrailingWord")
    tail, length = dual_call(harness, app, profile, f"{function}(bytes)", (argument,), returns=("bytes32", "uint256"))
    assert (bytes(tail), length) == (bytes(32), 5)
