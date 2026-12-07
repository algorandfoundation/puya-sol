"""solc 0.8.39 on py-evm: what every case of the evaluation-order fixtures gives under solc's two pipelines.
Run with tests/chainwide-historical-diff/.evmvenv/bin/python (solcx, web3, py-evm):

    evaluation_order_solc.py                   print the table of test_evaluation_order.py
    evaluation_order_solc.py --write TEST.py   replace the table in TEST.py (between its BEGIN and END markers)
    evaluation_order_solc.py --check TEST.py   fail when the table in TEST.py is not this run's
    evaluation_order_solc.py --differences     list the cases where the legacy and the via-IR result differ
    evaluation_order_solc.py --only NAME ...   run these fixtures only (not with --write or --check)

A fixture is contracts/<name>.sol with one contract of cases (FIXTURES below). A case is an external function of
that contract; it sets the state it reads. The cases run as the test runs them: in declaration order on one
deployment, each as a call whose result is recorded and which is then sent as a transaction when it did not revert.
Each case also runs on the state right after deployment, and the two results must agree: no case depends on the
cases before it. Each pipeline is compiled with the optimizer on and off, and its two results must agree as well.

A result is the list of the returned values, or for a call that reverts the error as text (`At(2)`,
`Text("odd", 8)`, `Panic(0x11)`, `Error("...")`, `revert()` for no data), or for a call that logs events a dict of
the returned values and the events' parameters in declaration order (an indexed parameter as its topic, which is
the keccak of a dynamic value). Values are ints (a bool is 0 or 1, a fixed-size byte string its big-endian integer),
bytes, str and lists of those. A contract of cases with a `receive` function is sent one ether after deployment, for
the value its cases send. The table also lists the custom errors and events of the fixtures, by solc's signature.
"""
import argparse
import re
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
BEGIN = "# BEGIN solc expectations (written by evaluation_order_solc.py; do not edit)"
END = "# END solc expectations"
PEER = "EvaluationOrderPeer"  # the second contract of a fixture with external calls; its address goes to setPeer
# external functions that are not cases: the peer's setter, and the functions a contract calls on itself
SETUP = ("setPeer(address)", "mix(uint256,uint256)", "mix3(uint256,uint256,uint256)", "swap(uint256,uint256)",
         "keep(uint256,uint256)", "withTotal(uint256)")

# fixture (contracts/<name>.sol) and its contract of cases
FIXTURES = (
    ("evaluation_order_addition", "EvaluationOrderAddition"),
    ("evaluation_order_arithmetic", "EvaluationOrderArithmetic"),
    ("evaluation_order_comparison", "EvaluationOrderComparison"),
    ("evaluation_order_logic", "EvaluationOrderLogic"),
    ("evaluation_order_increments", "EvaluationOrderIncrements"),
    ("evaluation_order_assignment", "EvaluationOrderAssignment"),
    ("evaluation_order_compound", "EvaluationOrderCompound"),
    ("evaluation_order_index", "EvaluationOrderIndex"),
    ("evaluation_order_tuple", "EvaluationOrderTuple"),
    ("evaluation_order_internal_calls", "EvaluationOrderInternalCalls"),
    ("evaluation_order_external_calls", "EvaluationOrderExternalCalls"),
    ("evaluation_order_modifiers", "EvaluationOrderModifiers"),
    ("evaluation_order_encoding", "EvaluationOrderEncoding"),
    ("evaluation_order_events", "EvaluationOrderEvents"),
    ("evaluation_order_references", "EvaluationOrderReferences"),
    ("evaluation_order_assembly", "EvaluationOrderAssembly"),
    ("evaluation_order_try", "EvaluationOrderTry"),
    ("evaluation_order_low_level", "EvaluationOrderLowLevel"),
    ("evaluation_order_delegatecall", "EvaluationOrderDelegatecall"),
    ("evaluation_order_self_calls", "EvaluationOrderSelfCalls"),
    ("evaluation_order_value", "EvaluationOrderValue"),
    ("evaluation_order_precompiles", "EvaluationOrderPrecompiles"),
    ("evaluation_order_dynamic", "EvaluationOrderDynamic"),
)

# The arguments of the cases that take some.
ARGUMENTS = {
    "slice_next_sub(bytes)": (bytes(range(0x10, 0x18)),),
    "slice_next_next(bytes)": (bytes(range(0x10, 0x18)),),
    "slice_fail_fail(bytes)": (bytes(range(0x10, 0x18)),),
    "slice_past_end_fail(bytes)": (bytes(range(0x10, 0x18)),),
    "slice_index_next(bytes)": (bytes(range(0x10, 0x18)),),
    "slice_array_next_sub(uint256[])": ([10, 11, 12, 13, 14, 15],),
    "modifier_parameter_call_sub(uint256)": (1000,),
}

CALLER = """
// SPDX-License-Identifier: MIT
pragma solidity ^0.8.26;
contract Caller {
    function run(address target, bytes calldata data) external returns (bool ok, bytes memory out) {
        (ok, out) = target.call(data);
    }
}
"""
PANIC = keccak(text="Panic(uint256)")[:4]
ERROR = keccak(text="Error(string)")[:4]


def compiled(sources, via_ir, optimize):
    out = solcx.compile_standard({"language": "Solidity", "sources": sources, "settings": {
        "evmVersion": "cancun", "viaIR": via_ir, "optimizer": {"enabled": optimize, "runs": 200},
        "outputSelection": {"*": {"*": ["abi", "evm.bytecode.object", "evm.bytecode.linkReferences"]}}}})
    return {name: unit for units in out["contracts"].values() for name, unit in units.items()}


def kind(item):
    """The ABI type of an input or output as text; a struct is the tuple of its members."""
    if item["type"].startswith("tuple"):
        return "(" + ",".join(kind(member) for member in item["components"]) + ")" + item["type"][5:]
    return item["type"]


def signature(item):
    return item["name"] + "(" + ",".join(kind(entry) for entry in item["inputs"]) + ")"


def plain(value):
    if isinstance(value, bool):
        return int(value)
    if isinstance(value, (list, tuple)):
        return [plain(item) for item in value]
    return value


def value_of(kind_, value):
    """A decoded value in the table's form."""
    if kind_.endswith("]"):
        return [value_of(kind_[:kind_.rindex("[")], item) for item in value]
    if kind_.startswith("("):
        raise SystemExit("a case returns a struct: return its members")
    if kind_ in ("string", "bytes") or kind_.startswith(("uint", "int", "bool")):
        return plain(value)
    if kind_.startswith("bytes"):
        return int.from_bytes(value, "big")
    if kind_ == "address":
        return int(value, 16)
    raise SystemExit("no table form for the type " + kind_)


class Chain:
    def __init__(self):
        self.w3 = Web3(EthereumTesterProvider(EthereumTester(PyEVMBackend())))
        self.account = self.w3.eth.accounts[0]

    def deploy(self, unit, units=None):
        """Deploy `unit`, after the libraries of `units` its code calls."""
        code = unit["evm"]["bytecode"]["object"]
        for libraries in unit["evm"]["bytecode"]["linkReferences"].values():
            for library, places in libraries.items():
                address = self.deploy(units[library], units)[2:].lower()
                for place in places:
                    code = code[:2 * place["start"]] + address + code[2 * (place["start"] + place["length"]):]
        sent = self.w3.eth.contract(abi=unit["abi"], bytecode=code).constructor() \
            .transact({"from": self.account, "gas": 25_000_000})
        receipt = self.w3.eth.get_transaction_receipt(sent)
        assert receipt["status"] == 1, "deployment failed"
        return receipt["contractAddress"]


def shown(value):
    """A custom error's argument as the text of a result: an int, "text", 0x-hex bytes, [items]."""
    if isinstance(value, str):
        return '"' + value + '"'
    if isinstance(value, bytes):
        return "0x" + value.hex()
    if isinstance(value, list):
        return "[" + ", ".join(shown(item) for item in value) + "]"
    return str(value)


def revert_text(abi, data):
    if not data:
        return "revert()"
    if data[:4] == PANIC:
        return f"Panic(0x{decode(['uint256'], data[4:])[0]:02x})"
    if data[:4] == ERROR:
        return 'Error("' + decode(["string"], data[4:])[0] + '")'
    for item in abi:
        if item["type"] == "error" and keccak(text=signature(item))[:4] == data[:4]:
            kinds = [kind(entry) for entry in item["inputs"]]
            values = [value_of(kind_, value) for kind_, value in zip(kinds, decode(kinds, data[4:]), strict=True)]
            return item["name"] + "(" + ", ".join(shown(value) for value in values) + ")"
    return "0x" + data.hex()


def event_values(abi, log):
    """The parameters of an event of `abi` in declaration order: an indexed one as its topic (an int), the others
    decoded from the data."""
    for item in abi:
        if item["type"] == "event" and keccak(text=signature(item)) == bytes(log["topics"][0]):
            topics = [int.from_bytes(topic, "big") for topic in log["topics"][1:]]
            kinds = [kind(entry) for entry in item["inputs"] if not entry["indexed"]]
            data = iter(value_of(kind_, value) for kind_, value in zip(kinds, decode(kinds, bytes(log["data"]))))
            return [topics.pop(0) if entry["indexed"] else next(data) for entry in item["inputs"]]
    raise SystemExit("a log of no event of the fixture: " + log["topics"][0].hex())


def declarations(fixtures):
    """The custom errors and events of the contracts of cases: (error signatures, {event signature: which
    parameters are indexed}). Two declarations of one signature must agree."""
    errors, events = set(), {}
    for name, contract in fixtures:
        path = HERE / "contracts" / (name + ".sol")
        abi = compiled({name + ".sol": {"content": path.read_text()}}, True, False)[contract]["abi"]
        for item in abi:
            if item["type"] == "error":
                errors.add(signature(item))
            elif item["type"] == "event":
                if item.get("anonymous"):
                    raise SystemExit(f"{name}: an anonymous event logs no selector to tell it by")
                indexed = tuple(entry["indexed"] for entry in item["inputs"])
                if events.setdefault(signature(item), indexed) != indexed:
                    raise SystemExit(f"{name}: two events {signature(item)} index different parameters")
    return sorted(errors), dict(sorted(events.items()))


def run_fixture(name, contract, via_ir, optimize):
    """{signature: (arguments, result types, result)} of one fixture on one compile, in declaration order."""
    path = HERE / "contracts" / (name + ".sol")
    units = compiled({name + ".sol": {"content": path.read_text()}, "caller.sol": {"content": CALLER}},
                     via_ir, optimize)
    unit = units[contract]
    chain = Chain()
    w3, account = chain.w3, chain.account
    caller = w3.eth.contract(address=chain.deploy(units["Caller"]), abi=units["Caller"]["abi"])
    address = chain.deploy(unit, units)
    target = w3.eth.contract(address=address, abi=unit["abi"])
    if any(item["type"] == "receive" for item in unit["abi"]):
        receipt = w3.eth.get_transaction_receipt(w3.eth.send_transaction(
            {"from": account, "to": address, "value": 10 ** 18, "gas": 1_000_000}))
        assert receipt["status"] == 1, "the contract of cases takes no value"
    functions = [item for item in unit["abi"] if item["type"] == "function"]
    if any(signature(item) == "setPeer(address)" for item in functions):
        target.functions.setPeer(chain.deploy(units[PEER])).transact({"from": account, "gas": 1_000_000})
    declared = [match.group(1) for match in re.finditer(r"function\s+(\w+)\s*\(", path.read_text())]
    cases = sorted((item for item in functions if signature(item) not in SETUP),
                   key=lambda item: declared.index(item["name"]))

    def call(item, commit):
        sig = signature(item)
        arguments = ARGUMENTS.get(sig, ())
        types = [kind(entry) for entry in item["inputs"]]
        assert len(arguments) == len(types), sig + ": list its arguments in ARGUMENTS"
        data = keccak(text=sig)[:4] + encode(types, arguments)
        run = caller.functions.run(address, data)
        ok, out = run.call({"from": account, "gas": 20_000_000})
        if not ok:
            return revert_text(unit["abi"], out)
        kinds = [kind(entry) for entry in item["outputs"]]
        values = [value_of(kind_, value) for kind_, value in zip(kinds, decode(kinds, out), strict=True)]
        if not commit:
            return values
        receipt = w3.eth.get_transaction_receipt(run.transact({"from": account, "gas": 20_000_000}))
        assert receipt["status"] == 1, sig
        logs = [event_values(unit["abi"], log) for log in receipt["logs"] if log["address"] == address]
        return {"values": values, "logs": logs} if logs else values

    fresh = {signature(item): call(item, False) for item in cases}
    results = {}
    for item in cases:
        sig = signature(item)
        result = call(item, True)
        seen = result["values"] if isinstance(result, dict) else result
        if seen != fresh[sig]:
            raise SystemExit(f"{name} {sig}: {seen} after the cases before it, {fresh[sig]} on a new deployment: "
                             "the case reads state it does not set")
        results[sig] = (ARGUMENTS.get(sig, ()), tuple(kind(entry) for entry in item["outputs"]), result)
    return results


def fixture_rows(name, contract):
    """[(signature, arguments, result types, legacy result, via-IR result)]"""
    by_pipeline = []
    for via_ir in (False, True):
        optimized, plain_build = (run_fixture(name, contract, via_ir, optimize) for optimize in (True, False))
        for sig in optimized:
            if optimized[sig] != plain_build[sig]:
                raise SystemExit(f"{name} {sig} ({'via-IR' if via_ir else 'legacy'}): {optimized[sig][2]} with "
                                 f"the optimizer, {plain_build[sig][2]} without")
        by_pipeline.append(optimized)
    legacy, ir = by_pipeline
    assert list(legacy) == list(ir)
    return [(sig, legacy[sig][0], legacy[sig][1], legacy[sig][2], ir[sig][2]) for sig in legacy]


def literal(value):
    if isinstance(value, bytes):
        head = len(value) % 32
        if len(value) < 32 or head not in (0, 4):
            return f'bytes.fromhex("{value.hex()}")'
        # 32-byte words, after a selector when there is one: framework.evm.words
        items = [f'bytes.fromhex("{value[:head].hex()}")'] if head else []
        items += [literal(int.from_bytes(value[at:at + 32], "big")) for at in range(head, len(value), 32)]
        return "words(" + ", ".join(items) + ")"
    if isinstance(value, dict):
        return "{" + ", ".join(f'"{key}": {literal(item)}' for key, item in value.items()) + "}"
    if isinstance(value, list):
        return "[" + ", ".join(literal(item) for item in value) + "]"
    if isinstance(value, tuple):
        return "(" + "".join(literal(item) + ", " for item in value).rstrip(" ") + ")" if len(value) == 1 \
            else "(" + ", ".join(literal(item) for item in value) + ")"
    if isinstance(value, str):
        return '"' + value.replace("\\", "\\\\").replace('"', '\\"') + '"'
    return hex(value) if isinstance(value, int) and value >= 1 << 64 else repr(value)


def table(fixtures):
    lines = [BEGIN,
             "# fixture: (its contract, the contract it calls or None, its cases). A case: (signature, arguments,",
             "# result types, solc's legacy result, solc's via-IR result); the forms of a result are those of",
             "# evaluation_order_solc.py.",
             "FIXTURES = {"]
    for name, contract in fixtures:
        rows = fixture_rows(name, contract)
        source = (HERE / "contracts" / (name + ".sol")).read_text()
        peer = f'"{PEER}"' if f"contract {PEER} " in source else "None"
        lines.append(f'    "{name}": ("{contract}", {peer}, (')
        for sig, arguments, kinds, legacy, ir in rows:
            head = f'        ("{sig}", {literal(tuple(arguments))}, {literal(kinds)}, '
            row = head + f"{literal(legacy)}, {literal(ir)}),"
            if len(row) <= 120:
                lines.append(row)
            else:
                lines += [head.rstrip(), f"         {literal(legacy)},", f"         {literal(ir)}),"]
        lines.append("    )),")
    errors, events = declarations(fixtures)
    lines += ["}",
              "# The custom errors of the fixtures, and their events with the parameters that are indexed, by solc's",
              "# signature.",
              "ERRORS = ("]
    lines += [f'    "{error}",' for error in errors]
    lines += [")", "EVENTS = {"]
    lines += [f'    "{event}": {literal(indexed)},' for event, indexed in events.items()]
    return "\n".join(lines + ["}", END]) + "\n"


def table_of(path):
    text = Path(path).read_text()
    start, end = text.index(BEGIN), text.index(END) + len(END) + 1
    return text[:start], text[start:end], text[end:]


def main():
    parser = argparse.ArgumentParser(description=__doc__.split("\n")[0])
    parser.add_argument("--write", metavar="TEST.py")
    parser.add_argument("--check", metavar="TEST.py")
    parser.add_argument("--differences", action="store_true")
    parser.add_argument("--only", nargs="+", metavar="NAME")
    options = parser.parse_args()
    solcx.set_solc_version(SOLC)
    fixtures = [entry for entry in FIXTURES if not options.only or entry[0] in options.only]
    if options.only and (options.write or options.check):
        raise SystemExit("--only prints; --write and --check take every fixture")
    if options.differences:
        count = total = 0
        for name, contract in fixtures:
            for sig, _, _, legacy, ir in fixture_rows(name, contract):
                total += 1
                if legacy != ir:
                    count += 1
                    print(f"{name} {sig}: legacy {literal(legacy)}, via-IR {literal(ir)}")
        print(f"{count} of {total} cases differ between the pipelines")
        return
    text = table(fixtures)
    if options.write:
        before, _, after = table_of(options.write)
        Path(options.write).write_text(before + text + after)
    elif options.check:
        if table_of(options.check)[1] != text:
            raise SystemExit(f"the table of {options.check} is not this run's: "
                             f"evaluation_order_solc.py --write {options.check}")
        print("the table is this run's")
    else:
        sys.stdout.write(text)


if __name__ == "__main__":
    main()
