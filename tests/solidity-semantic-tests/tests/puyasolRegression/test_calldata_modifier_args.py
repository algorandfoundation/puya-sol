"""A modifier's calldata parameter aliases its argument's calldata, as KycNFT's `onlyOwnerSignature(..., bytes
calldata signature, ...)` passes it on to ECDSA.recover. Expectations: solc 0.8.37 on the EVM, legacy and via-IR."""

import pytest
from Crypto.Hash import keccak
from eth_abi import encode

from framework import as_int
from framework.evm import evm_call

FIXTURE = "puyasolRegression/contracts/calldata_modifier_args.sol"
DATA = bytes(range(1, 41))


def value(v):
    return bytes(v) if isinstance(v, (list, tuple, bytes, bytearray)) else as_int(v)


def call(harness, app, profile, signature, args, returns, types=None):
    if profile == "arc4":
        return value(harness.call(app, signature, *args).abi_return)
    return value(evm_call(harness, app, signature, args, returns=(returns,), types=types)[0])


@pytest.mark.parametrize("profile", ["arc4", "evm"])
def test_modifier_calldata_parameter(harness, profile):
    app = harness.compile_and_deploy(FIXTURE, contract_name="CalldataModifierArgs",
                                     extra_args=["--contract-abi", profile])
    # The parameter reaches an internal calldata parameter, Yul's .length and .offset, and a slice.
    assert call(harness, app, profile, "direct(bytes)", (DATA,), "uint256") == 40
    assert call(harness, app, profile, "lastWord()", (), "bytes32") == DATA[:32]
    assert call(harness, app, profile, "lastTail()", (), "uint256") == 39
    # Slice, struct member and conditional arguments.
    assert call(harness, app, profile, "sliced(bytes)", (DATA,), "bytes1") == b"\x03"
    assert call(harness, app, profile, "lastWord()", (), "bytes32") == DATA[2:34]
    pair = (b"\x09" * 3, b"\x07\x08")
    for right, head in ((True, b"\x07"), (False, b"\x09")):
        assert call(harness, app, profile, "member((bytes,bytes),bool)", (pair, right), "bytes1",
                    types=["(bytes,bytes)", "bool"]) == head
    # A struct parameter: its members, and the whole value (`abi.encode(p)`), read through its calldata.
    wide = (b"\x09" * 3, b"\x07" * 40)
    assert call(harness, app, profile, "structured((bytes,bytes))", (wide,), "bytes1", types=["(bytes,bytes)"]) == b"\x09"
    assert call(harness, app, profile, "lastTail()", (), "uint256") == 40
    assert call(harness, app, profile, "lastWord()", (), "bytes32") == keccak.new(
        digest_bits=256, data=encode(["(bytes,bytes)"], [wide])).digest()
    # One modifier twice: each link binds its own parameter, and the function's same-named `data` stays intact.
    assert call(harness, app, profile, "twice(bytes,bytes)", (b"\x01\x02\x03", b"\x05" * 70), "bytes1") == b"\x01"
    assert call(harness, app, profile, "lastWord()", (), "bytes32") == b"\x01\x02\x03" + bytes(29)
    assert call(harness, app, profile, "lastTail()", (), "uint256") == 2
