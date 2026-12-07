"""common.py : what both legs of the Uniswap V2 oracle replay share (from the chainwide-diff branch's
uniswap-v2-chaindiff/replay_common.py, which documents the translation; here every input comes from fixture/,
cut by make_slice.py, and the address map is fixed rather than written by a LocalNet deploy).

One address space on both legs: every mainnet address a root touches is mapped to its replay identity. The system
contracts, the stand-in tokens and the integrators' ReplayRouters are AVM apps: identity = 12 zero bytes ++ the app
id (the EVM leg deploys the same bytecode at those addresses). An EOA is a deterministic Algorand key: identity = the
last 20 bytes of its public key (puya-sol's EVM ABI msg.sender of an account). Pairs are created by the factory
during the replay, so their identities differ between the legs (an EVM CREATE address, an AVM app id): each leg
learns its own (PairCreated), translates calldata with them, and records them (out/pairs_<leg>.json) so the diff
reads both legs' pair identities as the mainnet pair.

Native ETH: the replay runs ERC20 only (WETH9 is a stand-in token). A router's ETH function becomes its token
function with WETH9 in the ETH's place (the ETH amount, msg.value, as the WETH9 amount in or the maximum in): the
sender pays WETH9 instead of ETH, the recipient gets WETH9 instead of ETH (ETH_TO_TOKEN).

Permits: a pair's permit signature is the mainnet owner's over the mainnet pair and chain, which no replay identity
can produce. A router's ...WithPermit becomes the call without the permit, preceded by the owner's own
pair.approve(router, approveMax ? max : liquidity) (only for a root that succeeded on mainnet: a reverted root's
permit never took effect); a direct pair.permit(owner, spender, value, ...) becomes the owner's approve(spender, value).

Address map (both legs): stand-in tokens TOKEN_BASE + rank in mainnet address order, the factory and routers at
FACTORY_APP / ROUTER01_APP / ROUTER02_APP, ReplayRouters ROUTER_BASE + rank; pairs are created during the replay
(the oracle numbers them from PAIR_COUNTER). An EOA is a 32-byte account derived from its mainnet address
(eoa_seed): the oracle checks no signatures.
"""
from __future__ import annotations

import gzip
import hashlib
import json
import os
import pathlib
import sys

from eth_abi import decode, encode
from eth_utils import keccak

HERE = pathlib.Path(__file__).resolve().parent
sys.path.append(str(HERE.parent))
from lanes import app_identity  # noqa: E402,F401  (C.app_identity)
FIXTURE = HERE / os.environ.get("UNI_FIXTURE", "fixture")
OUT = pathlib.Path(os.environ.get("UNI_OUT", HERE / "out"))
ROOTS = FIXTURE / "roots.jsonl.gz"
SUMMARY = FIXTURE / "summary.json"
# contract roots run through their integrator's ReplayRouter (delegatable, re-entry frames): off until the oracle
# lane deploys ReplayRouters; both legs then skip them alike
CONTRACT_ROOTS = os.environ.get("UNI_CONTRACT_ROOTS") == "1"
TOKEN_BASE, ROUTER_BASE, PAIR_COUNTER = 20_000, 30_000, 100_000
FACTORY_APP, ROUTER01_APP, ROUTER02_APP = 19_000, 19_001, 19_002

FACTORY = "0x5c69bee701ef814a2b6a3edd4b1652cb9cc5aa6f"
ROUTER01 = "0xf164fc0ec4e93095b804a4795bbe1e041497b92a"
ROUTER02 = "0x7a250d5630b4cf539739df2c5dacb4c659f2488d"
ROUTERS = (ROUTER01, ROUTER02)
WETH9 = "0xc02aaa39b223fe8d0a0e5c4f27ead9083c756cc2"
FEE_TO_SETTER = "0xc0a4272bb5df52134178df25d77561cfb17ce407"     # the factory's constructor argument
SYSTEM = {FACTORY: "UniswapV2Factory", ROUTER01: "UniswapV2Router01", ROUTER02: "UniswapV2Router02"}
PAIRS = {p["pair"]: p for p in json.loads((FIXTURE / "pairs.json").read_text())}
PAIR_BY_TOKENS = {(p["token0"], p["token1"]): a for a, p in PAIRS.items()}
# pairs whose token is itself a pair (an LP token): the replay pair's identity is created later than every stand-in,
# so the token order of such a pair can differ from mainnet's (amount0/amount1 swapped): not replayed
LP_PAIRS = {a for a, p in PAIRS.items() if p["token0"] in PAIRS or p["token1"] in PAIRS}
PAIR_TOKENS = {t for p in PAIRS.values() for t in (p["token0"], p["token1"])}

SEL = lambda s: keccak(text=s)[:4]
RUN = "run((int256,address,bytes)[],uint256)"
PAIR_CREATED = keccak(text="PairCreated(address,address,address,uint256)")
MAX = 2 ** 256 - 1


VIEW_SELECTORS = set(json.loads((FIXTURE / "view_selectors.json").read_text()))
_BLOCK_TS = {int(k): v for k, v in json.loads((FIXTURE / "block_ts.json").read_text()).items()}


def block_ts(block: int) -> int:
    """a root's block's mainnet timestamp (a block missing from the fixture is an error, never approximated)"""
    return _BLOCK_TS[int(block)]


def stand_in_tokens(summary) -> list:
    """the tokens deployed as stand-ins, in mainnet address order (app ids then sort like the addresses: every
    pair keeps its token order): both tokens of every pair, WETH9, not the LP tokens (pairs)"""
    return sorted((set(summary["tokens"]) | {WETH9}) - set(PAIRS))


def replay_routers(summary) -> list:
    """the integrators that get a ReplayRouter: every contract that called the system, except a token (a token
    calling a router from inside its own transfer: the stand-in has no such hook; its roots are not replayed)"""
    toks = set(summary["tokens"]) | {WETH9}
    return [x for x in summary["integrators"] if x not in toks and x not in SYSTEM]


def eoa_seed(address: str) -> bytes:
    """the 32-byte ed25519 seed of an EOA's replay key"""
    return hashlib.sha256(b"uniswap-v2-replay:" + bytes.fromhex(address.lower()[2:])).digest()


def eoa_key(address: str):
    """(None, 32-byte account hex, 20-byte identity) of an EOA's replay account. The oracle verifies no signatures, so
    the account needs no key pair: it is 12 zero bytes ++ the identity (the last 20 bytes of the replay seed), an exact
    160-bit identity that puya-sol's EVM profile takes as msg.sender itself."""
    identity = eoa_seed(address.lower())[-20:]
    return None, (bytes(12) + identity).hex(), identity


def address_map(summary: dict) -> dict:
    """the fixed app ids of the deployed contracts, and the EOAs"""
    apps = {t: TOKEN_BASE + k for k, t in enumerate(stand_in_tokens(summary))}
    apps.update({FACTORY: FACTORY_APP, ROUTER01: ROUTER01_APP, ROUTER02: ROUTER02_APP})
    apps.update({x: ROUTER_BASE + k for k, x in enumerate(replay_routers(summary))})
    return {"apps": apps, "eoas": summary["eoas"]}


class AddressMap:
    def __init__(self, leg: str, data: dict | None = None):
        data = data or address_map(json.loads(SUMMARY.read_text()))
        self.leg = leg
        self.apps = {k.lower(): v for k, v in data["apps"].items()}
        self.eoas = [e.lower() for e in data["eoas"]]
        self._id = {bytes.fromhex(a[2:]): app_identity(i) for a, i in self.apps.items()}
        self._eoa_ids = {bytes.fromhex(e[2:]): eoa_key(e)[2] for e in self.eoas}
        self._id.update(self._eoa_ids)
        self._back = {v: "0x" + k.hex() for k, v in self._id.items()}
        self.pairs_path = OUT / f"pairs_{leg}.json"
        self.pairs = json.loads(self.pairs_path.read_text()) if self.pairs_path.exists() else {}   # mainnet -> identity hex
        for m, ident in self.pairs.items():
            self._add_pair(m, bytes.fromhex(ident[2:]))

    def _add_pair(self, mainnet: str, ident: bytes):
        self._id[bytes.fromhex(mainnet[2:])] = ident
        self._back[ident] = mainnet

    def identity(self, address: str) -> bytes:
        """the replay identity of a mainnet address (itself when the replay does not map it)"""
        a = bytes.fromhex(address.lower()[2:])
        return self._id.get(a, a)

    def mainnet(self, ident: bytes) -> str:
        return self._back.get(bytes(ident), "0x" + bytes(ident).hex())

    def learn_pair(self, token0_id: bytes, token1_id: bytes, pair_id: bytes):
        """a pair this leg's factory created (PairCreated): its mainnet pair by (token0, token1)"""
        m = PAIR_BY_TOKENS.get((self.mainnet(token0_id), self.mainnet(token1_id)))
        if m is None:
            return None
        self.pairs[m] = "0x" + bytes(pair_id).hex()
        self._add_pair(m, bytes(pair_id))
        return m

    def save_pairs(self):
        self.pairs_path.write_text(json.dumps(self.pairs, indent=0))

    def rewrite(self, data: bytes) -> bytes:
        """every address word (12 zero bytes ++ a mapped address) gets its identity, at any offset"""
        out = bytearray(data)
        zero = bytes(12)
        p = out.find(zero)
        while 0 <= p <= len(out) - 32:
            r = self._id.get(bytes(out[p + 12:p + 32]))
            if r is not None and out[p:p + 12] == zero:
                out[p + 12:p + 32] = r
                p = out.find(zero, p + 32)
            else:
                p = out.find(zero, p + 1)
        return bytes(out)

    def normalize_hex(self, h: str) -> str:
        """this leg's pair identities in hex data -> the mainnet pair addresses (results compare across legs)"""
        for m, ident in self.pairs.items():
            h = h.replace(ident[2:], m[2:])
        return h


# -- the whole call tree: rolled-back roots, token transfers into pairs ----------------------------------------------
_TREES = None


def trees():
    global _TREES
    if _TREES is None:
        p = FIXTURE / "trees.jsonl"
        _TREES = {x["tx"]: x for x in map(json.loads, open(p))} if p.exists() else {}
    return _TREES


def _under(path, prefixes):
    return any(path[:len(e)] == e for e in prefixes)


def rolled_back(r) -> bool:
    """a committed census root undone by an errored frame above it"""
    t = trees().get(r["tx"])
    return bool(t) and _under(r["root"]["traceAddress"] or [], t["err"])


def attach_transfers(rs: list):
    """the token transfers into pairs an integrator made in a transaction (fetch_trees.py), attached to its roots:
    inside a root (a flash-swap callback's repayment) as actions under the nearest enclosing call; outside every root
    (paying a pair before its swap / mint) as `pre` of the next root, or `post` of the last one. Not attached:
    transfers made by a system contract (a router's transferFrom, a pair's swap output: the replay makes them
    itself); a transfer inside another transfer (a token proxy forwarding to its implementation: the outer one's);
    a transfer undone by a frame above it (it did not happen); a transfer of an LP token (a census frame already) or
    of a token no pair holds (no stand-in); inside a root, a transfer another contract made (a token's own fee hook
    inside a router's transferFrom: the stand-in has no hook)."""
    t = trees().get(rs[0]["tx"]) if rs else None
    if not t or not t["xfers"]:
        return
    sysaddr = set(SYSTEM) | set(PAIRS)
    xs = [x for x in t["xfers"] if x["from"] not in sysaddr and not _under(x["ta"], t["err"])
          and x["to"] in PAIR_TOKENS and x["to"] not in PAIRS]
    paths = [x["ta"] for x in xs]
    xs = [x for x in xs if not any(len(q) < len(x["ta"]) and x["ta"][:len(q)] == q for q in paths)]
    order = sorted(rs, key=lambda r: r["root"]["traceAddress"] or [])
    for r in order:
        r.setdefault("pre", []); r.setdefault("post", [])
    for x in sorted(xs, key=lambda x: x["ta"]):
        a = {"to": x["to"], "input": x["input"], "ta": x["ta"], "xfer": True}
        inside = next((r for r in order if _under(x["ta"], [r["root"]["traceAddress"] or []])), None)
        if inside is not None:
            if x["from"] != inside["root"]["from"].lower():
                continue
            p = tuple(inside["root"]["traceAddress"] or [])
            idx = {p: 0}
            for k, y in enumerate(inside["actions"], start=1):
                idx[tuple(y["ta"])] = k
            q = tuple(x["ta"])
            a["parent"] = idx[max((k for k in idx if len(k) < len(q) and q[:len(k)] == k), key=len)]
            inside["actions"].append(a)
            inside["actions"].sort(key=lambda y: y["ta"])
            # parents are indices into the action list: renumber after the insertion
            _renumber(inside)
            continue
        nxt = next((r for r in order if (r["root"]["traceAddress"] or []) > x["ta"]), None)
        (nxt["pre"] if nxt is not None else order[-1]["post"]).append(a)


def _renumber(r):
    p = tuple(r["root"]["traceAddress"] or [])
    idx = {p: 0}
    for k, y in enumerate(r["actions"], start=1):
        idx[tuple(y["ta"])] = k
    for y in r["actions"]:
        q = tuple(y["ta"])
        y["parent"] = idx[max((k for k in idx if len(k) < len(q) and q[:len(k)] == k), key=len)]


def load_roots(limit=None):
    """the roots in mainnet order, with the transfers into pairs attached; a contract's root undone by a reverting
    frame above it counts as mainnet-reverted (evaluated, never committed)"""
    def emit(buf):
        attach_transfers(buf)
        for r in buf:
            if r["who"] == "contract" and not r["root"].get("error") and rolled_back(r):
                r["root"]["error"] = "rolled back by a reverting frame above it"
        return buf
    with gzip.open(ROOTS, "rt") as f:
        buf, i = [], 0
        for line in f:
            r = json.loads(line)
            if buf and r["tx"] != buf[0]["tx"]:
                for x in emit(buf):
                    yield i, x
                    i += 1
                    if limit is not None and i >= limit:
                        return
                buf = []
            buf.append(r)
        for x in emit(buf):
            if limit is not None and i >= limit:
                return
            yield i, x
            i += 1


# -- native ETH -> WETH9, permits ----------------------------------------------------------------------------------
def _f(sig):
    name, args = sig.split("(", 1)
    return SEL(sig), [a for a in args[:-1].split(",") if a]


_P = "address[]"
ETH_TO_TOKEN = {}   # selector -> (token selector, token arg types, f(args, value) -> token args)


def _add(eth_sig, tok_sig, conv):
    s, types = _f(eth_sig)
    ts, ttypes = _f(tok_sig)
    ETH_TO_TOKEN[s] = (types, ts, ttypes, conv)


_add(f"swapExactETHForTokens(uint256,{_P},address,uint256)", f"swapExactTokensForTokens(uint256,uint256,{_P},address,uint256)",
     lambda a, v: [v] + a)
_add(f"swapETHForExactTokens(uint256,{_P},address,uint256)", f"swapTokensForExactTokens(uint256,uint256,{_P},address,uint256)",
     lambda a, v: [a[0], v] + a[1:])
_add(f"swapExactTokensForETH(uint256,uint256,{_P},address,uint256)", f"swapExactTokensForTokens(uint256,uint256,{_P},address,uint256)",
     lambda a, v: a)
_add(f"swapTokensForExactETH(uint256,uint256,{_P},address,uint256)", f"swapTokensForExactTokens(uint256,uint256,{_P},address,uint256)",
     lambda a, v: a)
_add("addLiquidityETH(address,uint256,uint256,uint256,address,uint256)",
     "addLiquidity(address,address,uint256,uint256,uint256,uint256,address,uint256)",
     lambda a, v: [a[0], WETH9, a[1], v, a[2], a[3], a[4], a[5]])
_add("removeLiquidityETH(address,uint256,uint256,uint256,address,uint256)",
     "removeLiquidity(address,address,uint256,uint256,uint256,address,uint256)",
     lambda a, v: [a[0], WETH9] + a[1:])
_add("removeLiquidityETHSupportingFeeOnTransferTokens(address,uint256,uint256,uint256,address,uint256)",
     "removeLiquidity(address,address,uint256,uint256,uint256,address,uint256)",
     lambda a, v: [a[0], WETH9] + a[1:])
_add(f"swapExactETHForTokensSupportingFeeOnTransferTokens(uint256,{_P},address,uint256)",
     f"swapExactTokensForTokensSupportingFeeOnTransferTokens(uint256,uint256,{_P},address,uint256)",
     lambda a, v: [v] + a)
_add(f"swapExactTokensForETHSupportingFeeOnTransferTokens(uint256,uint256,{_P},address,uint256)",
     f"swapExactTokensForTokensSupportingFeeOnTransferTokens(uint256,uint256,{_P},address,uint256)",
     lambda a, v: a)
# ...WithPermit: (args without the permit, the pair's two tokens, liquidity, approveMax)
PERMITS = {}


def _addp(sig, tok_sig, conv, tokens):
    s, types = _f(sig)
    ts, ttypes = _f(tok_sig)
    PERMITS[s] = (types, ts, ttypes, conv, tokens)


_REM = "removeLiquidity(address,address,uint256,uint256,uint256,address,uint256)"
_addp("removeLiquidityWithPermit(address,address,uint256,uint256,uint256,address,uint256,bool,uint8,bytes32,bytes32)",
      _REM, lambda a: a[:7], lambda a: (a[0], a[1], a[2], a[7]))
_addp("removeLiquidityETHWithPermit(address,uint256,uint256,uint256,address,uint256,bool,uint8,bytes32,bytes32)",
      _REM, lambda a: [a[0], WETH9] + a[1:6], lambda a: (a[0], WETH9, a[1], a[6]))
_addp("removeLiquidityETHWithPermitSupportingFeeOnTransferTokens(address,uint256,uint256,uint256,address,uint256,bool,uint8,bytes32,bytes32)",
      _REM, lambda a: [a[0], WETH9] + a[1:6], lambda a: (a[0], WETH9, a[1], a[6]))
PAIR_PERMIT = SEL("permit(address,address,uint256,uint256,uint8,bytes32,bytes32)")
APPROVE = SEL("approve(address,uint256)")


def _norm(v):
    return v.lower() if isinstance(v, str) else [x.lower() for x in v] if isinstance(v, (list, tuple)) and v and isinstance(v[0], str) else list(v) if isinstance(v, tuple) else v


def router_call(data: bytes, value: int):
    """a router call's replay form: (calldata, [(pair, approve calldata)] the owner approves first). ETH functions
    become token functions; ...WithPermit loses the permit (the approval goes first)."""
    sel = data[:4]
    if sel in ETH_TO_TOKEN:
        types, ts, ttypes, conv = ETH_TO_TOKEN[sel]
        a = [_norm(x) for x in decode(types, data[4:])]
        return ts + encode(ttypes, conv(a, value)), []
    if sel in PERMITS:
        types, ts, ttypes, conv, tokens = PERMITS[sel]
        a = [_norm(x) for x in decode(types, data[4:])]
        ta_, tb, liq, amax = tokens(a)
        pair = PAIR_BY_TOKENS.get((min(ta_, tb), max(ta_, tb)))
        return ts + encode(ttypes, conv(a)), [(pair, (MAX if amax else liq))]
    return data, []


class Skip(Exception):
    """a root the replay cannot make on either leg"""


def _pairs_named(r):
    """the mainnet pairs a root's own calls target (root, actions, transfers)"""
    ts = [r["root"]["to"].lower()] + [a["to"] for a in r["actions"] if not a.get("error")]
    for a in r.get("pre", []) + r.get("post", []) + [a for a in r["actions"] if a.get("xfer")]:
        d = a["input"][2:]
        ts.append("0x" + (d[8 + 24:8 + 64] if d[:8] == "a9059cbb" else d[8 + 64 + 24:8 + 128]))
    return [t for t in dict.fromkeys(ts) if t in PAIRS]


def translate(r: dict, amap: AddressMap):
    """a root -> (pre, main, post). main = (sender kind "eoa"/"router", sender mainnet address, target identity, calldata,
    note); pre = setup calls in the same form, committed before main (an EOA's approval replacing a permit, or
    the transfers into pairs before a contract's root that reverted on mainnet); post = committed after main (the
    transfers into pairs after such a root, when it was the transaction's last). An EOA's root is its own call; a
    contract's root, the transfers into pairs around it and the calls it made inside its callbacks go through its
    ReplayRouter's run."""
    if r["who"] == "contract" and not CONTRACT_ROOTS:
        raise Skip("a contract sender (its ReplayRouter does not run in the oracle lane yet)")
    x = r["root"]
    sender, to = x["from"].lower(), x["to"].lower()
    data = bytes.fromhex((x["input"] or "0x")[2:])
    value = int(x.get("value") or "0x0", 16)
    for p in _pairs_named(r):
        if p in LP_PAIRS:
            raise Skip("a pair of an LP token (token order not kept)")
        if p not in amap.pairs:
            # a pair created by a mainnet transaction that reverted (or never by this replay): calling an address
            # without code succeeds on the EVM, fails on the AVM; nothing to compare
            raise Skip("a pair the replay never created")
    ok = not x.get("error")
    pre, approvals = [], []
    if to in ROUTERS:
        data, approvals = router_call(data, value)
    elif to in PAIRS and data[:4] == PAIR_PERMIT:
        owner, spender, val = decode(["address", "address", "uint256"], data[4:100])
        return [], ("eoa", owner.lower(), amap.identity(to), amap.rewrite(APPROVE + encode(["address", "uint256"], [spender, val])),
                    "permit -> the owner's approve"), []
    note = "permit -> approve first" if approvals else ("ETH -> WETH9" if data[:4] != bytes.fromhex(x["input"][2:10]) else None)
    if r["who"] == "eoa":
        for pair, amount in approvals:
            if ok and pair in amap.pairs:
                pre.append(("eoa", sender, amap.identity(pair),
                            amap.rewrite(APPROVE + encode(["address", "uint256"], [to, amount])), "permit's approval"))
        return pre, ("eoa", sender, amap.identity(to), amap.rewrite(data), note), []
    # a contract's root: its ReplayRouter's run. Calls: (parent, target, calldata), parent -1 = top level
    head = [(-1, a["to"], bytes.fromhex(a["input"][2:])) for a in r.get("pre", [])]
    if not ok and head:
        # mainnet: the transfers before it took effect, the root did not: they are committed on their own
        pre.append(("router", sender, amap.identity(sender), _run(head, 0, amap), "transfers into pairs before it"))
        head = []
    if ok:
        head += [(-1, pair, APPROVE + encode(["address", "uint256"], [to, amount])) for pair, amount in approvals
                 if pair in amap.pairs]
    calls = list(head)
    main = len(calls)
    calls.append((-1, to, data))
    keep = {0: main}
    for k, a in enumerate(r["actions"], start=1):
        if a.get("error") or a["parent"] not in keep:     # a reverted action was caught: it did nothing
            continue
        keep[k] = len(calls)
        d = bytes.fromhex(a["input"][2:])
        if a["to"] in ROUTERS:
            d, _ = router_call(d, int(a.get("value") or "0x0", 16))
        calls.append((keep[a["parent"]], a["to"], d))
    tail = [(-1, a["to"], bytes.fromhex(a["input"][2:])) for a in r.get("post", [])]
    if ok:
        calls += tail
    n_x = sum(1 for c in calls if c[2][:4].hex() in ("a9059cbb", "23b872dd") and c[1] not in PAIRS)
    note = ", ".join(filter(None, [note, f"{len(calls) - 1} other calls" if len(calls) > 1 else None,
                                   f"{n_x} transfers into pairs" if n_x else None]))
    main_call = ("router", sender, amap.identity(sender), _run(calls, main, amap), note or "through the integrator's router")
    post = [("router", sender, amap.identity(sender), _run(tail, 0, amap), "transfers into pairs after it")] \
        if not ok and tail else []
    return pre, main_call, post


def _run(calls, main, amap):
    out = [(p, amap.identity(t), amap.rewrite(d)) for p, t, d in calls]
    return SEL(RUN) + encode(["(int256,address,bytes)[]", "uint256"], [out, main])


PAIR_SWAP = SEL("swap(uint256,uint256,address,bytes)")


def shrink_swap_data(r: dict) -> dict | None:
    """the root with its pair.swap callback data (and that of any pair.swap action) cut to its first 32 bytes, or
    None when it has none over that. AVM enactment only (avm_leg.py): a pair passes the data to the callee untouched
    and tests only that it is not empty, the callee here is a ReplayRouter, which ignores it, and no event carries
    it; one AVM argument holds at most 4 KB."""
    def cut(inp):
        b = bytes.fromhex((inp or "0x")[2:])
        if b[:4] != PAIR_SWAP:
            return inp
        a0, a1, to, data = decode(["uint256", "uint256", "address", "bytes"], b[4:])
        if len(data) <= 32:
            return inp
        return "0x" + (PAIR_SWAP + encode(["uint256", "uint256", "address", "bytes"], [a0, a1, to, data[:32]])).hex()
    root = dict(r["root"], input=cut(r["root"]["input"]))
    actions = [dict(a, input=cut(a["input"])) for a in r["actions"]]
    if root["input"] == r["root"]["input"] and all(x["input"] == a["input"] for x, a in zip(actions, r["actions"])):
        return None
    return dict(r, root=root, actions=actions)
