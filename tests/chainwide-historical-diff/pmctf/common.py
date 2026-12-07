"""common.py : what both legs of the ConditionalTokens oracle replay share.

The replay unit is a FRAME: one call into the CTF (0x4d97…6045, Polygon) at any depth of a mainnet transaction, as
fetch.py lifted it from the transaction's call trace. Most of the CTF's traffic is internal: splitPosition and
mergePositions from market makers (FPMM buy/sell/addFunding/removeFunding), safeTransferFrom and
safeBatchTransferFrom between makers and proxy wallets, redeemPositions from proxy wallets, reportPayouts from
oracle contracts. Each frame is replayed as a top-level call from its own msg.sender, in mainnet execution order;
the callers themselves are not deployed (their own logic is not under test, and every effect they had on the CTF
is a frame of its own).

One address space on both legs. The CTF and the collateral stand-ins are AVM apps: identity = 12 zero bytes ++ the
app id (the EVM leg deploys the same bytecode at those addresses). Every other address keeps its mainnet identity:
an AVM sender is the 32-byte account (12 derived bytes ++ the mainnet address), whose EVM-ABI msg.sender is its
low 20 bytes, the mainnet address itself. Condition ids (keccak(oracle, questionId, count)) and collection ids (no
address involved) therefore equal mainnet's; position ids (keccak(collateral, collectionId)) name the stand-in
instead of the mainnet token, so calldata position ids are rewritten through a map computed here from the CTF's
own derivation (alt_bn128 point per index set; see collection_id) over every split / merge / redeem in the window.

Deviation from mainnet, by construction: the receivers' ERC-1155 callbacks (onERC1155Received / BatchReceived on a
market maker or proxy wallet) do not run, because no caller has code in the replay (isContract is false on both
legs); a frame nested inside such a callback runs after the frame that called out. The collateral is a stand-in
(standins/CollateralStandIn.sol): a sender is credited what it spends, the CTF only what it was paid.
"""
from __future__ import annotations

import gzip
import hashlib
import json
import os
import pathlib
import sys

from eth_utils import keccak

HERE = pathlib.Path(__file__).resolve().parent
LANE = HERE.parent
sys.path.append(str(LANE))
from lanes import app_identity  # noqa: E402,F401  (C.app_identity)
FIXTURE = HERE / os.environ.get("PMCTF_FIXTURE", "fixture")
OUT = pathlib.Path(os.environ.get("PMCTF_OUT", "/tmp/pm-ctf/out"))
FRAMES = FIXTURE / "frames.jsonl.gz"
CTF_SOURCE = LANE / "cases" / "cd_pm_ctf" / "prepared.sol"
STANDIN_SOURCE = HERE / "standins" / "CollateralStandIn.sol"

CTF = "0x4d97dcd97ec945f40cf65f87097ace5ea0476045"
CTF_APP = 9001                      # the oracle's own app id: the CTF is the app under evaluation
COLLATERAL_BASE = 9002              # stand-ins, in mainnet address order
P = 21888242871839275222246405745257275088696311157297823662689037894645226208583

SEL = lambda s: keccak(text=s)[:4].hex()
SPLIT = SEL("splitPosition(address,bytes32,bytes32,uint256[],uint256)")
MERGE = SEL("mergePositions(address,bytes32,bytes32,uint256[],uint256)")
REDEEM = SEL("redeemPositions(address,bytes32,bytes32,uint256[])")
PREPARE = SEL("prepareCondition(address,bytes32,uint256)")
REPORT = SEL("reportPayouts(bytes32,uint256[])")
TRANSFER_FROM = SEL("transferFrom(address,address,uint256)")
TRANSFER = SEL("transfer(address,uint256)")
NAMES = {SEL(s): s.split("(")[0] for s in (
    "splitPosition(address,bytes32,bytes32,uint256[],uint256)",
    "mergePositions(address,bytes32,bytes32,uint256[],uint256)",
    "redeemPositions(address,bytes32,bytes32,uint256[])",
    "prepareCondition(address,bytes32,uint256)", "reportPayouts(bytes32,uint256[])",
    "safeTransferFrom(address,address,uint256,uint256,bytes)",
    "safeBatchTransferFrom(address,address,uint256[],uint256[],bytes)",
    "setApprovalForAll(address,bool)", "balanceOf(address,uint256)", "balanceOfBatch(address[],uint256[])",
    "isApprovedForAll(address,address)", "payoutNumerators(bytes32,uint256)", "payoutDenominator(bytes32)",
    "getOutcomeSlotCount(bytes32)", "getConditionId(address,bytes32,uint256)",
    "getCollectionId(bytes32,bytes32,uint256)", "getPositionId(address,bytes32)", "supportsInterface(bytes4)")}


def sender_account(address: str) -> str:
    """the 32-byte AVM account (hex) whose EVM-ABI msg.sender is `address`"""
    a = bytes.fromhex(address.lower()[2:])
    return (hashlib.sha256(b"pmctf-replay:" + a).digest()[:12] + a).hex()


def load_frames(limit: int | None = None) -> list[dict]:
    out = []
    with gzip.open(FRAMES, "rt") as f:
        for i, line in enumerate(f):
            if limit is not None and i >= limit:
                break
            fr = json.loads(line)
            fr["i"] = i
            out.append(fr)
    return out


def committed(fr: dict) -> bool:
    """mainnet kept this frame's effects: a CALL that did not fail and that no reverting frame above undid"""
    return fr["type"] == "CALL" and not fr["error"] and not fr["undone"]


# -- the CTF's identifiers (CTHelpers, the 0.5.10 version deployed on Polygon) -------------------------------------
def _sqrt(yy: int) -> int:
    # CTHelpers.sqrt's addition chain computes yy^((P+1)/4) (P = 3 mod 4)
    return pow(yy, (P + 1) // 4, P)


def _ec_add(p1, p2):
    if p1 is None:
        return p2
    if p2 is None:
        return p1
    (x1, y1), (x2, y2) = p1, p2
    if x1 == x2 and (y1 + y2) % P == 0:
        return None
    if p1 == p2:
        lam = 3 * x1 * x1 * pow(2 * y1, P - 2, P) % P
    else:
        lam = (y2 - y1) * pow(x2 - x1, P - 2, P) % P
    x3 = (lam * lam - x1 - x2) % P
    return x3, (lam * (x1 - x3) - y1) % P


def collection_id(parent: bytes, condition: bytes, index_set: int) -> bytes:
    """CTHelpers.getCollectionId"""
    x1 = int.from_bytes(keccak(condition + index_set.to_bytes(32, "big")), "big")
    odd = x1 >> 255 != 0
    while True:
        x1 = (x1 + 1) % P
        yy = (x1 * x1 % P * x1 + 3) % P
        y1 = _sqrt(yy)
        if y1 * y1 % P == yy:
            break
    if (odd and y1 % 2 == 0) or (not odd and y1 % 2 == 1):
        y1 = P - y1
    x2 = int.from_bytes(parent, "big")
    if x2:
        odd = x2 >> 254 != 0
        x2 &= (1 << 254) - 1
        yy = (x2 * x2 % P * x2 + 3) % P
        y2 = _sqrt(yy)
        if (odd and y2 % 2 == 0) or (not odd and y2 % 2 == 1):
            y2 = P - y2
        if y2 * y2 % P != yy:
            return b""                       # the CTF reverts: invalid parent collection ID
        s = _ec_add((x1, y1), (x2, y2))
        x1, y1 = s if s is not None else (0, 0)
    if y1 % 2 == 1:
        x1 ^= 1 << 254
    return x1.to_bytes(32, "big")


def position_id(collateral20: bytes, collection: bytes) -> bytes:
    return keccak(collateral20 + collection)


def _words(data: bytes):
    return [data[k:k + 32] for k in range(4, len(data) - 31, 32)]


def _decode_position_args(sel: str, data: bytes):
    """(collateral, parent, condition, index sets, union-is-partial) of a split / merge / redeem, or None"""
    from eth_abi import decode
    try:
        if sel in (SPLIT, MERGE):
            c, parent, cond, sets, _amount = decode(["address", "bytes32", "bytes32", "uint256[]", "uint256"], data[4:])
        elif sel == REDEEM:
            c, parent, cond, sets = decode(["address", "bytes32", "bytes32", "uint256[]"], data[4:])
        else:
            return None
    except Exception:
        return None
    return c.lower(), parent, cond, list(sets)


class AddressMap:
    """the replay identities: CTF and collateral stand-ins (app ids), and the position id translation"""

    def __init__(self, frames: list[dict]):
        collaterals = set()
        for fr in frames:
            data = bytes.fromhex(fr["input"][2:])
            got = _decode_position_args(fr["input"][2:10], data)
            if got:
                collaterals.add(got[0])
            for s in fr["subcalls"]:
                if s["input"][2:10] in (TRANSFER_FROM, TRANSFER):
                    collaterals.add(s["to"])
        self.collaterals = {c: COLLATERAL_BASE + k for k, c in enumerate(sorted(collaterals))}
        self.ident = {bytes.fromhex(CTF[2:]): app_identity(CTF_APP)}
        self.ident.update({bytes.fromhex(c[2:]): app_identity(app) for c, app in self.collaterals.items()})
        self.back = {v: k for k, v in self.ident.items()}
        # outcome slot counts: the full index set of a condition (a partial union's own position)
        slots = {}
        for fr in frames:
            if fr["input"][2:10] == PREPARE and len(fr["input"]) >= 2 + 8 + 192:
                d = bytes.fromhex(fr["input"][2:])
                oracle, q, n = d[4 + 12:36], d[36:68], int.from_bytes(d[68:100], "big")
                slots[keccak(oracle + q + n.to_bytes(32, "big"))] = n
        self.ids: dict[bytes, bytes] = {}         # mainnet position id -> replay position id
        self.collections = 0
        seen = set()
        for fr in frames:
            data = bytes.fromhex(fr["input"][2:])
            got = _decode_position_args(fr["input"][2:10], data)
            if not got:
                continue
            c, parent, cond, sets = got
            if c not in self.collaterals:
                continue
            sets = [s for s in sets if 0 < s < 1 << 256]
            full = (1 << slots[cond]) - 1 if cond in slots else None
            union = 0
            for s in sets:
                union |= s
            wanted = set(sets)
            if union and full is not None and union != full:
                wanted.add(union)
            for s in wanted:
                key = (c, parent, cond, s)
                if key in seen:
                    continue
                seen.add(key)
                col = collection_id(parent, cond, s)
                if col:
                    self.add_collection(c, col)
            if parent != bytes(32):
                self.add_collection(c, parent)

    def add_collection(self, collateral: str, col: bytes):
        hist = position_id(bytes.fromhex(collateral[2:]), col)
        if hist not in self.ids:
            self.ids[hist] = position_id(self.identity(collateral), col)
            self.collections += 1

    def identity(self, address: str) -> bytes:
        a = bytes.fromhex(address.lower()[2:])
        return self.ident.get(a, a)

    def rewrite(self, data: bytes) -> bytes:
        """mainnet -> replay calldata: position ids, the CTF's and the collaterals' address words (word-aligned)"""
        out = bytearray(data)
        for k in range(4, len(out) - 31, 32):
            w = bytes(out[k:k + 32])
            r = self.ids.get(w)
            if r is not None:
                out[k:k + 32] = r
            elif w[:12] == bytes(12) and w[12:] in self.ident:
                out[k:k + 32] = bytes(12) + self.ident[w[12:]]
        return bytes(out)

    def rewrite_hex(self, h: str) -> str:
        """mainnet -> replay for log data / topics (32-byte words at any 32-byte boundary)"""
        b = bytes.fromhex(h)
        return self.rewrite(bytes(4) + b)[4:].hex()


def replay_input(fr: dict, amap: AddressMap) -> bytes:
    return amap.rewrite(bytes.fromhex(fr["input"][2:]))


def kind(fr: dict) -> str:
    return NAMES.get(fr["input"][2:10], fr["input"][:10])


# -- final-state probes (read-only, after the last frame, identical calldata on both legs) -------------------------
TRANSFER_SINGLE = keccak(text="TransferSingle(address,address,address,uint256,uint256)").hex()
TRANSFER_BATCH = keccak(text="TransferBatch(address,address,address,uint256[],uint256[])").hex()
CONDITION_PREPARATION = keccak(text="ConditionPreparation(bytes32,address,bytes32,uint256)").hex()


def probes(frames: list[dict], amap: AddressMap, cap: int = 4000) -> list[tuple[str, bytes, bytes]]:
    """(label, target identity, calldata): the CTF balance of every (holder, position) a mainnet CTF transfer log
    of a committed frame named, every condition's payout denominator and slot count (the stand-ins' balances are
    compared through their Transfer events, frame by frame)"""
    from eth_abi import decode, encode
    pairs, conds = {}, {}
    for fr in frames:
        if not committed(fr):
            continue
        for addr, topics, data in fr["logs"]:
            t0 = topics[0][2:] if topics else ""
            if addr == CTF and t0 in (TRANSFER_SINGLE, TRANSFER_BATCH):
                frm, to = ("0x" + topics[2][-40:]), ("0x" + topics[3][-40:])
                raw = bytes.fromhex(data)
                ids = decode(["uint256[]", "uint256[]"], raw)[0] if t0 == TRANSFER_BATCH else [decode(["uint256", "uint256"], raw)[0]]
                for h in (frm, to):
                    if int(h, 16):
                        for i in ids:
                            pairs.setdefault((h, i), None)
            elif addr == CTF and t0 == CONDITION_PREPARATION:
                conds.setdefault(topics[1], None)
    out = []
    ctf = app_identity(CTF_APP)
    for (h, i), _ in list(pairs.items())[:cap]:
        data = bytes.fromhex(SEL("balanceOf(address,uint256)")) + encode(["address", "uint256"], [h, i])
        out.append((f"balanceOf({h},{i:#x})", ctf, amap.rewrite(data)))
    for c in conds:
        cid = bytes.fromhex(c[2:])
        out.append((f"payoutDenominator({c})", ctf, bytes.fromhex(SEL("payoutDenominator(bytes32)")) + cid))
        out.append((f"getOutcomeSlotCount({c})", ctf, bytes.fromhex(SEL("getOutcomeSlotCount(bytes32)")) + cid))
    return out
