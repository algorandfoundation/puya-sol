"""solc 0.8.39 on py-evm: the numbers every row of test_stored_after_left_side.py answers under solc's two pipelines.
Run with tests/chainwide-historical-diff/.evmvenv/bin/python (solcx, web3, py-evm):

    stored_after_left_side_solc.py            print every row with solc's numbers
    stored_after_left_side_solc.py --check    fail when a row of the test expects other numbers

A row's call is not sent as a transaction, so no row depends on the rows before it. Each pipeline is compiled with
the optimizer on and off, and the four results of a row must agree.
"""
import ast
import sys
from pathlib import Path

import solcx
from eth_abi import decode, encode
from eth_tester import EthereumTester, PyEVMBackend
from eth_utils import keccak
from web3 import Web3
from web3.providers.eth_tester import EthereumTesterProvider

SOLC = "0.8.39"
HERE = Path(__file__).resolve().parent
TEST = HERE / "test_stored_after_left_side.py"
FIXTURE = HERE / "contracts" / "stored_after_left_side.sol"
CONTRACT = "StoredAfterLeftSide"


def rows():
    """ROWS of the test, without the imports of the test's module."""
    for node in ast.parse(TEST.read_text()).body:
        if isinstance(node, ast.Assign) and isinstance(node.targets[0], ast.Name) and node.targets[0].id == "ROWS":
            return ast.literal_eval(node.value)
    raise SystemExit(f"{TEST.name} does not define ROWS")


def answers(via_ir, optimize):
    """What each row answers on one compile, in the order of the rows."""
    out = solcx.compile_standard({"language": "Solidity", "sources": {FIXTURE.name: {"content": FIXTURE.read_text()}},
                                  "settings": {"evmVersion": "cancun", "viaIR": via_ir,
                                               "optimizer": {"enabled": optimize, "runs": 200},
                                               "outputSelection": {"*": {"*": ["abi", "evm.bytecode.object"]}}}})
    unit = out["contracts"][FIXTURE.name][CONTRACT]
    w3 = Web3(EthereumTesterProvider(EthereumTester(PyEVMBackend())))
    account = w3.eth.accounts[0]
    sent = w3.eth.contract(abi=unit["abi"], bytecode=unit["evm"]["bytecode"]["object"]).constructor() \
        .transact({"from": account})
    address = w3.eth.get_transaction_receipt(sent)["contractAddress"]
    results = []
    for signature, arguments, _ in rows():
        types = signature[signature.index("(") + 1:-1].split(",") if not signature.endswith("()") else []
        data = keccak(text=signature)[:4] + encode(types, arguments)
        results.append(tuple(decode(["uint256"] * 3, w3.eth.call({"from": account, "to": address, "data": data}))))
    return results


def main():
    if sys.argv[1:] not in ([], ["--check"]):
        sys.exit(__doc__)
    solcx.install_solc(SOLC)
    solcx.set_solc_version(SOLC)
    runs = {(via_ir, optimize): answers(via_ir, optimize) for via_ir in (False, True) for optimize in (False, True)}
    differences = 0
    for at, (signature, arguments, expected) in enumerate(rows()):
        found = {key: run[at] for key, run in runs.items()}
        if len(set(found.values())) != 1:
            raise SystemExit(f"{signature} {arguments}: the compiles disagree: {found}")
        solc = found[(True, True)]
        differs = solc != tuple(expected)
        differences += differs
        if differs or sys.argv[1:] != ["--check"]:
            print(("DIFFERS " if differs else "") + f"{signature} {arguments}: {solc}"
                  + (f"; the test expects {tuple(expected)}" if differs else ""))
    print(f"{len(rows())} rows, {differences} whose numbers are not the ones the test expects")
    sys.exit(1 if differences and sys.argv[1:] == ["--check"] else 0)


if __name__ == "__main__":
    main()
