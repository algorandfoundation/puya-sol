"""--events evm: an emit logs solc's topics and ABI data (expected values follow the Solidity ABI spec)."""
import json

import pytest
from Crypto.Hash import keccak
from eth_abi import encode

from framework.compile import CompileError
from framework.evm import evm_call_result

SOURCE = "puyasolRegression/contracts/events_evm.sol"


def k(data):
    return keccak.new(digest_bits=256, data=data).digest()


MIXED = (k(b"Mixed(uint256,address,string,int8,string,uint256[])") + encode(["uint256"], [42])
         + encode(["address"], ["0x" + "11" * 20]) + k(b"tag")
         + encode(["int8", "string", "uint256[]"], [-3, "hello", [7, 9]]))
SHAPES = (k(encode(["uint256", "uint256", "uint256"], [1, 2, 3])) + k(encode(["uint64", "bool"], [5, True]))
          + encode(["bytes"], [b"\x01\x02"]))
EMPTY = k(b"Empty()")


def test_evm_profile_logs_solc_events(harness):
    artifacts = harness.compile(SOURCE, extra_args=["--contract-abi", "evm", "--events", "evm"])
    app = harness.deploy(artifacts, "EventsEvm")
    spec = json.loads((harness.out_dir / "EventsEvm.arc56.json").read_text())
    assert not spec.get("events")  # EVM logs are not ARC-28 events
    for signature, arguments, expected in [("mixed(uint256,address)", [42, "0x" + "11" * 20], MIXED),
                                           ("shapes()", [], SHAPES), ("empty()", [], EMPTY)]:
        result = evm_call_result(harness, app, signature, arguments)
        assert expected in result.logs, signature


def test_arc4_profile_opts_in(harness):
    app = harness.compile_and_deploy(SOURCE, "EventsEvm", extra_args=["--events", "evm"])
    assert EMPTY in harness.call(app, "empty()").logs


def test_evm_profile_defaults_to_arc28(harness):
    artifacts = harness.compile(SOURCE, extra_args=["--contract-abi", "evm"])
    app = harness.deploy(artifacts, "EventsEvm")
    import hashlib
    assert hashlib.new("sha512_256", b"Empty()").digest()[:4] in evm_call_result(harness, app, "empty()").logs


def test_flag_value_is_an_error(harness):
    with pytest.raises(CompileError, match="--events must be arc28 or evm"):
        harness.compile(SOURCE, extra_args=["--events", "topics"])


NESTED = "puyasolRegression/contracts/events_evm_nested.sol"
ENTRY = "(address,uint8,bytes4[])"
MIXED_STRUCT = "(string,uint256[2],bytes,int16[])"


def pad(data):
    return data + bytes(-len(data) % 32)


def word(kind, value):
    return encode([kind], [value])


def in_place_entries(entries):
    """solc's in-place encoding of Entry[]: members inline, the selectors' words without a length."""
    return b"".join(word("address", target) + word("uint8", action) + b"".join(word("bytes4", s) for s in selectors)
                    for target, action, selectors in entries)


def test_indexed_nested_dynamic_topics(harness):
    """Indexed arrays and structs holding dynamic data log the keccak of solc's in-place encoding: no offsets or
    lengths, nested bytes/string right-padded to 32 bytes, signed words sign-extended (checked against solc 0.8.37
    on the EVM, legacy and via-IR)."""
    artifacts = harness.compile(NESTED, extra_args=["--contract-abi", "evm", "--events", "evm"])
    app = harness.deploy(artifacts, "EventsEvmNested")
    names = ["", "a" * 31, "b" * 32, "c" * 33]
    result = evm_call_result(harness, app, "names(string[])", [names])
    assert k(b"Names(string[])") + k(b"".join(pad(n.encode()) for n in names)) in result.logs
    result = evm_call_result(harness, app, "namesMemory(string,string)", ["x" * 40, "y"])
    assert k(b"Names(string[])") + k(pad(b"x" * 40) + pad(b"y")) in result.logs

    entries = [("0x" + "11" * 20, 1, [bytes.fromhex("aabbccdd")]), ("0x" + "22" * 20, 3, []),
               ("0x" + "33" * 20, 255, [bytes.fromhex("01020304"), bytes.fromhex("05060708")])]
    result = evm_call_result(harness, app, f"entries({ENTRY}[])", [entries], types=[f"{ENTRY}[]"])
    topic0 = k(f"Entries({ENTRY}[],uint256)".encode())
    assert topic0 + k(in_place_entries(entries)) + word("uint256", 3) in result.logs
    selector = bytes.fromhex("12345678")
    result = evm_call_result(harness, app, "entriesMemory(address,bytes4)", ["0x" + "44" * 20, selector])
    built = [("0x" + "44" * 20, 1, []), ("0x" + "00" * 20, 2, [selector, bytes.fromhex("edcba987")])]
    assert topic0 + k(in_place_entries(built)) + word("uint256", 2) in result.logs

    name, pair, blob, deltas = "nm" * 20, [7, 2**256 - 1], b"\x01" * 33, [-1, 5, -32768]
    result = evm_call_result(harness, app, f"one({MIXED_STRUCT})", [(name, pair, blob, deltas)], types=[MIXED_STRUCT])
    preimage = (pad(name.encode()) + word("uint256", pair[0]) + word("uint256", pair[1]) + pad(blob)
                + b"".join(word("int16", d) for d in deltas))
    assert k(preimage) in result.logs  # anonymous: the topic alone

    pair, cells, signed = [b"", b"\xff" * 64], [[1, 2], [], [255]], [-2, 3]
    result = evm_call_result(harness, app, "grid(bytes[2],uint8[][],int16[])", [pair, cells, signed])
    assert (k(b"Grid(bytes[2],uint8[][],int16[])") + k(pad(pair[0]) + pad(pair[1]))
            + k(b"".join(word("uint8", c) for row in cells for c in row))
            + k(b"".join(word("int16", d) for d in signed))) in result.logs


def test_indexed_nested_dynamic_topics_arc4_profile(harness):
    app = harness.compile_and_deploy(NESTED, "EventsEvmNested", extra_args=["--events", "evm"])
    logs = harness.call(app, "namesMemory(string,string)", "x" * 40, "y").logs
    assert k(b"Names(string[])") + k(pad(b"x" * 40) + pad(b"y")) in logs
