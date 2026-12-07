"""Encodings of entry calldata bytes/strings (each occurrence at most one 4,096-byte application argument) are
built as one stack value. Expectations: solc 0.8.34 on the EVM."""
from Crypto.Hash import keccak
from eth_abi import encode
from framework import as_bytes

FIXTURE = "puyasolRegression/contracts/entry_arg_concat.sol"
A, B, C = b"\x01\x02", "hey", b"\xff" * 40


def test_entry_arg_concat(harness):
    app = harness.compile_and_deploy(FIXTURE, "EntryArgConcat")
    assert as_bytes(harness.call(app, "cat(byte[],string,byte[])", A, B, C).abi_return) == A + B.encode() + C
    digest = keccak.new(digest_bits=256, data=A + (513).to_bytes(2, "big") + B.encode()).digest()
    assert as_bytes(harness.call(app, "packed(byte[],uint16,string)", A, 513, B).abi_return) == digest
    assert as_bytes(harness.call(app, "encoded(byte[],string)", A, B).abi_return) == encode(["bytes", "string"], [A, B])
    big = bytes(range(200))
    assert as_bytes(harness.call(app, "twice(byte[])", big).abi_return) == big + big[1:] + big
    assert harness.call(app, "joined(string,string)", "ab", "cd").abi_return == "ab-cd"
