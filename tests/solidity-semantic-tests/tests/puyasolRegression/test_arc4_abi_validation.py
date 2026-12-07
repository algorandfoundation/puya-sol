"""ARC4 ABI boundary validation of call returns and method inputs.

Returns: a foreign AVM app answers every selector with `151f7c75` + chosen bytes (or with no
log), and the caller decodes it through a typed call, a function pointer, try and a routed
low-level call. solc's decoder rejects what is not a canonical value;
measured on legacy solc 0.8.34 + py-evm against the EVM analogue of each case
(bool word 2, int8 word 0x80, a short `bytes`, an out-of-range enum, a missing return: all
revert in all three modes, also when the result is unused). The low-level call alone never
rejects the reply (measured: the analogue's raw `.call` succeeds with the bad data; only the
later abi.decode reverts), so a malformed ARC4 reply comes back unconverted. ARC4 is held to its canonical
encoding: trailing bytes and non-canonical tail offsets, which solc accepts in EVM
words, are rejected.

Inputs: nested bools, bool-array padding bits and enums at method entries and the
constructor (__postInit), as solc rejects a bool word other than 0/1 there (measured: the
nested/constructor analogues revert).
"""
import base64
import os

import pytest
from algosdk import abi, transaction
from algosdk.v2client.models import SimulateRequest, SimulateRequestTransactionGroup
from framework.revert import Check, RawRevert, failed_on

SOURCE = "puyasolRegression/contracts/arc4_abi_validation.sol"
PREFIX = bytes.fromhex("151f7c75")

# Answers any call with the stored payload; "set" stores it; the payload "nolog" logs nothing.
EVIL_TEAL = """#pragma version 10
txn ApplicationID
bz ok
txna ApplicationArgs 0
byte "set"
==
bz reply
byte "p"
txna ApplicationArgs 1
app_global_put
b ok
reply:
byte "p"
app_global_get
dup
byte "nolog"
==
bnz skip
byte 0x151f7c75
swap
concat
log
b ok
skip:
pop
ok:
int 1
"""


def deploy_evil(harness):
    algod, account = harness.localnet.algod, harness.localnet.account
    program = base64.b64decode(algod.compile(EVIL_TEAL)["result"])
    txn = transaction.ApplicationCreateTxn(account.address, algod.suggested_params(),
        transaction.OnComplete.NoOpOC, program, program,
        transaction.StateSchema(0, 1), transaction.StateSchema(0, 0))
    txid = algod.send_transaction(txn.sign(account.private_key))
    return transaction.wait_for_confirmation(algod, txid, 4)["application-index"]


def set_payload(harness, evil, payload):
    algod, account = harness.localnet.algod, harness.localnet.account
    txn = transaction.ApplicationNoOpTxn(account.address, algod.suggested_params(), evil,
        app_args=[b"set", b"nolog" if payload is None else payload], note=os.urandom(8))
    transaction.wait_for_confirmation(algod, algod.send_transaction(txn.sign(account.private_key)), 4)


def selector(app, name):
    return next(m for m in app.app_spec.methods if m.name == name).to_abi_method().get_selector()


# A malformed reply or argument is refused by a validation check: one of puya-sol's decode checks or Puya's ARC-4
# length checks, or a check without a message.
REJECTED = (RawRevert(b""), Check("EVM ABI decode out of bounds"), Check("invalid EVM ABI signed integer padding"),
            Check("invalid number of bytes for arc4.bool"), Check("invalid number of bytes for arc4.uint32"),
            Check("invalid number of bytes for arc4.dynamic_array<arc4.uint8>"),
            Check("invalid tail pointer for (len+(len+utf8[])[])"))


def returned(harness, app, name, *args):
    """The uint256 an ARC4 method returns, or None when a validation check refuses the call (REJECTED)."""
    result = harness.call_raw(app, selector(app, name), extra_args=list(args), simulate=True, extra_fee=10_000)
    if result.reverted:
        assert any(reason.accepts(result) for reason in REJECTED), failed_on(result)
        return None
    log = next(log for log in reversed(result.logs) if log[:4] == PREFIX)
    return int.from_bytes(log[4:], "big")


W = lambda v: (v % (1 << 256)).to_bytes(32, "big")
STRINGS_OK = bytes.fromhex("0002" "0004" "0008" "0002") + b"ab" + bytes.fromhex("0001") + b"c"
# (kind, label, ARC4 payload after the prefix or None for no return log, expected uint256 or None to revert)
RETURN_CASES = [
    ("Bool", "true", b"\x80", 1), ("Bool", "false", b"\x00", 2),
    ("Bool", "0x01", b"\x01", None), ("Bool", "0xff", b"\xff", None),
    ("Bool", "overlong", b"\x80\x00", None), ("Bool", "missing", None, None), ("Bool", "empty", b"", None),
    ("Bytes", "abc", bytes.fromhex("0003") + b"abc", 3), ("Bytes", "0003ff", bytes.fromhex("0003ff"), None),
    ("Bytes", "ffff", bytes.fromhex("ffff"), None), ("Bytes", "overlong", bytes.fromhex("0001ffff"), None),
    ("U32", "5", (5).to_bytes(4, "big"), 5), ("U32", "overlong", (5).to_bytes(4, "big") + b"\x00", None),
    ("U32", "short", b"\x05", None),
    ("Flagged", "5,true", bytes.fromhex("0580"), 1005), ("Flagged", "bool 0x01", bytes.fromhex("0501"), None),
    ("Flagged", "bool 0xc0", bytes.fromhex("05c0"), None),
    ("Picked", "3,C", bytes.fromhex("000302"), 32), ("Picked", "enum 3", bytes.fromhex("000303"), None),
    ("I8", "-1", W(-1), (1 << 256) - 1), ("I8", "127", W(127), 127),
    ("I8", "0x80", W(0x80), None), ("I8", "0xff", W(0xFF), None),
    ("I128", "-2^127", W(-(1 << 127)), (1 << 256) - (1 << 127)),
    ("I128", "2^127", W(1 << 127), None), ("I128", "2^128-1", W((1 << 128) - 1), None),
    ("Strings", "ab,c", STRINGS_OK, 2003),
    ("Strings", "offset past end", bytes.fromhex("0002" "0004" "0fff" "0002") + b"ab", None),
    ("Strings", "non-canonical offset", bytes.fromhex("0002" "0004" "0004" "0002") + b"ab", None),
    ("Flags", "true", bytes.fromhex("000180"), 11), ("Flags", "false", bytes.fromhex("000100"), 10),
    ("Flags", "padding 0x01", bytes.fromhex("000101"), None), ("Flags", "padding 0xff", bytes.fromhex("0001ff"), None),
]

# rawX: (call ok ? 1000 : 0) + returned data length. EVM ABI size of each kind's valid reply.
RAW_EVM_BYTES = {"Bool": 32, "Bytes": 96, "Picked": 64, "I8": 32, "Strings": 256}


def test_arc4_return_validation(harness):
    artifacts = harness.compile(SOURCE)
    caller = harness.deploy(artifacts, "AbiReturnCaller", fund_wei=10_000_000)
    evil = deploy_evil(harness)
    address = evil.to_bytes(32, "big")
    outcomes = []
    for kind, label, payload, expected in RETURN_CASES:
        set_payload(harness, evil, payload)
        modes = ["t", "y", "l"]
        for mode in modes:
            outcomes.append((kind, label, mode, returned(harness, caller, mode + kind, address), expected))
        if kind in RAW_EVM_BYTES:
            # The call itself succeeds either way: a valid reply comes back as EVM ABI data,
            # a malformed one as is (the l* decode above then reverts).
            size = RAW_EVM_BYTES[kind] if expected is not None else len(payload or b"")
            outcomes.append((kind, label, "raw", returned(harness, caller, "raw" + kind, address), 1000 + size))
        if kind == "Bool":
            outcomes.append((kind, label, "pointer", returned(harness, caller, "pBool", address), expected))
            outcomes.append((kind, label, "unused", returned(harness, caller, "tIgnored", address),
                             None if expected is None else 7))
    wrong = [row for row in outcomes if row[3] != row[4]]
    assert not wrong, "\n".join(f"{k} {l} {m}: got {g} want {w}" for k, l, m, g, w in wrong)


def simulate_postinit(harness, app, *args):
    algod, account = harness.localnet.algod, harness.localnet.account
    params = algod.suggested_params()
    params.flat_fee, params.fee = True, 10_000
    txn = transaction.ApplicationNoOpTxn(account.address, params, app.app_id,
        app_args=[selector(app, "__postInit"), *args], note=os.urandom(8))
    request = SimulateRequest(txn_groups=[SimulateRequestTransactionGroup(
        txns=[transaction.SignedTransaction(txn, None)])],
        allow_empty_signatures=True, allow_unnamed_resources=True, extra_opcode_budget=20_000)
    return not algod.simulate_transactions(request)["txn-groups"][0].get("failure-message")


@pytest.mark.one_program("simulates the constructor call as a plain call")
def test_arc4_entry_validation(harness):
    artifacts = harness.compile(SOURCE)
    app = harness.deploy(artifacts, "AbiEntryArgs", ctor_args=[True, (5, True), 2])
    assert returned(harness, app, "made") == 200511
    # struct Inner { bool a; uint8 n; bool b; bool c; }: [a] [n] [b c ......]
    inner = lambda raw: returned(harness, app, "inner", bytes.fromhex(raw))
    assert (inner("8005c0"), inner("0007 00".replace(" ", "")), inner("800580")) == (5111, 7000, 5011)
    assert (inner("0105c0"), inner("8005e0"), inner("8005c1"), inner("ff05c0")) == (None,) * 4
    # struct Outer { Inner i; bool[3] fixedFlags; bool[] flags; Abc e; }: 3 + 1 + 2 + 1 head bytes
    outer = lambda i, fixed, flags, e: returned(harness, app, "outer",
        bytes.fromhex(i + fixed + "0007" + e + flags))
    assert outer("8005c0", "a0", "0002c0", "02") == 20521
    assert outer("8005c0", "a1", "0002c0", "02") is None
    assert outer("8005c0", "a0", "0002c1", "02") is None
    assert outer("8005c0", "a0", "0002c0", "03") is None
    assert outer("8105c0", "a0", "0002c0", "02") is None
    grid = lambda raw: returned(harness, app, "grid", bytes.fromhex(raw))
    assert (grid("0002a0e0"), grid("0000")) == (202, 0)
    assert (grid("0002a0e1"), grid("0002b0e0")) == (None, None)
    rows = lambda raw: returned(harness, app, "rows", bytes.fromhex(raw))
    assert rows("000205800700") == 2112
    assert (rows("000205800701"), rows("000205400700")) == (None, None)
    pair = lambda a, n, e: returned(harness, app, "pair", bytes([a]), n.to_bytes(8, "big"), e.to_bytes(8, "big"))
    assert pair(0x80, 3, 2) == 20031
    assert (pair(0x01, 3, 2), pair(0x80, 256, 2), pair(0x80, 3, 3)) == (None, None, None)

    pending = harness.deploy(artifacts, "AbiEntryArgs", defer_postinit=True)
    e = lambda v: v.to_bytes(8, "big")
    assert simulate_postinit(harness, pending, b"\x80", bytes.fromhex("0580"), e(2))
    assert simulate_postinit(harness, pending, b"\x00", bytes.fromhex("0500"), e(0))
    assert not simulate_postinit(harness, pending, b"\x01", bytes.fromhex("0580"), e(2))
    assert not simulate_postinit(harness, pending, b"\x80", bytes.fromhex("0581"), e(2))
    assert not simulate_postinit(harness, pending, b"\x80", bytes.fromhex("0580"), e(3))
