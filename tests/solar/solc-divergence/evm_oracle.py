#!/usr/bin/env python
"""solc on py-evm: the expected result of every probe call, for each solc pipeline.

    tests/chainwide-historical-diff/.evmvenv/bin/python tests/solar/solc-divergence/evm_oracle.py [--write]

Compiles each probe with solc SOLC_VERSION (legacy and via-IR, optimizer off and on), deploys it on a fresh
eth-tester chain and makes the calls of cases.py in order. A call's result is its return data, or `revert:`
and its revert data. Writes expected.json with the results per pipeline; the AVM test compares puya-sol's
legacy and via-IR builds to them.
"""
from __future__ import annotations

import argparse
import json
import sys
from pathlib import Path

import solcx
from eth_abi import encode
from eth_utils import keccak
from web3 import Web3
from eth_tester.exceptions import TransactionFailed
from web3.exceptions import ContractLogicError

HERE = Path(__file__).resolve().parent
sys.path.insert(0, str(HERE))
from cases import PROBES, Raw  # noqa: E402

SOLC_VERSION = "0.8.39"
PIPELINES = {"legacy": {"viaIR": False}, "via-ir": {"viaIR": True}}
OPTIMIZER = {"opt-off": {"enabled": False}, "opt-on": {"enabled": True, "runs": 200}}
GAS = 10_000_000


def compile_probe(source: Path, contract: str, settings: dict) -> str:
    out = solcx.compile_standard({
        "language": "Solidity",
        "sources": {source.name: {"content": source.read_text()}},
        "settings": {**settings, "evmVersion": "cancun",
                     "outputSelection": {"*": {"*": ["evm.bytecode.object"]}}},
    }, solc_version=SOLC_VERSION)
    return out["contracts"][source.name][contract]["evm"]["bytecode"]["object"]


def calldata(signature: str, args) -> bytes:
    selector = keccak(text=signature)[:4]
    if isinstance(args, Raw):
        return selector + bytes.fromhex(args.body)
    types = signature[signature.index("(") + 1:-1]
    return selector + encode([t for t in types.split(",") if t], list(args))


def revert_data(error: Exception) -> str:
    data = getattr(error, "data", None)
    if isinstance(data, str) and data.startswith("0x"):
        return data[2:]
    return ""


def run(bytecode: str, calls) -> list[str]:
    w3 = Web3(Web3.EthereumTesterProvider())
    sender = w3.eth.accounts[0]
    receipt = w3.eth.wait_for_transaction_receipt(
        w3.eth.send_transaction({"from": sender, "data": "0x" + bytecode, "gas": GAS}))
    if receipt["status"] != 1:
        return ["deploy reverted"] * len(calls)
    target = receipt["contractAddress"]
    results = []
    for signature, args in calls:
        tx = {"from": sender, "to": target, "data": "0x" + calldata(signature, args).hex(), "gas": GAS}
        try:
            results.append(bytes(w3.eth.call(tx)).hex())
        except ContractLogicError as error:
            results.append("revert:" + revert_data(error))
            continue
        except TransactionFailed as error:
            if "execution reverted: b''" not in str(error):
                raise
            results.append("revert:")  # eth-tester reports an empty revert this way
            continue
        except Exception as error:  # out of gas, invalid opcode: no revert data
            results.append(f"fail:{type(error).__name__}")
            continue
        # Apply the call's state changes for the calls after it.
        w3.eth.wait_for_transaction_receipt(w3.eth.send_transaction(tx))
    return results


def main() -> int:
    ap = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    ap.add_argument("--write", action="store_true")
    args = ap.parse_args()
    solcx.install_solc(SOLC_VERSION)
    expected = {"solc": SOLC_VERSION, "evm": "cancun, py-evm (eth-tester)", "probes": {}}
    for probe, (contract, calls) in PROBES.items():
        by_variant = {}
        for pipeline, pipeline_settings in PIPELINES.items():
            for opt, opt_settings in OPTIMIZER.items():
                try:
                    bytecode = compile_probe(HERE / "contracts" / f"{probe}.sol", contract,
                                             {**pipeline_settings, "optimizer": opt_settings})
                except Exception as error:
                    by_variant[f"{pipeline}/{opt}"] = f"compile error: {str(error).splitlines()[0][:200]}"
                    continue
                by_variant[f"{pipeline}/{opt}"] = run(bytecode, calls)
        rows = []
        for i, (signature, call_args) in enumerate(calls):
            row = {"call": signature, "args": call_args.body if isinstance(call_args, Raw) else list(call_args)}
            for pipeline in PIPELINES:
                values = {opt: (v[i] if isinstance(v, list) else v)
                          for opt in OPTIMIZER for v in [by_variant[f"{pipeline}/{opt}"]]}
                # The optimizer must not change a result; if it does, both are kept and the AVM test skips it.
                row[pipeline] = values["opt-off"] if len(set(values.values())) == 1 else values
            rows.append(row)
        expected["probes"][probe] = {"contract": contract, "calls": rows}
        print(f"{probe}: {len(rows)} calls", file=sys.stderr)
    text = json.dumps(expected, indent=1, default=str) + "\n"
    if args.write:
        (HERE / "expected.json").write_text(text)
    else:
        sys.stdout.write(text)
    return 0


if __name__ == "__main__":
    sys.exit(main())
