"""solc 0.8.39 on py-evm: the tree every row of test_recursive_struct_alias_copy.py leaves under solc's two pipelines.
Run with tests/chainwide-historical-diff/.evmvenv/bin/python (solcx, web3, py-evm):

    recursive_struct_alias_copy_solc.py            print every row with the tree solc leaves
    recursive_struct_alias_copy_solc.py --check    fail when a row of the test expects another tree

A row runs as the test runs it: `load` stores the row's tree, then the row's call is made and its answer is the
tree after. The call is not sent as a transaction, and every row loads its own tree, so no row depends on the rows
before it. Each pipeline is compiled with the optimizer on and off, and the four results of a row must agree. A call
that fails without revert data is None: it used all its gas (GAS, far above what the copies that end need).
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
GAS = 20_000_000
HERE = Path(__file__).resolve().parent
TEST = HERE / "test_recursive_struct_alias_copy.py"
FIXTURE = HERE / "contracts" / "recursive_struct_alias_copy.sol"
CALLER = """
// SPDX-License-Identifier: MIT
pragma solidity ^0.8.20;
contract Caller {
    function run(address target, bytes calldata data) external returns (bool ok, bytes memory out) {
        (ok, out) = target.call(data);
    }
}
"""


def test_definitions():
    """The rows of the test and its three list helpers, without the imports of the test's module."""
    wanted = {"T", "DEEP", "PUSHED", "ROWS", "flat", "packed", "numbers"}
    names = {}
    for node in ast.parse(TEST.read_text()).body:
        name = node.name if isinstance(node, ast.FunctionDef) else \
            node.targets[0].id if isinstance(node, ast.Assign) and isinstance(node.targets[0], ast.Name) else None
        if name in wanted:
            exec(compile(ast.Module([node], []), str(TEST), "exec"), names)
    missing = wanted - set(names)
    assert not missing, f"{TEST.name} does not define {sorted(missing)}"
    return names


def compiled(via_ir, optimize):
    out = solcx.compile_standard({"language": "Solidity", "sources": {
        FIXTURE.name: {"content": FIXTURE.read_text()}, "caller.sol": {"content": CALLER}}, "settings": {
        "evmVersion": "cancun", "viaIR": via_ir, "optimizer": {"enabled": optimize, "runs": 200},
        "outputSelection": {"*": {"*": ["abi", "evm.bytecode.object"]}}}})
    return {name: unit for units in out["contracts"].values() for name, unit in units.items()}


def trees(definitions, via_ir, optimize):
    """The tree each row leaves on one compile, in the order of the rows: a tuple of numbers, or None."""
    units = compiled(via_ir, optimize)
    w3 = Web3(EthereumTesterProvider(EthereumTester(PyEVMBackend())))
    account = w3.eth.accounts[0]

    def deploy(unit):
        sent = w3.eth.contract(abi=unit["abi"], bytecode=unit["evm"]["bytecode"]["object"]).constructor() \
            .transact({"from": account, "gas": GAS})
        receipt = w3.eth.get_transaction_receipt(sent)
        assert receipt["status"] == 1, "deployment failed"
        return receipt["contractAddress"]

    caller = w3.eth.contract(address=deploy(units["Caller"]), abi=units["Caller"]["abi"])
    addresses = {}
    results = []
    for contract, tree, signature, arguments, _ in definitions["ROWS"]:
        if contract not in addresses:
            addresses[contract] = deploy(units[contract])
        address = addresses[contract]
        stored = definitions["packed"](definitions["flat"](tree))
        load = caller.functions.run(address, keccak(text="load(bytes)")[:4] + encode(["bytes"], [stored]))
        ok, out = load.call({"from": account, "gas": GAS})
        assert ok and decode(["bytes"], out)[0] == stored, (contract, tree, "is not what load stored")
        assert w3.eth.get_transaction_receipt(load.transact({"from": account, "gas": GAS}))["status"] == 1
        types = signature[signature.index("(") + 1:-1].split(",") if not signature.endswith("()") else []
        data = keccak(text=signature)[:4] + encode(types, arguments)
        ok, out = caller.functions.run(address, data).call({"from": account, "gas": GAS})
        if not ok and out:
            raise SystemExit(f"{contract}.{signature} {arguments} on {tree} reverts with 0x{out.hex()}")
        results.append(definitions["numbers"](decode(["bytes"], out)[0]) if ok else None)
    return results


def main():
    if sys.argv[1:] not in ([], ["--check"]):
        sys.exit(__doc__)
    solcx.install_solc(SOLC)
    solcx.set_solc_version(SOLC)
    definitions = test_definitions()
    runs = {(via_ir, optimize): trees(definitions, via_ir, optimize) for via_ir in (False, True)
            for optimize in (False, True)}
    differences = 0
    for at, (contract, tree, signature, arguments, after) in enumerate(definitions["ROWS"]):
        found = {key: run[at] for key, run in runs.items()}
        if len(set(found.values())) != 1:
            raise SystemExit(f"{contract}.{signature} {arguments} on {tree}: the compiles disagree: {found}")
        solc = found[(True, True)]
        expected = None if after is None else definitions["flat"](after)
        differs = solc != expected
        differences += differs
        if differs or sys.argv[1:] != ["--check"]:
            print(("DIFFERS " if differs else "") + f"{contract}.{signature} {arguments} on {tree}: {solc}"
                  + (f"; the test expects {expected}" if differs else ""))
    print(f"{len(definitions['ROWS'])} rows, {differences} whose tree is not the one the test expects")
    sys.exit(1 if differences and sys.argv[1:] == ["--check"] else 0)


if __name__ == "__main__":
    main()
