"""common.py : what both legs of the CTFExchange state-snapshot replay share.

The replay unit is a FRAME: one top-level call into the CTFExchange (0x4bfb…982e, Polygon) from a mainnet
transaction (matchOrders / fillOrder / fillOrders from Polymarket's operator, cancelOrder(s) from makers, admin
calls), replayed as a top-level call from its own msg.sender in mainnet order. A call into the exchange nested inside
another exchange frame (the CTF's onERC1155Received callback) is part of that frame's own replay.

Three contracts run on both legs: the exchange (app 20001), the collateral (a UChildERC20 stand-in with USDC.e's
storage layout, app 20002) and the ConditionalTokens (the 0.8 port cases/cd_pm_ctf, app 20003). Before the window both
legs hold the same pre-window storage: every slot the window touched, as mainnet held it (fetch.py), written at the
slot the leg's own address space derives for the same logical entry (Attributor's path, translated by Identity).

One address space on both legs, as in pmctf: a contract is its app identity (12 zero bytes ++ the app id; the EVM
leg deploys the same bytecode at that address); every other address keeps its mainnet identity (an AVM sender is
the 32-byte account 12 derived bytes ++ the mainnet address, whose EVM-ABI msg.sender is the mainnet address). So
the makers, signers, takers and operators of mainnet orders are themselves on both legs, and their ECDSA signatures
verify unmodified — once the three hashes that name a contract's MAINNET address are kept mainnet's (prepare.py,
the replay port, identical on both legs):

  * the EIP-712 domain separator (verifyingContract = 0x4bfb…982e, chainId = 137);
  * the CTF's position ids (keccak(collateral, collection): the stand-in counts as USDC.e 0x2791…4174), so every
    signed order's tokenId and every seeded balance names the same position on both legs and on mainnet;
  * the Polymarket proxy / Gnosis Safe wallet addresses (CREATE2 over the mainnet factories, which stay the
    exchange's stored proxyFactory / safeFactory): the factories' implementation answers are constants.

Deviation from mainnet, by construction: the makers' wallets have no code on either leg, so an ERC-1155 transfer to
a proxy / safe wallet runs no onERC1155Received (isContract is false); such a callback emits nothing on mainnet.
"""
from __future__ import annotations

import gzip
import json
import os
import pathlib
import sys

from eth_utils import keccak

HERE = pathlib.Path(__file__).resolve().parent
LANE = HERE.parent
sys.path.append(str(LANE))
from lanes import app_identity  # noqa: E402

FIXTURE = HERE / os.environ.get("PMEXCH_FIXTURE", "fixture")
OUT = pathlib.Path(os.environ.get("PMEXCH_OUT", "/tmp/pm-exch/out"))
FRAMES = FIXTURE / "frames.jsonl.gz"
STATE = FIXTURE / "state.json.gz"

EXCHANGE = "0x4bfb41d5b3570defd03c39a9a4d8de6bd8b8982e"
CTF = "0x4d97dcd97ec945f40cf65f87097ace5ea0476045"
USDC = "0x2791bca1f2de4661ed88a30c99a7a9449aa84174"
PROXY_FACTORY = "0xab45c5a4b0c941a2f231c04c3f49182e1a254052"
SAFE_FACTORY = "0xaacfeea03eb1561c4e67d661e40682bd20e3541b"
KEPT = (EXCHANGE, CTF, USDC)
EXCHANGE_CREATOR = "0x81fd0e5e7372ed171f421a7c33a4b263ea9dcc25"

EXCHANGE_APP, USDC_APP, CTF_APP = 20001, 20002, 20003   # app 9001 is the oracle's outer driver
APPS = {EXCHANGE: EXCHANGE_APP, USDC: USDC_APP, CTF: CTF_APP}
NAMES = {EXCHANGE: "CTFExchange", USDC: "USDCStandIn", CTF: "ConditionalTokens"}

SEL = lambda s: keccak(text=s)[:4].hex()
ORDER = "(uint256,address,address,address,uint256,uint256,uint256,uint256,uint256,uint256,uint8,uint8,bytes)"
SIGS = [f"matchOrders({ORDER},{ORDER}[],uint256,uint256[])", f"fillOrder({ORDER},uint256)",
        f"fillOrders({ORDER}[],uint256[])", f"cancelOrder({ORDER})", f"cancelOrders({ORDER}[])",
        "registerToken(uint256,uint256,bytes32)", "incrementNonce()", "addOperator(address)", "addAdmin(address)",
        "removeOperator(address)", "removeAdmin(address)", "renounceOperatorRole()", "renounceAdminRole()",
        "pauseTrading()", "unpauseTrading()", "setProxyFactory(address)", "setSafeFactory(address)",
        "onERC1155Received(address,address,uint256,uint256,bytes)",
        "onERC1155BatchReceived(address,address,uint256[],uint256[],bytes)"]
KIND = {SEL(s): s.split("(")[0] for s in SIGS}

# -- storage layouts (solc storageLayout of the three programs; USDC.e = UChildERC20 behind its proxy) ------------
# map: (variable, base slot, key types, value) with value = number of words of a struct, or "dyn" (uint[] data)
LAYOUTS = {
    EXCHANGE: {"plain": {0: "locked", 3: "paused", 6: "proxyFactory", 7: "safeFactory"},
               "maps": [("admins", 1, ["address"], 1), ("operators", 2, ["address"], 1), ("nonces", 4, ["address"], 1),
                        ("registry", 5, ["uint256"], 2), ("orderStatus", 8, ["bytes32"], 2)]},
    CTF: {"plain": {},
          "maps": [("_balances", 1, ["uint256", "address"], 1), ("_operatorApprovals", 2, ["address", "address"], 1),
                   ("payoutNumerators", 3, ["bytes32"], "dyn"), ("payoutDenominator", 4, ["bytes32"], 1)]},
    # UChildERC20 (with its blocklist at 12 and pause flag at 13) behind a proxy whose own two slots stay EVM-only
    USDC: {"plain": {2: "_totalSupply", 13: "paused"},
           "maps": [("_balances", 0, ["address"], 1), ("_allowances", 1, ["address", "address"], 1),
                    ("blocked", 12, ["address"], 1)],
           "proxy": {int.from_bytes(keccak(text="matic.network.proxy.implementation"), "big"),
                     int.from_bytes(keccak(text="matic.network.proxy.owner"), "big")}},
}
DYN_SCAN = 16          # payoutNumerators: data words attributed per condition


def w32(n: int) -> bytes:
    return n.to_bytes(32, "big")


def slot_hex(n: int) -> str:
    return "0x" + w32(n).hex()


def enc_key(typ: str, k: bytes) -> bytes:
    return bytes(12) + k if typ == "address" else k


class Attributor:
    """mainnet slot -> logical path [variable, [keys hex], word] (word = struct word, or ["len"] / ["data", i] of a
    dynamic array), None while no candidate explains it; dense slots (< 2^16) are their own path ["slot", n]"""

    def __init__(self):
        self.paths: dict[tuple[str, str], list | None] = {}
        self._tables_of: dict[str, dict] = {}
        self.words, self.addrs = set(), set()

    def begin(self, words: set, addrs: set) -> None:
        """the next transaction's candidate keys"""
        self.words, self.addrs, self._tables_of = words, addrs, {}

    def _tables(self, acc: str) -> dict:
        if acc in self._tables_of:
            return self._tables_of[acc]
        words, addrs = self.words, self.addrs
        cand = {"address": sorted(addrs | {bytes.fromhex(a[2:]) for a in KEPT}),
                "uint256": sorted(words), "bytes32": sorted(words)}
        table = {}
        for var, base, keys, value in LAYOUTS[acc]["maps"]:
            p = w32(base)
            if len(keys) == 1:
                for k in cand[keys[0]]:
                    s = int.from_bytes(keccak(enc_key(keys[0], k) + p), "big")
                    if value == "dyn":
                        table[s] = [var, [k.hex()], ["len"]]
                        d = int.from_bytes(keccak(w32(s)), "big")
                        for i in range(DYN_SCAN):
                            table[(d + i) % 2 ** 256] = [var, [k.hex()], ["data", i]]
                    else:
                        for j in range(value):
                            table[(s + j) % 2 ** 256] = [var, [k.hex()], j]
            else:
                for k1 in cand[keys[0]]:
                    inner = keccak(enc_key(keys[0], k1) + p)
                    for k2 in cand[keys[1]]:
                        s = int.from_bytes(keccak(enc_key(keys[1], k2) + inner), "big")
                        table[s] = [var, [k1.hex(), k2.hex()], 0]
        self._tables_of[acc] = table
        return table

    def attribute(self, acc: str, slot: str) -> None:
        n = int(slot, 16)
        if self.paths.get((acc, slot)) is not None:
            return
        if n in LAYOUTS[acc].get("proxy", ()):
            self.paths[(acc, slot)] = ["proxy"]
        elif n < 2 ** 16:
            self.paths[(acc, slot)] = ["slot", n]
        else:
            self.paths[(acc, slot)] = self._tables(acc).get(n)


class Identity:
    """the replay's address space: mainnet contract address -> app identity; logical path -> replay slot and the
    page box holding it (docs/storage-format.md: named by the slot with its low 6 bits cleared, 64 words)"""

    def __init__(self):
        self.ident = {bytes.fromhex(a[2:]): app_identity(app) for a, app in APPS.items()}

    def addr(self, a: bytes) -> bytes:
        return self.ident.get(a, a)

    def addr_hex(self, a: str) -> str:
        return "0x" + self.addr(bytes.fromhex(a[2:].lower())).hex()

    def account(self, a: str) -> bytes:
        return app_identity(APPS[a])

    def locate(self, acc: str, slot: str, path) -> tuple[int, bytes, int]:
        """(replay slot, AVM box name, word index in that page box)"""
        n = self.replay_slot(acc, slot, path)
        return n, w32(n - n % 64), n % 64

    def replay_slot(self, acc: str, slot: str, path) -> int:
        n = int(slot, 16)
        if path is None or path[0] == "slot":  # unattributed, or a declared slot: the same slot
            return n
        var, keys, word = path
        _var, base, types, _value = next(m for m in LAYOUTS[acc]["maps"] if m[0] == var)
        ks = [bytes.fromhex(k) for k in keys]
        ks = [self.addr(k) if t == "address" else k for t, k in zip(types, ks)]
        s = w32(base)
        for t, k in zip(types, ks):
            s = keccak(enc_key(t, k) + s)
        s = int.from_bytes(s, "big")
        if isinstance(word, int):
            return (s + word) % 2 ** 256
        if word[0] == "len":
            return s
        return (int.from_bytes(keccak(w32(s)), "big") + word[1]) % 2 ** 256

    def rewrite_hex(self, h: str) -> str:
        """mainnet -> replay for log topics / data: a word naming a kept contract becomes its identity"""
        b = bytearray(bytes.fromhex(h))
        for k in range(0, len(b) - 31, 32):
            w = bytes(b[k:k + 32])
            if w[:12] == bytes(12) and w[12:] in self.ident:
                b[k:k + 32] = bytes(12) + self.ident[w[12:]]
        return bytes(b).hex()


def load_frames(limit: int | None = None) -> list[dict]:
    """the top-level exchange frames (an exchange call nested in another exchange frame is part of it)"""
    out = []
    with gzip.open(FRAMES, "rt") as f:
        for line in f:
            fr = json.loads(line)
            if fr["nested_in"] is not None:
                continue
            fr["i"] = len(out)
            out.append(fr)
            if limit is not None and len(out) >= limit:
                break
    return out


def load_state() -> dict:
    return json.loads(gzip.open(STATE, "rt").read())


def committed(fr: dict) -> bool:
    return fr["type"] == "CALL" and not fr["error"] and not fr["undone"]


def kind(fr: dict) -> str:
    return KIND.get(fr["input"][2:10], fr["input"][:10])


def sender_account(address: str) -> str:
    """the 32-byte AVM account (hex) whose EVM-ABI msg.sender is `address` (pmctf's derivation)"""
    import hashlib
    a = bytes.fromhex(address.lower()[2:])
    return (hashlib.sha256(b"pmctf-replay:" + a).digest()[:12] + a).hex()


def writes_before(state: dict, t: int, ident: Identity, first: bool) -> list[tuple[str, int, bytes, int, bytes]]:
    """the storage both legs write before transaction t: the seed (first frame of the window) and t's drift, as
    (mainnet account, replay slot, AVM box name, word offset, 32-byte value)"""
    paths = state["paths"]
    items = []
    if first:
        for acc, slots in state["seed"].items():
            items += [(acc, s, v) for s, v in slots.items()]
    items += [tuple(x) for x in state["txns"][t]["drift"]]
    out = []
    for acc, s, v in items:
        path = paths.get(f"{acc} {s}")
        if path == ["proxy"]:                 # the USDC.e proxy's own slots: the stand-in has no proxy
            continue
        slot, box, off = ident.locate(acc, s, path)
        out.append((acc, slot, box, off, w32(int(v, 16))))
    return out


def order_signature_types(fr: dict) -> list[int]:
    """the signatureType of every order in a trade frame (0 EOA, 1 POLY_PROXY, 2 POLY_GNOSIS_SAFE)"""
    from eth_abi import decode
    sel, data = fr["input"][2:10], bytes.fromhex(fr["input"][10:])
    try:
        if KIND.get(sel) == "matchOrders":
            taker, makers, _, _ = decode([ORDER, ORDER + "[]", "uint256", "uint256[]"], data)
            orders = [taker, *makers]
        elif KIND.get(sel) == "fillOrder":
            orders = [decode([ORDER, "uint256"], data)[0]]
        elif KIND.get(sel) == "fillOrders":
            orders = list(decode([ORDER + "[]", "uint256[]"], data)[0])
        else:
            return []
    except Exception:
        return []
    return [int(o[11]) for o in orders]


def _replay(state: dict, ident: Identity, items) -> list[tuple[str, int, str]]:
    out = []
    for acc, s, v in items:
        path = state["paths"].get(f"{acc} {s}")
        if path != ["proxy"]:
            out.append((acc, ident.locate(acc, s, path)[0], v))
    return out


def post_slots(state: dict, t: int, ident: Identity) -> list[tuple[str, int]]:
    """the replay slots of every kept slot mainnet changed in transaction t"""
    return [(acc, slot) for acc, slot, _v in _replay(state, ident, state["txns"][t]["post"])]


def post_values(state: dict, t: int, ident: Identity) -> dict[tuple[str, int], int]:
    """mainnet's value after transaction t of every kept slot it changed, at its replay slot"""
    return {(acc, slot): int(v, 16) for acc, slot, v in _replay(state, ident, state["txns"][t]["post"])}


def window_slots(state: dict, ident: Identity, last_t: int) -> list[tuple[str, int]]:
    """every replay slot the window seeded, drifted or changed up to transaction last_t"""
    items = [(acc, s, v) for acc, slots in state["seed"].items() for s, v in slots.items()]
    for tx in state["txns"][:last_t + 1]:
        items += [tuple(x) for x in tx["drift"]] + [tuple(x) for x in tx["post"]]
    return sorted({(acc, slot) for acc, slot, _v in _replay(state, ident, items)})


def post_writes(state: dict, t: int, ident: Identity) -> list[tuple[str, int, bytes, int, bytes]]:
    """mainnet's post-state of transaction t as writes_before's items (the AVM leg's re-sync)"""
    out = []
    for acc, s, v in state["txns"][t]["post"]:
        path = state["paths"].get(f"{acc} {s}")
        if path == ["proxy"]:
            continue
        slot, box, off = ident.locate(acc, s, path)
        out.append((acc, slot, box, off, w32(int(v, 16))))
    return out
