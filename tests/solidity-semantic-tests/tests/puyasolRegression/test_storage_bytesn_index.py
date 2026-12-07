"""Indexing a bytesN held in storage reads a byte of the loaded value."""

import pytest
from Crypto.Hash import keccak
from eth_abi import decode, encode
from framework.revert import ErrorString, Panic

FIXTURE = "puyasolRegression/contracts/storage_bytesn_index.sol"


def call(harness, app, profile, signature, args=(), returns=(), **opts):
    if profile == "arc4":
        result = harness.call(app, signature, *args, **opts)
        if opts.get("expect_revert"): return result
        return () if not returns else (tuple(result.abi_return) if len(returns) > 1 else (result.abi_return,))
    types = [t for t in signature[signature.index("(") + 1:-1].split(",") if t]
    selector = keccak.new(digest_bits=256, data=signature.encode()).digest()[:4]
    result = harness.call_raw(app, selector, extra_args=(encode(types, list(args)),) if types else (), **opts)
    if opts.get("expect_revert"): return result
    return tuple(decode(list(returns), result.logs[-1][4:])) if returns else ()


def byte(harness, app, profile, signature, args):
    (v,) = call(harness, app, profile, signature, args, ["bytes1"])
    return bytes(v)


@pytest.mark.parametrize("via_ir", [False, True])
@pytest.mark.parametrize("profile", ["arc4", "evm"])
def test_storage_bytesn_index(harness, profile, via_ir):
    app = harness.compile_and_deploy(FIXTURE, contract_name="StorageBytesNIndex",
                                     via_yul_behavior=via_ir, extra_args=["--contract-abi", profile])
    assert call(harness, app, profile, "rootSet()", expect_revert=ErrorString('root not set')).reverted
    root = bytes(range(1, 33))
    call(harness, app, profile, "setRoot(bytes32)", (root,))
    assert call(harness, app, profile, "rootSet()", (), ["bool"]) == (True,)
    assert [byte(harness, app, profile, "rootByte(uint256)", (i,)) for i in (0, 7, 31)] == [b"\x01", b"\x08", b"\x20"]
    # An index past the width reverts (EVM: Panic 0x32).
    assert call(harness, app, profile, "rootByte(uint256)", (32,), expect_revert=Panic(0x32)).reverted
    call(harness, app, profile, "setTag(bytes4)", (b"\xde\xad\xbe\xef",))
    assert [byte(harness, app, profile, "tagByte(uint256)", (i,)) for i in range(4)] == [b"\xde", b"\xad", b"\xbe", b"\xef"]
    call(harness, app, profile, "setCode(uint256,bytes8)", (3, b"ABCDEFGH"))
    assert byte(harness, app, profile, "codeByte(uint256,uint256)", (3, 6)) == b"G"
    (text,) = call(harness, app, profile, "toHex(uint256,uint256)", (0xBEEF, 2), ["string"])
    assert text == "0xbeef"
