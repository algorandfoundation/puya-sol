"""ARC4 bool parameters (ARC4 profile) are validated on the raw ARC4 byte.

ARC-4 encodes a bool as 0x00/0x80 and packs bool arrays as bits; abicoder v2
rejects any other bool word, so every other byte (and nonzero padding bits)
reverts instead of decoding the top bit (0x01 read as false, 0xff as true).
"""
import base64
import os

from algosdk import abi, transaction
from algosdk.v2client.models import SimulateRequest, SimulateRequestTransactionGroup

SOURCE = "puyasolRegression/contracts/arc4_bool_validation.sol"


def raw(harness, app, signature, *args):
    algod, account = harness.localnet.algod, harness.localnet.account
    txn = transaction.ApplicationNoOpTxn(account.address, algod.suggested_params(), app.app_id,
        app_args=[abi.Method.from_signature(signature).get_selector(), *args], note=os.urandom(8),
        boxes=[(0, b"")] * 4)
    request = SimulateRequest(txn_groups=[SimulateRequestTransactionGroup(
        txns=[transaction.SignedTransaction(txn, None)])],
        allow_empty_signatures=True, allow_unnamed_resources=True)
    group = algod.simulate_transactions(request)["txn-groups"][0]
    if group.get("failure-message"):
        return None
    log = base64.b64decode(group["txn-results"][0]["txn-result"]["logs"][-1])
    return int.from_bytes(log[4:], "big")


def test_arc4_bool_arguments_are_validated(harness):
    app = harness.deploy(harness.compile(SOURCE), "BoolArgs")
    b = lambda byte: raw(harness, app, "b(bool)uint256", bytes([byte]))
    assert (b(0x00), b(0x80)) == (0, 1)
    assert [b(x) for x in (0x01, 0x7F, 0xFF, 0x81, 0x40)] == [None] * 5
    two = lambda byte: raw(harness, app, "two(uint64,bool)uint256", (5).to_bytes(8, "big"), bytes([byte]))
    assert (two(0x80), two(0x00), two(0x01)) == (5, 0, None)
    bfix = lambda byte: raw(harness, app, "bfix(bool[3])uint256", bytes([byte]))
    assert (bfix(0xA0), bfix(0xE0)) == (5, 7)
    assert (bfix(0xFF), bfix(0x3F), bfix(0x01)) == (None, None, None)
    bdyn = lambda body: raw(harness, app, "bdyn(bool[])uint256", body)
    assert (bdyn(b"\x00\x00"), bdyn(b"\x00\x02\xc0"), bdyn(b"\x00\x08\xff")) == (0, 2, 8)
    assert (bdyn(b"\x00\x02\xff"), bdyn(b"\x00\x01\x01")) == (None, None)
    ffix = lambda byte: raw(harness, app, "ffix(bool[3])uint256", bytes([byte]))
    assert (ffix(0xA0), ffix(0xE0)) == (5, 7)
    assert (ffix(0xFF), ffix(0x3F), ffix(0x01)) == (None, None, None)
    fdyn = lambda body: raw(harness, app, "fdyn(bool[])uint256", body)
    assert (fdyn(b"\x00\x00"), fdyn(b"\x00\x02\xc0"), fdyn(b"\x00\x08\xff")) == (0, 2, 8)
    assert (fdyn(b"\x00\x02\xff"), fdyn(b"\x00\x01\x01")) == (None, None)
    for name in ("storeBools", "storeFlags"):
        store = lambda byte: raw(harness, app, f"{name}(bool[3])uint256", bytes([byte]))
        assert (store(0xA0), store(0x60), store(0x01)) == (5, 3, None), name
    getter = lambda byte: raw(harness, app, "byFlag(bool)uint256", bytes([byte]))
    assert (getter(0x80), getter(0x00), getter(0x01)) == (7, 0, None)
