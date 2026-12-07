"""`calldataload(lt(a, b))`, `calldatacopy(0, lt(a, b), 0x20)`: a comparison as the calldata offset reached the
padded-read helper as a bool and every call failed (`b> arg 1 wanted bigint but got uint64`). Expectations: the
call's own calldata, read at offset 0 or 1 (measured on solc 0.8.38)."""

import pytest
from eth_abi import encode

from framework.evm import evm_call
from framework.values import evm_selector

FIXTURE = "puyasolRegression/contracts/yul_calldata_bool_offset.sol"


def word(signature, types, arguments, offset):
    data = evm_selector(signature) + encode(types, arguments)
    return (data + bytes(64))[offset:offset + 32]


@pytest.mark.parametrize("via_ir", [True, False], ids=["via-ir", "legacy"])
def test_comparison_as_calldata_offset(harness, via_ir):
    app = harness.compile_and_deploy(FIXTURE, contract_name="YulCalldataBoolOffset", via_yul_behavior=via_ir,
                                     extra_args=["--contract-abi", "evm"])
    pair = ["uint256", "uint256"]
    for a, b in ((1, 2), (2, 1), (0, 0), (1 << 255, 5)):
        signature = "loadLt(uint256,uint256)"
        expected = int.from_bytes(word(signature, pair, (a, b), int(a < b)), "big")
        assert evm_call(harness, app, signature, (a, b))[0] == expected, (a, b)
        signature = "loadEqInSum(uint256,uint256)"
        expected = (int.from_bytes(word(signature, pair, (a, b), int(a == b)), "big")
                    + int.from_bytes(word(signature, pair, (a, b), int(a > b)), "big")) % (1 << 256)
        assert evm_call(harness, app, signature, (a, b))[0] == expected, (a, b)
        signature = "copyLt(uint256,uint256)"
        assert evm_call(harness, app, signature, (a, b), returns=("bytes32",))[0] == word(signature, pair, (a, b), int(a < b))
    for a in (0, 1, 1 << 200):
        signature = "loadIszero(uint256)"
        expected = int.from_bytes(word(signature, ["uint256"], (a,), int(a == 0)), "big")
        assert evm_call(harness, app, signature, (a,))[0] == expected, a
    for a, b in ((-1, 1), (1, -1), (0, 0)):
        signature = "copySgt(int256,int256)"
        expected = word(signature, ["int256", "int256"], (a, b), int(a > b))
        assert evm_call(harness, app, signature, (a, b), returns=("bytes32",))[0] == expected, (a, b)


def test_measured_words(harness):
    """Three of the values above as solc 0.8.38 returned them on an EVM."""
    app = harness.compile_and_deploy(FIXTURE, contract_name="YulCalldataBoolOffset", extra_args=["--contract-abi", "evm"])
    assert evm_call(harness, app, "loadLt(uint256,uint256)", (1, 2))[0] == 0x65755D << 232
    assert evm_call(harness, app, "loadIszero(uint256)", (1,))[0] == 0xDDA9DDD3 << 224
    assert evm_call(harness, app, "copySgt(int256,int256)", (-1, 1), returns=("bytes32",))[0] == bytes.fromhex(
        "373e17b4" + "ff" * 28)
