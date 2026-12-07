"""--storage-hash sha256: slot derivation hashes with sha256 instead of keccak256.

Values behave as under keccak slots; only the slot numbers (and so the box names)
change. Assembly that computes storage slots assumes keccak and is refused.
"""
import base64
import hashlib

import pytest
from algosdk import account, encoding

from framework.compile import CompileError, compile_sol

SOURCE = "puyasolRegression/contracts/storage_hash_sha256.sol"
FLAGS = ["--storage-hash", "sha256"]


def test_sha256_slots_round_trip(harness):
    app = harness.deploy(harness.compile(SOURCE, extra_args=FLAGS), "Sha256Storage")
    _, who = account.generate_account()
    harness.call(app, "set(address)", who)
    assert harness.call(app, "get(address)", who).abi_return == [7, 9, 12, 52, 3, 3, 39, 38]
    # balances[who] (slot 0) lives at sha256(who ++ slot 0): in the page box named by that slot with its low 6
    # bits cleared.
    entry = int.from_bytes(hashlib.sha256(encoding.decode_address(who) + bytes(32)).digest(), "big")
    boxes = harness.localnet.algod.application_boxes(app.app_id).get("boxes", [])
    names = {base64.b64decode(box["name"]) for box in boxes}
    assert (entry & ~63).to_bytes(32, "big") in names


def test_yul_parameters_passed_numbers_are_fixed_slots(harness):
    """Values from solc 0.8.38 on py-evm, the same with both generators: slots 0 and 1 are a and b."""
    app = harness.deploy(harness.compile("puyasolRegression/contracts/storage_hash_sha256_yul_parameters.sol",
                                         extra_args=FLAGS), "Sha256YulParameterSlots")
    harness.call(app, "write(uint256,uint256)", 5, 7)
    assert [harness.call(app, f"{name}()").abi_return for name in ("a", "b")] == [5, 7]
    assert harness.call(app, "read()").abi_return == [5, 7]


def test_computed_assembly_slots_are_refused(tmp_path):
    source = tmp_path / "asm_slot.sol"
    source.write_text("pragma solidity ^0.8.20; contract C { uint[] xs; "
                      "function f(uint k) external { assembly { mstore(0, k) sstore(keccak256(0, 0x20), 1) } } }")
    with pytest.raises(CompileError, match="--storage-hash sha256 cannot be used here"):
        compile_sol(source, tmp_path / "out", extra_args=FLAGS)


@pytest.mark.parametrize("body", [
    "function f(uint256 pick) external { assembly { let slot := BASE if pick { slot := add(BASE, 1) } sstore(slot, 1) } }",
    "function f(uint256 at) external { assembly { let slot := at sstore(slot, 1) } }",
    "function f(uint256 key) external { assembly { mstore(0, key) let slot := keccak256(0, 0x20) sstore(slot, 1) } }",
    "function f(uint256 at) external { assembly { function w(s, v) { sstore(s, v) } w(BASE, 1) w(at, 1) } }",
], ids=["assigned-twice", "run-time-value", "hashed", "yul-parameter-run-time-value"])
def test_a_slot_local_that_is_not_a_constant_is_refused(tmp_path, body):
    """A Yul local names a slot known at compile time only when it is assigned once, from constants
    (test_yul_constant_slot_alias); any other local is a computed slot."""
    source = tmp_path / "asm_slot_local.sol"
    source.write_text("pragma solidity ^0.8.20; contract C { uint256 constant BASE = 100; " + body + " }")
    with pytest.raises(CompileError, match="--storage-hash sha256 cannot be used here"):
        compile_sol(source, tmp_path / "out", extra_args=FLAGS)
