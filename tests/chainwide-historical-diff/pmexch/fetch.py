#!/usr/bin/env python3
"""fetch.py : a window of Polymarket CTFExchange traffic (Polygon) with the pre-window state it read, from JSON-RPC.

  python3 fetch.py [--from-block B] [--blocks N] [--raw DIR] [--rpc URL] [--logs-rpc URL]       -> fixture/

Every transaction in [B, B+N) that made the CTFExchange (0x4bfb…982e) emit a log (eth_getLogs on --logs-rpc), traced
three ways on --rpc: callTracer withLog (the replay frames: every CALL / STATICCALL into the exchange at any depth,
with its sender, calldata, error, whether a reverting frame above undid it, its output and its subtree's logs),
prestateTracer (the value, before the transaction, of every storage slot it read or wrote) and prestateTracer in
diffMode (the slots it changed and their new values). Only three accounts' storage is kept: the exchange, the
ConditionalTokens (CTF) and the collateral (USDC.e) — the contracts both legs deploy.

The fixture's state (fixture/state.json.gz) is LOGICAL: every kept slot is attributed to its Solidity variable and
mapping keys (common.LAYOUTS) by recomputing solc's slot derivations over the words the transaction itself carried
(calldata, return data, log topics and data, call addresses), so a leg can re-derive the slot for its own address
space. A slot no candidate explains is kept raw and counted ("unattributed").

  seed   the value of every kept slot before its first touch in the window (= its pre-window value)
  drift  per transaction, the kept slots whose mainnet pre-value differs from what the window's own transactions
         left there: traffic outside the window (deposits, direct CTF operations, NegRisk trades, …) changed them;
         both legs re-seed them before that transaction
  post   per transaction, mainnet's new value of every kept slot it changed (the storage fidelity reference)

Raw RPC answers are cached under --raw (default /tmp/pm-exch/raw), so a rerun only fetches what is
missing.
"""
from __future__ import annotations

import argparse
import concurrent.futures
import gzip
import json
import os
import pathlib
import sys
import time
import urllib.request

HERE = pathlib.Path(__file__).resolve().parent
sys.path.insert(0, str(HERE))
import common as C  # noqa: E402

DEFAULT_RPC = "https://polygon.drpc.org"              # debug_traceTransaction
DEFAULT_LOGS_RPC = "https://gateway.tenderly.co/public/polygon"
LOG_WINDOW = 10_000


class Rpc:
    def __init__(self, url: str):
        self.url = url

    def __call__(self, method: str, params: list):
        body = json.dumps({"jsonrpc": "2.0", "id": 1, "method": method, "params": params}).encode()
        error = None
        for attempt in range(16):
            try:
                request = urllib.request.Request(self.url, data=body, headers={
                    "Content-Type": "application/json", "User-Agent": "chaindiff"})
                with urllib.request.urlopen(request, timeout=120) as response:
                    reply = json.loads(response.read())
                if "result" in reply:
                    return reply["result"]
                error = reply.get("error") or {}
            except Exception as exc:  # throttled or dropped: back off, same request
                error = {"message": str(exc)}
            time.sleep(min(60, 0.5 * 2 ** attempt))
        raise RuntimeError(f"{method} {str(params)[:200]}: {error}")


def cached(path: pathlib.Path, make):
    if path.exists():
        return json.loads(gzip.open(path, "rt").read())
    value = make()
    path.parent.mkdir(parents=True, exist_ok=True)
    tmp = path.with_suffix(".tmp")
    with gzip.open(tmp, "wt") as f:
        f.write(json.dumps(value))
    tmp.rename(path)
    return value


def scan_logs(rpc: Rpc, raw: pathlib.Path, lo: int, hi: int, window: int) -> list[tuple[int, int, str]]:
    """(block, txindex, hash) of every transaction in [lo, hi) with an exchange log, in chain order"""
    out = {}
    for b in range(lo, hi, window):
        e = min(b + window, hi) - 1
        logs = cached(raw / "logs" / f"{b}_{e}.json.gz",
                      lambda: rpc("eth_getLogs", [{"fromBlock": hex(b), "toBlock": hex(e), "address": C.EXCHANGE}]))
        for x in logs:
            out[x["transactionHash"]] = (int(x["blockNumber"], 16), int(x["transactionIndex"], 16))
    return sorted((blk, idx, h) for h, (blk, idx) in out.items())


def strip_code(prestate: dict) -> dict:
    """the cached prestate keeps balances, nonces and storage; code is re-fetched never (it is not replayed)"""
    def slim(accounts):
        return {a: {k: v for k, v in acc.items() if k != "code"} for a, acc in (accounts or {}).items()}
    if "pre" in prestate:
        return {"pre": slim(prestate.get("pre")), "post": slim(prestate.get("post"))}
    return slim(prestate)


def fetch_tx(rpc: Rpc, raw: pathlib.Path, tx_hash: str) -> dict:
    def make():
        txn = rpc("eth_getTransactionByHash", [tx_hash])
        receipt = rpc("eth_getTransactionReceipt", [tx_hash])
        block = rpc("eth_getBlockByNumber", [txn["blockNumber"], False])
        trace = rpc("debug_traceTransaction", [tx_hash, {"tracer": "callTracer", "tracerConfig": {"withLog": True}}])
        pre = rpc("debug_traceTransaction", [tx_hash, {"tracer": "prestateTracer"}])
        diff = rpc("debug_traceTransaction", [tx_hash, {"tracer": "prestateTracer", "tracerConfig": {"diffMode": True}}])
        return {"hash": tx_hash, "block": int(txn["blockNumber"], 16), "txindex": int(txn["transactionIndex"], 16),
                "ts": int(block["timestamp"], 16), "status": receipt["status"] == "0x1", "from": txn["from"].lower(),
                "trace": trace, "prestate": strip_code(pre), "diff": strip_code(diff)}
    return cached(raw / "tx" / f"{tx_hash}.json.gz", make)


def subtree_logs(node: dict) -> list:
    """a frame's subtree logs in emission order: [emitter, topics, data]"""
    out, calls, logs = [], node.get("calls") or [], node.get("logs") or []
    k = 0
    for log in logs:
        pos = log.get("position", 0)
        pos = int(pos, 16) if isinstance(pos, str) else int(pos or 0)
        while k < len(calls) and k < pos:
            if not calls[k].get("error"):
                out.extend(subtree_logs(calls[k]))
            k += 1
        out.append([log["address"].lower(), [t.lower() for t in log.get("topics") or []], (log.get("data") or "0x")[2:]])
    while k < len(calls):
        if not calls[k].get("error"):
            out.extend(subtree_logs(calls[k]))
        k += 1
    return out


def frames_of(rec: dict) -> tuple[list, list]:
    """the frames into the exchange (execution order), and the state-changing calls into the CTF or the collateral
    that no exchange frame contains (the transaction changed seeded state outside the replayed frames)"""
    out, outside = [], []
    kept = {C.CTF, C.USDC}

    def walk(node, undone, inside):
        kind = node.get("type")
        to = (node.get("to") or "").lower()
        err = node.get("error")
        here = inside
        if to == C.EXCHANGE and kind in ("CALL", "STATICCALL"):
            out.append({"tx": rec["hash"], "block": rec["block"], "txindex": rec["txindex"], "ts": rec["ts"],
                        "type": kind, "from": (node.get("from") or "").lower(), "input": node.get("input") or "0x",
                        "value": int(node.get("value") or "0x0", 16), "error": err, "undone": bool(undone),
                        "nested_in": inside, "output": node.get("output") or "0x",
                        "logs": [] if err else subtree_logs(node)})
            here = len(out) - 1
        elif inside is None and to in kept and kind in ("CALL", "DELEGATECALL", "CALLCODE") and not err and not undone:
            outside.append({"to": to, "from": (node.get("from") or "").lower(), "sel": (node.get("input") or "0x")[:10]})
        for c in node.get("calls") or []:
            walk(c, undone or bool(err), here)

    walk(rec["trace"], not rec["status"], None)
    return out, outside


def words_of(rec: dict) -> tuple[set, set]:
    """the transaction's candidate mapping keys: every 32-byte word it carried and every address it named"""
    words, addrs = set(), set()

    def add_hex(h):
        h = (h or "").removeprefix("0x")
        body = h[8:] if len(h) % 64 == 8 else h       # calldata: drop the selector
        for k in range(0, len(body) - 63, 64):
            words.add(bytes.fromhex(body[k:k + 64]))

    def walk(node):
        for key in ("from", "to"):
            if node.get(key):
                addrs.add(bytes.fromhex(node[key][2:].lower()))
        add_hex(node.get("input"))
        add_hex(node.get("output"))
        for log in node.get("logs") or []:
            addrs.add(bytes.fromhex(log["address"][2:].lower()))
            for t in log.get("topics") or []:
                words.add(bytes.fromhex(t[2:]))
            add_hex(log.get("data"))
        for c in node.get("calls") or []:
            walk(c)

    walk(rec["trace"])
    for w in list(words):
        if w[:12] == bytes(12) and any(w[12:]):
            addrs.add(w[12:])
    return words, addrs


def kept_storage(accounts: dict) -> dict:
    return {a: {s: v for s, v in (accounts.get(a) or {}).get("storage", {}).items()}
            for a in C.KEPT if a in accounts}


def main() -> int:
    ap = argparse.ArgumentParser(description=__doc__.split("\n\n")[0])
    ap.add_argument("--from-block", type=int, default=56_000_000)
    ap.add_argument("--blocks", type=int, default=10_000)
    ap.add_argument("--max-txns", type=int, default=10**9)
    ap.add_argument("--raw", type=pathlib.Path, default=pathlib.Path(os.environ.get("PMEXCH_RAW", "/tmp/pm-exch/raw")))
    ap.add_argument("--rpc", default=os.environ.get("POLYGON_RPC", DEFAULT_RPC))
    ap.add_argument("--logs-rpc", default=os.environ.get("POLYGON_LOGS_RPC", DEFAULT_LOGS_RPC))
    ap.add_argument("--log-window", type=int, default=LOG_WINDOW,
                    help="eth_getLogs block range (Tenderly answers 10,000; drpc's free tier 100)")
    ap.add_argument("--workers", type=int, default=4)
    a = ap.parse_args()
    a.raw.mkdir(parents=True, exist_ok=True)
    rpc = Rpc(a.rpc)
    txs = scan_logs(Rpc(a.logs_rpc), a.raw, a.from_block, a.from_block + a.blocks, a.log_window)[:a.max_txns]
    print(f"[pmexch] {len(txs)} transactions with an exchange log in [{a.from_block}, {a.from_block + a.blocks})", flush=True)

    # the factories' answers the exchange reads (common.prepare: constants of the replay port), at the window start
    at = hex(a.from_block - 1)
    consts = cached(a.raw / f"consts_{a.from_block}.json.gz", lambda: {
        "proxy_implementation": rpc("eth_call", [{"to": C.PROXY_FACTORY, "data": "0x" + C.SEL("getImplementation()")}, at]),
        "safe_master_copy": rpc("eth_call", [{"to": C.SAFE_FACTORY, "data": "0x" + C.SEL("masterCopy()")}, at]),
        "domain_separator": rpc("eth_call", [{"to": C.EXCHANGE, "data": "0x" + C.SEL("domainSeparator()")}, at]),
        "proxy_factory": rpc("eth_getStorageAt", [C.EXCHANGE, "0x6", at]),
        "safe_factory": rpc("eth_getStorageAt", [C.EXCHANGE, "0x7", at])})

    recs = []
    with concurrent.futures.ThreadPoolExecutor(a.workers) as pool:
        for n, rec in enumerate(pool.map(lambda t: fetch_tx(rpc, a.raw, t[2]), txs), 1):
            recs.append(rec)
            if n % 25 == 0 or n == len(txs):
                print(f"[pmexch] traced {n}/{len(txs)}", flush=True)

    attr = C.Attributor()
    frames, txinfo = [], []
    model: dict[str, dict[str, str]] = {acc: {} for acc in C.KEPT}     # mainnet's kept storage as the window knows it
    seed: dict[str, dict[str, str]] = {acc: {} for acc in C.KEPT}
    stats = {"slots_seeded": 0, "drift_slots": 0, "txns_with_drift": 0, "unattributed": 0}
    for t, rec in enumerate(recs):
        fs, outside = frames_of(rec)
        attr.begin(*words_of(rec))
        pre = kept_storage(rec["prestate"])
        dpre, dpost = kept_storage(rec["diff"].get("pre") or {}), kept_storage(rec["diff"].get("post") or {})
        drift = []
        for acc, slots in pre.items():
            for s, v in slots.items():
                attr.attribute(acc, s)
                if s not in model[acc]:
                    seed[acc][s] = v
                    model[acc][s] = v
                elif int(model[acc][s], 16) != int(v, 16):
                    drift.append([acc, s, v])
                    model[acc][s] = v
        post = []
        for acc in C.KEPT:
            changed = set(dpre.get(acc, {})) | set(dpost.get(acc, {}))
            for s in sorted(changed):
                attr.attribute(acc, s)
                v = dpost.get(acc, {}).get(s, "0x" + "00" * 32)
                post.append([acc, s, v])
                if rec["status"]:
                    model[acc][s] = v
        stats["drift_slots"] += len(drift)
        stats["txns_with_drift"] += bool(drift)
        base = len(frames)
        for f in fs:
            f["t"] = t
            if f["nested_in"] is not None:
                f["nested_in"] += base
        frames.extend(fs)
        txinfo.append({"t": t, "hash": rec["hash"], "block": rec["block"], "txindex": rec["txindex"], "ts": rec["ts"],
                       "status": rec["status"], "from": rec["from"], "frames": len(fs), "outside": outside,
                       "drift": drift, "post": post if rec["status"] else []})
    stats["slots_seeded"] = sum(len(v) for v in seed.values())
    stats["unattributed"] = sum(1 for v in attr.paths.values() if v is None)
    state = {"window": [a.from_block, a.from_block + a.blocks], "consts": consts, "seed": seed, "txns": txinfo,
             "paths": {f"{acc} {s}": p for (acc, s), p in sorted(attr.paths.items())}}
    C.FIXTURE.mkdir(parents=True, exist_ok=True)
    with gzip.open(C.FRAMES, "wt") as f:
        for fr in frames:
            f.write(json.dumps(fr, separators=(",", ":")) + "\n")
    with gzip.open(C.STATE, "wt") as f:
        f.write(json.dumps(state, separators=(",", ":")))
    by_sel = {}
    for fr in frames:
        k = f"{fr['type']} {C.kind(fr)}"
        by_sel[k] = by_sel.get(k, 0) + 1
    summary = {"exchange": C.EXCHANGE, "window": state["window"], "txns": len(recs), "frames": len(frames),
               "txns_reverted": sum(1 for r in recs if not r["status"]),
               "txns_touching_outside_frames": sum(1 for x in txinfo if x["outside"]),
               "by_selector": dict(sorted(by_sel.items(), key=lambda kv: -kv[1])), **stats,
               "unattributed_by_account": {acc: sum(1 for (a2, _), p in attr.paths.items() if a2 == acc and p is None)
                                           for acc in C.KEPT},
               "rpc": a.rpc, "logs_rpc": a.logs_rpc}
    (C.FIXTURE / "summary.json").write_text(json.dumps(summary, indent=1) + "\n")
    print(json.dumps(summary, indent=1))
    return 0


if __name__ == "__main__":
    sys.exit(main())
