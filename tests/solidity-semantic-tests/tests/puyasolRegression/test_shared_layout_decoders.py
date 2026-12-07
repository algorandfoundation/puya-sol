"""Shared EVM ABI decoders for same-layout structs, the outlined address padding check and msg.data helper:
values are solc's, malformed address padding still reverts."""

import pytest
from Crypto.Hash import keccak
from eth_abi import decode, encode
from framework.revert import Check


def sel(signature):
    return keccak.new(digest_bits=256, data=signature.encode()).digest()[:4]


def call(harness, app, signature, types, args, returns, *, reverts=False, raw_body=None):
    body = raw_body if raw_body is not None else encode(types, args)
    r = harness.call_raw(app, sel(signature), extra_args=(body,), extra_fee=20_000, budget_pool=4, expect_revert=reverts)
    if reverts:
        assert r.reverted, signature
        return None
    return decode(returns, r.logs[-1][4:])


@pytest.mark.parametrize("via_ir", [False, True], ids=["legacy", "via-ir"])
def test_shared_layout_decoders(harness, via_ir):
    artifacts = harness.compile("puyasolRegression/contracts/shared_layout_decoders.sol",
                                via_yul_behavior=via_ir, extra_args=["--contract-abi", "evm"])
    app = harness.deploy(artifacts, "SharedLayoutDecoders", fund_wei=10_000_000)
    a1, a2 = "0x" + "11" * 20, "0x" + "22" * 20
    S = "(address,uint256,uint256,address,uint256)"
    row = (a1, 7, 1234, a2, 9)
    for name in ("supply", "withdraw"):
        out = call(harness, app, f"{name}({S})", [S], [row], ["address", "uint256", "uint256", "address", "uint256"])
        assert (out[0].lower(), out[1], out[2], out[3].lower(), out[4]) == row
    F = "(address,uint256,bool,address,uint256)"
    out = call(harness, app, f"flagged({F})", [F], [(a1, 3, True, a2, 4)], ["address", "uint256", "bool", "address", "uint256"])
    assert out[2] is True and out[3].lower() == a2
    assert call(harness, app, f"both({S},{S})", [S, S], [row, (a2, 1, 5, a1, 2)], ["uint256"]) == (1234 * 1000 + 5,)
    enc_s, enc_w = encode([S], [row]), encode([S], [(a2, 1, 5, a1, 2)])
    out = call(harness, app, "decodeBoth(bytes,bytes)", ["bytes", "bytes"], [enc_s, enc_w], ["uint256", "address"])
    assert out[0] == 1239 and out[1].lower() == a1
    # a dirty high byte in an address word is rejected by the shared padding check
    bad = bytearray(encode([S], [row])); bad[0] = 1
    call(harness, app, f"supply({S})", None, None, None, reverts=Check('invalid EVM ABI address padding'), raw_body=bytes(bad))
    bad = bytearray(encode([S], [row])); bad[3 * 32] = 1
    call(harness, app, f"withdraw({S})", None, None, None, reverts=Check('invalid EVM ABI address padding'), raw_body=bytes(bad))
    # msg.data is selector ++ body
    body = encode([], [])
    (data,) = call(harness, app, "data()", [], [], ["bytes"])
    assert data == sel("data()") + body
    # unused dirty addresses (measured on solc + py-evm): a value argument and
    # a memory struct revert on both; a calldata struct field is validated
    # only when read (returns 5)
    dirty = b"\x01" + bytes(11) + bytes.fromhex("11" * 20) + (5).to_bytes(32, "big")
    call(harness, app, "unusedArg(address,uint256)", None, None, None, reverts=Check('invalid EVM ABI address padding'), raw_body=dirty)
    assert call(harness, app, "unusedField((address,uint256))", None, None, ["uint256"], raw_body=dirty) == (5,)
    call(harness, app, "unusedMemField((address,uint256))", None, None, None, reverts=Check('invalid EVM ABI address padding'), raw_body=dirty)
