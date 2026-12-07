#!/usr/bin/env python3
"""Generate deterministic current-CCTP-V2 scenarios from prepared release cases.

Uses the existing replay file shape; hist_ok holds the explicit expected result
for these synthetic calls. No scenario is represented as an actual transaction.
Run with a Python environment containing eth-keys and eth-utils.
"""

from pathlib import Path
import argparse
import json, shutil, hashlib
from eth_keys import keys
from eth_utils import keccak

parser = argparse.ArgumentParser(description=__doc__)
parser.add_argument("cases", type=Path)
parser.add_argument("config", type=Path)
parser.add_argument("output", type=Path, help="new output directory")
options = parser.parse_args()
base = options.output
base.mkdir(parents=True, exist_ok=False)
dst = base / "cases"
shutil.copytree(
    options.cases,
    dst,
    ignore=lambda d, n: [
        x for x in n if x.startswith("compile-") or x in {"out_stub_direct"}
    ],
)
config = json.loads(options.config.read_text())
tags = list(config["cases"])
T, M, N = tags
owner = "0x" + "11" * 20
user = "0x" + "22" * 20
fee = "0x" + "33" * 20
controller = "0x" + "44" * 20
addresses = {owner: 1, user: 2, fee: 3, controller: 4}


def addr(a):
    return {"__dep__": a}


def raw(a):
    return bytes(12) + bytes.fromhex(a[2:])


def blob(b):
    return {"__b__": b.hex()}


def word(i, n=32):
    return i.to_bytes(n, "big")


usdc = config["stub"]["address"]
messenger = config["cases"][M]["address"]
minter = config["cases"][N]["address"]
# Deterministic local-only attesters; these never authorize public-chain actions.
attesters = sorted(
    [keys.PrivateKey(word(1001)), keys.PrivateKey(word(1002))],
    key=lambda k: k.public_key.to_canonical_address(),
)
config["init_calls"] = [
    {
        "tag": T,
        "sig": "initialize(address,address,address,address,address[],uint256,uint256)",
        "args": [addr(owner)] * 4
        + [
            [addr("0x" + k.public_key.to_canonical_address().hex()) for k in attesters],
            2,
            8192,
        ],
    },
    {
        "tag": M,
        "sig": "initialize((address,address,address,address,address,address),uint256,uint32[],bytes32[])",
        "args": [
            [
                addr(owner),
                addr(owner),
                addr(fee),
                addr(owner),
                addr(minter),
                addr(controller),
            ],
            0,
            [1],
            [blob(raw(messenger))],
        ],
    },
]
config["init_calls"].append(
    {"tag": N, "sig": "updatePauser(address)", "args": [addr(owner)]}
)
all_cases = {}
histories = {}
rows = []
for tag in tags + ["cctp_minter"]:
    p = dst / tag
    r = json.loads((p / "registry.json").read_text())
    r.update(creator=owner, senders=addresses, args=addresses)
    (p / "registry.json").write_text(json.dumps(r, indent=2))
    if tag not in tags:
        continue
    d = json.loads((p / "case.json").read_text())
    d["creation"].update(creator=owner, ts=1000000, block=100)
    d["txns"] = []
    all_cases[tag] = d
    c = json.loads((p / "calls.json").read_text())
    c["calls"] = []
    c["meta"]["n"] = 0
    if tag == N:
        c["meta"]["ctor_args"] = [addr(owner)]
    if tag == M:
        c["meta"]["ctor_args"] = [addr(config["cases"][T]["address"]), 1]
    histories[tag] = c


def call(tag, sig, args, ok=True, sender=owner, label=None, returns=None):
    idx = len(histories[tag]["calls"])
    seq = len(rows)
    h = "0x" + hashlib.sha256(("cctp-latest-scenario-" + str(seq)).encode()).hexdigest()
    ts = 1000100 + seq
    histories[tag]["calls"].append(
        {
            "i": idx,
            "hash": h,
            "ts": ts,
            "hist_ok": ok,
            "value": "0",
            "sender": {"__addr__": addresses[sender]},
            "sig": sig,
            "args": args,
            "skip": None,
            "seed_usdc": sig.startswith("depositForBurn"),
        }
    )
    all_cases[tag]["txns"].append(
        {
            "hash": h,
            "from": sender,
            "input": "0x",
            "value": "0",
            "hist_ok": ok,
            "ts": ts,
            "block": 101 + seq,
            "txindex": 0,
        }
    )
    rows.append(
        {
            "hash": h,
            "label": label or sig,
            "expected_ok": ok,
            "expected_return": returns,
            "tag": tag,
        }
    )


call(N, "addLocalTokenMessenger(address)", [addr(messenger)])
call(N, "linkTokenPair(address,uint32,bytes32)", [addr(usdc), 1, blob(raw(usdc))])
call(N, "setMaxBurnAmountPerMessage(address,uint256)", [addr(usdc), 10**12])
call(
    M, "getMinFeeAmount(uint256)", [0], returns=0, label="zero fee accepts zero amount"
)
call(
    M,
    "setMinFee(uint256)",
    [100],
    False,
    sender=user,
    label="only fee controller may set fee",
)
call(
    M,
    "setMinFee(uint256)",
    [10**7],
    False,
    sender=controller,
    label="reject fee at multiplier",
)
call(M, "setMinFee(uint256)", [1], sender=controller)
for amount, expected in [
    (0, None),
    (1, None),
    (2, 1),
    (9999999, 1),
    (10**7, 1),
    (10**8, 10),
]:
    call(
        M,
        "getMinFeeAmount(uint256)",
        [amount],
        expected is not None,
        sender=user,
        label="fee rounding amount " + str(amount),
        returns=expected,
    )
call(M, "setMinFee(uint256)", [10**7 - 1], sender=controller)
call(M, "getMinFeeAmount(uint256)", [10**7], returns=10**7 - 1)
call(
    M,
    "getMinFeeAmount(uint256)",
    [2**256 - 1],
    False,
    label="minimum fee multiplication overflow",
)
call(M, "setMinFee(uint256)", [100000], sender=controller)
burn = "depositForBurn(uint256,uint32,bytes32,address,bytes32,uint256,uint32)"


def burn_args(amount=1000, max_fee=10, domain=1, recipient=None, finality=1000):
    return [
        amount,
        domain,
        blob(raw(user) if recipient is None else recipient),
        addr(usdc),
        blob(bytes(32)),
        max_fee,
        finality,
    ]


call(M, burn, burn_args(), sender=user, label="burn at minimum fee")
call(M, burn, burn_args(max_fee=9), False, sender=user, label="burn below minimum fee")
call(
    M,
    burn,
    burn_args(max_fee=1000),
    False,
    sender=user,
    label="fee cannot consume entire amount",
)
call(M, burn, burn_args(amount=0, max_fee=0), False, sender=user, label="zero burn")
call(
    M,
    burn,
    burn_args(recipient=bytes(32)),
    False,
    sender=user,
    label="zero mint recipient",
)
call(
    M,
    burn,
    burn_args(domain=99),
    False,
    sender=user,
    label="unconfigured remote domain",
)
hook = burn.replace("depositForBurn(", "depositForBurnWithHook(")[:-1] + ",bytes)"
call(M, hook, burn_args() + [blob(b"hello-hook")], sender=user, label="burn with hook")
call(
    M, hook, burn_args() + [blob(b"")], False, sender=user, label="empty hook rejected"
)
call(M, "denylist(address)", [addr(user)])
call(M, burn, burn_args(), False, sender=user, label="denylisted burn sender")
call(M, "unDenylist(address)", [addr(user)])
call(M, burn, burn_args(), sender=user, label="burn after undenylist")
call(T, "pause()", [])
call(
    M, burn, burn_args(), False, sender=user, label="transmitter pause rolls back burn"
)
call(T, "unpause()", [])
call(M, "setMinFeeController(address)", [addr(user)], False, sender=user)
call(M, "setMinFeeController(address)", [addr(user)])
call(
    M,
    "setMinFee(uint256)",
    [0],
    False,
    sender=controller,
    label="old fee controller loses authority",
)
call(M, "setMinFee(uint256)", [0], sender=user)
call(
    M,
    burn,
    burn_args(max_fee=0),
    sender=user,
    label="zero fee burn after controller change",
)
nonce = 1000


def message(
    finality=2000,
    amount=1000,
    maxfee=20,
    charged=0,
    expiration=0,
    version=1,
    bodyversion=1,
    domain=0,
    caller=None,
    hook=b"",
    short=False,
    use_nonce=None,
    noncanonical_padding=False,
):
    global nonce
    nonce += 1
    n = nonce if use_nonce is None else use_nonce
    recipient = raw(messenger)
    mint_recipient = raw(user)
    if noncanonical_padding:
        recipient = b"\xa5" * 12 + recipient[12:]
        mint_recipient = b"\x5a" * 12 + mint_recipient[12:]
    body = (
        word(bodyversion, 4)
        + raw(usdc)
        + mint_recipient
        + word(amount)
        + raw(user)
        + word(maxfee)
        + word(charged)
        + word(expiration)
        + hook
    )
    if short:
        body = body[:100]
    msg = (
        word(version, 4)
        + word(1, 4)
        + word(domain, 4)
        + word(n)
        + raw(messenger)
        + recipient
        + (bytes(32) if caller is None else raw(caller))
        + word(500, 4)
        + word(finality, 4)
        + body
    )
    digest = keccak(msg)
    sig = b"".join(
        k.sign_msg_hash(digest).to_bytes()[:-1]
        + bytes([k.sign_msg_hash(digest).v + 27])
        for k in attesters
    )
    return msg, sig


def receive(label, ok=True, payload=None, **kwargs):
    msg, sig = payload if payload else message(**kwargs)
    call(
        T,
        "receiveMessage(bytes,bytes)",
        [blob(msg), blob(sig)],
        ok,
        sender=user,
        label=label,
    )
    return msg, sig


first = receive("finalized mint")
receive("nonce replay rejected", False, payload=first)
receive("fast mint and fee split", finality=1000, charged=10)
receive("minimum finality 500 accepted", finality=500)
receive("finality 499 rejected", False, finality=499)
receive("hook bytes preserved on receive", hook=b"completed-hook")
receive("fee above maximum rejected", False, charged=21)
receive("fee consumes amount rejected", False, charged=1000, maxfee=1000)
receive("expired message rejected", False, expiration=1)
receive("wrong destination domain", False, domain=99)
receive("wrong message version", False, version=2)
receive("wrong burn message version", False, bodyversion=2)
receive("short burn message", False, short=True)
receive("restricted caller accepted", caller=user)
receive("restricted caller rejected", False, caller=owner)
msg, sig = message()
receive("missing attestation", False, payload=(msg, b""))
receive("same nonce valid after failed attestation", payload=(msg, sig))
msg, sig = message()
receive("duplicate attester rejected", False, payload=(msg, sig[:65] * 2))
receive("descending attesters rejected", False, payload=(msg, sig[65:] + sig[:65]))
receive(
    "modified signed message rejected",
    False,
    payload=(msg[:-1] + bytes([msg[-1] ^ 1]), sig),
)
call(N, "pause()", [])
msg, sig = message()
receive("nested minter failure rolls back nonce", False, payload=(msg, sig))
call(N, "unpause()", [])
receive("same nonce succeeds after nested failure", payload=(msg, sig))
call(
    T,
    "usedNonces(bytes32)",
    [blob(msg[12:44])],
    returns=1,
    label="successful retry consumed nonce",
)
call(T, "pause()", [])
receive("paused transmitter rejects receive", False)
call(T, "unpause()", [])
receive("address casts discard upper 96 bits", noncanonical_padding=True)
for tag in tags:
    histories[tag]["meta"]["n"] = len(histories[tag]["calls"])
    (dst / tag / "calls.json").write_text(json.dumps(histories[tag], indent=2))
    (dst / tag / "case.json").write_text(json.dumps(all_cases[tag], indent=2))
    (dst / tag / "logs.json").write_text("{}")
(base / "joint_config.json").write_text(json.dumps(config, indent=2))
(base / "expected.json").write_text(json.dumps(rows, indent=2))
print("scenarios", len(rows))
