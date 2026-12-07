#!/usr/bin/env python3
"""fetch.py : the ConditionalTokens (Polymarket, Polygon) call frames for the oracle replay, from JSON-RPC.

  python3 fetch.py [--to-block B] [--parents N] [--raw DIR] [--rpc URL] [--logs-rpc URL] [--window W]   -> fixture/

Every transaction that made the CTF emit a log, from its deployment on (eth_getLogs in --window-block windows on
--logs-rpc: Tenderly's public gateway answers 100,000-block ranges, drpc's free tier only 100), traced with geth's callTracer (withLog): each CALL or STATICCALL frame INTO the CTF, at any
depth, is one replay frame: its sender, calldata, value, its own error, whether a reverting frame above it undid it,
the CTF's own sub-calls (collateral transfers, ERC-1155 receiver callbacks) with their outputs, and the logs of its
subtree with their emitters. Mainnet transactions are the parents: a frame reached through an exchange, a market
maker or a proxy wallet is replayed as a call from that contract's address (common.py).

Raw RPC answers are cached under --raw (default /tmp/pm-ctf/raw), so a rerun only fetches what is
missing. The fixture keeps the frames (fixture/frames.jsonl.gz) and a summary (fixture/summary.json).

Coverage boundary: a transaction that made the CTF emit nothing (a reverted direct call, a reverted or log-free
view-only path) is not found by the log index.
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
FIXTURE = HERE / "fixture"
CTF = "0x4d97dcd97ec945f40cf65f87097ace5ea0476045"
DEPLOY_BLOCK = 4023686
DEFAULT_RPC = "https://polygon.drpc.org"              # debug_traceTransaction (callTracer)
DEFAULT_LOGS_RPC = "https://gateway.tenderly.co/public/polygon"


class Rpc:
    def __init__(self, url: str):
        self.url = url

    def __call__(self, method: str, params: list):
        body = json.dumps({"jsonrpc": "2.0", "id": 1, "method": method, "params": params}).encode()
        error = None
        for attempt in range(10):
            try:
                request = urllib.request.Request(self.url, data=body, headers={
                    "Content-Type": "application/json", "User-Agent": "chaindiff"})
                with urllib.request.urlopen(request, timeout=90) as response:
                    reply = json.loads(response.read())
                if "result" in reply:
                    return reply["result"]
                error = reply.get("error") or {}
            except Exception as exc:  # throttled or dropped: back off, same request
                error = {"message": str(exc)}
            time.sleep(min(30, 0.5 * 2 ** attempt))
        raise RuntimeError(f"{method} {str(params)[:200]}: {error}")


def scan_logs(rpc: Rpc, raw: pathlib.Path, to_block: int, parents: int, workers: int, window: int) -> dict:
    """{tx hash: (block, txindex)} of every transaction with a CTF log, from the deployment on, until `parents`
    transactions or `to_block`. Each scanned window is cached (raw/logs_w<window>.jsonl)."""
    WINDOW = window
    path = raw / f"logs_w{window}.jsonl"
    done: dict[int, list] = {}
    if path.exists():
        for line in open(path):
            w = json.loads(line)
            done[(w["lo"], w["hi"])] = w["logs"]
    out: dict[str, tuple[int, int]] = {}

    def add(logs):
        for log in logs:
            out.setdefault(log["transactionHash"], (int(log["blockNumber"], 16), int(log["transactionIndex"], 16)))

    lo = DEPLOY_BLOCK
    with open(path, "a") as sink, concurrent.futures.ThreadPoolExecutor(workers) as pool:
        while lo <= to_block and len(out) < parents:
            batch = [(b, min(b + WINDOW - 1, to_block))
                     for b in range(lo, min(lo + WINDOW * workers * 4, to_block + 1), WINDOW)]
            todo = [b for b in batch if b not in done]
            fetched = pool.map(lambda b: (b, rpc("eth_getLogs", [{"fromBlock": hex(b[0]), "toBlock": hex(b[1]),
                                                                   "address": CTF}])), todo)
            for b, logs in fetched:
                slim = [{k: x[k] for k in ("transactionHash", "blockNumber", "transactionIndex", "logIndex")}
                        | {"topic0": (x["topics"] or ["0x"])[0]} for x in logs]
                done[b] = slim
                sink.write(json.dumps({"lo": b[0], "hi": b[1], "logs": slim}) + "\n")
            sink.flush()
            for b in batch:
                add(done[b])
            if len(todo) > 1:
                time.sleep(1.0)            # the public gateway rate-limits bursts
            lo = batch[-1][1] + 1
            print(f"[pmctf] logs scanned to block {lo - 1}: {len(out)} transactions", flush=True)
    ordered = dict(sorted(out.items(), key=lambda kv: kv[1])[:parents])
    return ordered


def fetch_parent(rpc: Rpc, raw: pathlib.Path, tx_hash: str) -> dict:
    """the transaction, its receipt status, its block's timestamp and its callTracer trace (cached)"""
    path = raw / "tx" / f"{tx_hash}.json.gz"
    if path.exists():
        return json.loads(gzip.open(path, "rt").read())
    txn = rpc("eth_getTransactionByHash", [tx_hash])
    receipt = rpc("eth_getTransactionReceipt", [tx_hash])
    block = rpc("eth_getBlockByNumber", [txn["blockNumber"], False])
    trace = rpc("debug_traceTransaction", [tx_hash, {"tracer": "callTracer", "tracerConfig": {"withLog": True}}])
    rec = {"hash": tx_hash, "block": int(txn["blockNumber"], 16), "txindex": int(txn["transactionIndex"], 16),
           "ts": int(block["timestamp"], 16), "status": receipt["status"] == "0x1", "trace": trace}
    path.parent.mkdir(parents=True, exist_ok=True)
    with gzip.open(path, "wt") as f:
        f.write(json.dumps(rec))
    return rec


def subtree_logs(node: dict) -> list:
    """the logs of a frame's subtree in emission order: [emitter, topics, data] (callTracer withLog puts a frame's
    own logs on the frame, with their position among its sub-calls)"""
    out, calls, logs = [], node.get("calls") or [], node.get("logs") or []
    k = 0
    for log in logs:
        pos = int(log.get("position", "0x0"), 16) if isinstance(log.get("position"), str) else int(log.get("position") or 0)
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


def frames_of(rec: dict) -> list:
    """the frames into the CTF of one parent, in execution (pre-) order"""
    out = []

    def walk(node, ta, undone, inside):
        kind = node.get("type")
        to = (node.get("to") or "").lower()
        err = node.get("error")
        here = inside
        if to == CTF and kind in ("CALL", "STATICCALL"):
            subs = []
            for c in node.get("calls") or []:
                subs.append({"type": c.get("type"), "to": (c.get("to") or "").lower(), "input": c.get("input") or "0x",
                             "output": (c.get("output") or "0x"), "error": c.get("error")})
            out.append({"tx": rec["hash"], "block": rec["block"], "txindex": rec["txindex"], "ts": rec["ts"],
                        "ta": list(ta), "type": kind, "from": (node.get("from") or "").lower(),
                        "input": node.get("input") or "0x", "value": int(node.get("value") or "0x0", 16),
                        "error": err, "undone": bool(undone), "nested_in": inside,
                        "output": node.get("output") or "0x", "subcalls": subs,
                        "logs": [] if err else subtree_logs(node)})
            here = len(out) - 1
        for k, c in enumerate(node.get("calls") or []):
            walk(c, ta + [k], undone or bool(err), here)

    walk(rec["trace"], [], not rec["status"], None)
    return out


def main() -> int:
    ap = argparse.ArgumentParser(description=__doc__.split("\n\n")[0])
    ap.add_argument("--to-block", type=int, default=6_359_999, help="last block (the first resolution is 6,205,069, the first redemption 6,233,711)")
    ap.add_argument("--parents", type=int, default=10**9, help="at most this many transactions with a CTF log")
    ap.add_argument("--logs-rpc", default=os.environ.get("POLYGON_LOGS_RPC", DEFAULT_LOGS_RPC))
    ap.add_argument("--window", type=int, default=100_000)
    ap.add_argument("--raw", type=pathlib.Path, default=pathlib.Path(os.environ.get("PMCTF_RAW", "/tmp/pm-ctf/raw")))
    ap.add_argument("--rpc", default=os.environ.get("POLYGON_RPC", DEFAULT_RPC))
    ap.add_argument("--workers", type=int, default=4)
    a = ap.parse_args()
    a.raw.mkdir(parents=True, exist_ok=True)
    rpc = Rpc(a.rpc)
    head = int(rpc("eth_blockNumber", []), 16)
    parents = scan_logs(Rpc(a.logs_rpc), a.raw, min(a.to_block, head), a.parents, 2, a.window)
    frames, stats = [], {}
    hashes = list(parents)
    with concurrent.futures.ThreadPoolExecutor(a.workers) as pool:
        for n, rec in enumerate(pool.map(lambda h: fetch_parent(rpc, a.raw, h), hashes), 1):
            fs = frames_of(rec)
            frames.extend(fs)
            for f in fs:
                key = f"{f['type']} {f['input'][:10]}"
                stats[key] = stats.get(key, 0) + 1
            if n % 50 == 0 or n == len(hashes):
                print(f"[pmctf] traced {n}/{len(hashes)} parents: {len(frames)} frames", flush=True)
    FIXTURE.mkdir(parents=True, exist_ok=True)
    with gzip.open(FIXTURE / "frames.jsonl.gz", "wt") as f:
        for fr in frames:
            f.write(json.dumps(fr, separators=(",", ":")) + "\n")
    last = parents[hashes[-1]][0] if hashes else None
    summary = {"ctf": CTF, "deploy_block": DEPLOY_BLOCK, "parents": len(hashes), "last_block": last,
               "frames": len(frames), "by_selector": dict(sorted(stats.items(), key=lambda kv: -kv[1])),
               "rpc": a.rpc, "logs_rpc": a.logs_rpc}
    (FIXTURE / "summary.json").write_text(json.dumps(summary, indent=1) + "\n")
    print(json.dumps(summary, indent=1))
    return 0


if __name__ == "__main__":
    sys.exit(main())
