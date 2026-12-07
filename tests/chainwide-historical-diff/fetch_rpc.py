#!/usr/bin/env python3
"""Build cases/<tag>/ from a JSON-RPC endpoint when the Blockscout API is unreachable.

  python3 fetch_rpc.py <address> <tag> --source VERIFIED.json --prepared PORT.sol \
      --deploy-block N [--max-txns 300] [--rpc URL] [--workers 4]

The ascending history is the contract's DIRECT calls (txn.to == address),
found through its own logs from the deployment block on (eth_getLogs in the
public endpoints' 100-block windows), then each transaction and receipt.
`VERIFIED.json` is an Etherscan-style verification (SourceCode, ABI,
CompilerVersion, OptimizationUsed, Runs, EVMVersion, ConstructorArguments);
`PORT.sol` is the 0.8 source both legs compile (the pre-0.8 case convention:
`pragma_relaxed_from` records the verified compiler). A call that emits no log
of the contract is invisible here — the case says so in `fetch_coverage`.
"""
from __future__ import annotations

import argparse
import concurrent.futures
import json
import os
import time
import urllib.request
from pathlib import Path

from chd_common import CASES, dump_json

DEFAULT_RPC = "https://polygon.drpc.org"
WINDOW = 100


class Rpc:
    def __init__(self, url: str):
        self.url = url

    def __call__(self, method: str, params: list):
        body = json.dumps({"jsonrpc": "2.0", "id": 1, "method": method, "params": params}).encode()
        for attempt in range(8):
            try:
                request = urllib.request.Request(self.url, data=body, headers={
                    "Content-Type": "application/json", "User-Agent": "chaindiff"})
                with urllib.request.urlopen(request, timeout=60) as response:
                    reply = json.loads(response.read())
                if "result" in reply:
                    return reply["result"]
                error = reply.get("error") or {}
            except Exception as exc:  # throttled or dropped: back off, same request
                error = {"message": str(exc)}
            time.sleep(min(30, 0.5 * 2 ** attempt))
        raise RuntimeError(f"{method} {params}: {error}")


def direct_history(rpc: Rpc, address: str, start: int, max_txns: int, workers: int) -> tuple[list[str], int]:
    """Hashes of the first max_txns transactions sending to `address`, and the last block scanned."""
    head = int(rpc("eth_blockNumber", []), 16)
    hashes: dict[str, tuple[int, int]] = {}
    cursor = start
    with concurrent.futures.ThreadPoolExecutor(workers) as pool:
        while cursor <= head:
            spans = [(lo, min(lo + WINDOW - 1, head)) for lo in range(cursor, min(cursor + WINDOW * workers * 8, head + 1), WINDOW)]
            for logs in pool.map(lambda s: rpc("eth_getLogs", [{"fromBlock": hex(s[0]), "toBlock": hex(s[1]), "address": address}]), spans):
                for log in logs:
                    hashes.setdefault(log["transactionHash"], (int(log["blockNumber"], 16), int(log["transactionIndex"], 16)))
            cursor = spans[-1][1] + 1
            # Logs over-approximate the direct calls (internal calls log too); stop once enough candidates exist.
            if len(hashes) >= 4 * max_txns:
                break
    ordered = sorted(hashes, key=lambda h: hashes[h])
    return ordered, cursor - 1


def main() -> int:
    parser = argparse.ArgumentParser(description=__doc__.split("\n\n")[0])
    parser.add_argument("address")
    parser.add_argument("tag")
    parser.add_argument("--source", type=Path, required=True)
    parser.add_argument("--prepared", type=Path, required=True)
    parser.add_argument("--deploy-block", type=int, required=True)
    parser.add_argument("--max-txns", type=int, default=300)
    parser.add_argument("--rpc", default=os.environ.get("POLYGON_RPC", DEFAULT_RPC))
    parser.add_argument("--workers", type=int, default=4)
    args = parser.parse_args()
    rpc, address = Rpc(args.rpc), args.address.lower()
    verified = json.loads(args.source.read_text())

    block = rpc("eth_getBlockByNumber", [hex(args.deploy_block), True])
    creation = None
    for txn in block["transactions"]:
        if txn.get("to") is None:
            receipt = rpc("eth_getTransactionReceipt", [txn["hash"]])
            if (receipt.get("contractAddress") or "").lower() == address:
                creation = {"creator": txn["from"].lower(), "hash": txn["hash"],
                            "ts": int(block["timestamp"], 16), "block": args.deploy_block}
    if creation is None:
        raise SystemExit(f"no creation of {address} in block {args.deploy_block}")

    candidates, last_block = direct_history(rpc, address, args.deploy_block, args.max_txns, args.workers)
    stamps: dict[int, int] = {}
    txns = []
    for txn_hash in candidates:
        txn = rpc("eth_getTransactionByHash", [txn_hash])
        if (txn.get("to") or "").lower() != address:
            continue
        receipt = rpc("eth_getTransactionReceipt", [txn_hash])
        number = int(txn["blockNumber"], 16)
        if number not in stamps:
            stamps[number] = int(rpc("eth_getBlockByNumber", [hex(number), False])["timestamp"], 16)
        txns.append({"hash": txn_hash, "from": txn["from"].lower(), "input": txn["input"],
                     "value": int(txn["value"], 16), "hist_ok": receipt["status"] == "0x1",
                     "ts": stamps[number], "block": number, "txindex": int(txn["transactionIndex"], 16)})
        if len(txns) == args.max_txns:
            break

    case_dir = CASES / args.tag
    case_dir.mkdir(parents=True, exist_ok=True)
    source = verified["SourceCode"]
    if source.startswith("{{"):
        sources = json.loads(source[1:-1])["sources"]
        if len(sources) != 1:
            raise SystemExit("multi-file verification: materialize it with fetch.py")
        source = next(iter(sources.values()))["content"]
    (case_dir / "source.sol").write_text(source)
    (case_dir / "prepared.sol").write_text(args.prepared.read_text())
    settings = {"optimizer": {"enabled": verified.get("OptimizationUsed") == "1", "runs": int(verified.get("Runs") or 200)}}
    if verified.get("EVMVersion") and verified["EVMVersion"].lower() != "default":
        settings["evmVersion"] = verified["EVMVersion"]
    compiler = verified["CompilerVersion"].removeprefix("v")
    case = {"tag": args.tag, "host": f"rpc:{args.rpc}", "address": address, "solc_settings": settings,
            "name": verified["ContractName"], "compiler_version": compiler, "creation": creation,
            "ctor_args_hex": (verified.get("ConstructorArguments") or "").removeprefix("0x"),
            "abi": json.loads(verified["ABI"]), "txns": txns,
            "fetch_coverage": {"source": "rpc logs (direct calls only)", "last_block_scanned": last_block,
                               "log_transactions_seen": len(candidates)}}
    if "0.8." not in compiler:
        case["pragma_relaxed_from"] = compiler
    dump_json(case_dir / "case.json", case)
    print(f"[fetch_rpc] {args.tag}: {len(txns)} direct txns from block {args.deploy_block} "
          f"to {txns[-1]['block'] if txns else '-'} ({len(candidates)} log transactions seen)")
    return 0


if __name__ == "__main__":
    raise SystemExit(main())
