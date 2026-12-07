"""--output-evm-abi writes solc's JSON ABI of each contract of an EVM-profile compile.

`<Contract>.abi.json` is what `solc --abi --pretty-json` prints for the contract: its functions, constructor, events
and errors, `receive` and `fallback`. The functions are the ones the program routes: a call carries the selector of
an entry's `name(types)` in ApplicationArgs[0] and the EVM ABI encoding of the arguments in ApplicationArgs[1], and
the return log holds the results EVM-encoded. Two kinds of entry differ from what the program does: an event is
logged in the EVM's form only with `--events evm`, and a custom error carries its selector followed by an
ARC-4-encoded body.

Expected values: `contracts/evm_abi_file.abi.json` is the ABI that solc 0.8.38 gives for
`contracts/evm_abi_file.sol` (`solc --combined-json abi`); the results of the calls are those of solc 0.8.38 on
py-evm.
"""
import json
from pathlib import Path

import pytest
from algosdk import abi as arc4
from eth_abi import decode

from framework.compile import CompileError
from framework.dual import compile_source
from framework.evm import abi_call, abi_entry, abi_signature, abi_type, evm_call_events, evm_call_result
from framework.values import evm_selector, keccak256

SOURCE = "puyasolRegression/contracts/evm_abi_file.sol"
EXPECTED = json.loads((Path(__file__).parent / "contracts" / "evm_abi_file.abi.json").read_text())
EVM = ["--contract-abi", "evm"]


def written(artifacts, contract):
    return json.loads((artifacts.out_dir / f"{contract}.abi.json").read_text())


def test_the_file_is_the_abi_solc_gives(harness):
    artifacts = harness.compile(SOURCE, extra_args=EVM + ["--output-evm-abi"])
    assert {contract: written(artifacts, contract) for contract in EXPECTED} == EXPECTED
    # The manifest of the finished folder records each file as the frontend's.
    manifest = json.loads((artifacts.out_dir / "artifact-manifest.json").read_text())
    assert manifest["phase"] == "backend-complete"
    assert {file["path"]: file["role"] for file in manifest["files"] if file["path"].endswith(".abi.json")} == {
        "AbiBase.abi.json": "frontend-evm-abi", "AbiShapes.abi.json": "frontend-evm-abi"}


def test_no_file_without_the_option(harness):
    artifacts = harness.compile(SOURCE, extra_args=EVM)
    assert not list(artifacts.out_dir.glob("*.abi.json"))


def test_a_library_program_has_a_file_and_a_logic_signature_none(tmp_path):
    """One file beside each application program. A library with an external function is one; a logic signature is
    not called through routes."""
    result, _, output = compile_source(tmp_path, """
        import {LogicSig, Txn} from "libs/AVM.sol";
        contract FeeCap is LogicSig {
            function approve() external view logicsig returns (bool) { return Txn.fee() <= 2000; }
        }
        library Twice { function twice(uint256 x) external pure returns (uint256) { return 2 * x; } }
        contract Beside { function f(uint256 x) external pure returns (uint256) { return Twice.twice(x); } }
    """, backend=True, extra=EVM + ["--output-evm-abi"])
    assert result.returncode == 0, result.stdout + result.stderr
    assert (output / "FeeCap.bin").exists() and (output / "Twice.approval.bin").exists()
    assert sorted(path.name for path in output.glob("*.abi.json")) == ["Beside.abi.json", "Twice.abi.json"]
    assert [entry["name"] for entry in json.loads((output / "Twice.abi.json").read_text())] == ["twice"]


def test_the_option_needs_the_evm_profile(harness):
    with pytest.raises(CompileError) as refused:
        harness.compile(SOURCE, extra_args=["--output-evm-abi"])
    assert "--output-evm-abi requires --contract-abi evm" in refused.value.stderr + refused.value.stdout


def test_calls_built_from_the_file_reach_the_program(harness):
    artifacts = harness.compile(SOURCE, extra_args=EVM + ["--events", "evm", "--output-evm-abi"])
    abi = written(artifacts, "AbiShapes")
    seed, thing = bytes(range(32)), "0x00000000000000000000000000000000000004d2"
    app = harness.deploy(artifacts, "AbiShapes", ctor_args=[seed, (3, -4)], fund_wei=30_000_000)

    def call(name, *arguments, inputs=None):
        return abi_call(harness, app, abi, name, arguments, inputs=inputs)

    # Getters: an immutable, an array of structs, a nested mapping.
    assert call("SEED") == (seed,)
    assert call("trail", 0) == (3, -4)
    assert call("grid", 1, seed) == (3, -4)
    # Overloads, picked by their parameter types.
    assert call("add", 2, 40, inputs=("uint256", "uint256")) == (42,)
    assert call("add", (1, -2), (10, 20), inputs=("(int64,int64)", "(int64,int64)")) == ((11, 18),)
    # An enum, bytes with a static array and a contract, an overridden function.
    assert call("setMode", 1) == (0,)
    assert call("mode") == (1,)
    assert call("echo", b"\x01\x02\x03", [7, 8, 9], thing) == (b"\x01\x02\x03", (7, 8, 9), thing)
    assert call("store", 41) == ()
    assert call("stored") == (42,)

    # A struct with a dynamic array of structs; the event it emits, read with the event's entry.
    describe, walked = abi_entry(abi, "describe"), abi_entry(abi, "Walked", "event")
    values, events = evm_call_events(harness, app, abi_signature(describe), (("walk", [(1, 2), (5, -6)]),),
                                     tuple(abi_type(output) for output in describe["outputs"]))
    assert values == ("walk", 2, (5, -6))
    assert [event[:32] for event in events] == [keccak256(abi_signature(walked).encode())]
    assert decode([abi_type(field) for field in walked["inputs"]], events[0][32:]) == ("walk", (5, -6))

    # A custom error: the selector of its entry, then the arguments ARC-4-encoded.
    refused = abi_entry(abi, "Refused", "error")
    failed = evm_call_result(harness, app, abi_signature(abi_entry(abi, "fail")), (5,), reverts=True)
    assert failed.revert_data[:4] == evm_selector(abi_signature(refused))
    body = arc4.ABIType.from_string("(" + ",".join(abi_type(field) for field in refused["inputs"]) + ")")
    assert body.decode(failed.revert_data[4:]) == [5, "no"]
