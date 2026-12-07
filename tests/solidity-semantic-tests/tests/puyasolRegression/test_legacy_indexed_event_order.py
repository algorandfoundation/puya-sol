"""The arguments of an `emit` under each code generator.

solc's legacy code generator evaluates the indexed arguments first, from the last to the first, and makes the topic of
each one where it evaluates it: an indexed array, struct, string or byte string is hashed before any other argument
runs. The other arguments follow in order and are encoded after all of them ran. Via-IR evaluates every argument in
source order and hashes and encodes afterwards. The fixture's functions emit one event each, whose arguments change
what another one reads; 17 of the 18 log differently under the two generators.

Expectations: the logs solc 0.8.38 gave on an EVM, per code generator. Under `--events evm` the program's log is
those topics and data. An ARC-28 event carries the same values in declared order, an indexed array, struct, string
or byte string as the value that solc hashed.
"""
from algosdk import abi
from Crypto.Hash import keccak
from eth_abi import decode

from framework.dual import dual_call
from framework.evm import evm_call_events, words

SOURCE = "puyasolRegression/contracts/legacy_indexed_event_order.sol"

ARRAY, PAIR = "uint256[]", "(uint256,uint256)"
WORD, TOPIC = ("uint256", False), ("uint256", True)
# The event each function emits: whether it has a signature topic, its parameters as (ABI type, indexed), and the
# values an indexed parameter of a reference type has before and after the other argument ran.
EVENTS = {
    "memoryArrayCall": (True, [(ARRAY, True), WORD], ([1], [9])),
    "memoryArrayVariable": (True, [(ARRAY, True), WORD], ([1], [9])),
    "memoryArrayLast": (True, [WORD, (ARRAY, True)], ([1], [9])),
    "memoryBlob": (True, [("bytes", True), WORD], (b"\x01\x02", b"\x09\x02")),
    "storageText": (True, [("string", True), WORD], ("ab", "abcdef")),
    "storageTextTwice": (True, [("string", True), ("string", False), WORD], ("ab", "abcdef")),
    "storageRecord": (True, [(PAIR, True), WORD], ((1, 2), (50, 2))),
    "storageArray": (True, [(ARRAY, True), WORD], ([1], [1, 7])),
    "storageArrayLast": (True, [WORD, (ARRAY, True)], ([1], [1, 7])),
    "two": (True, [TOPIC, TOPIC, WORD], ()),
    "three": (True, [TOPIC, TOPIC, TOPIC], ()),
    "mixed": (True, [WORD, TOPIC, WORD, TOPIC], ()),
    "unnamed": (False, [TOPIC, TOPIC, WORD], ()),
    "plain": (True, [WORD, WORD, WORD], ()),
    "named": (True, [TOPIC, TOPIC, WORD], ()),
    "namedMixed": (True, [WORD, TOPIC, WORD, TOPIC], ()),
    "readThenStep": (True, [TOPIC, TOPIC, WORD], ()),
    "stepThenRead": (True, [WORD, TOPIC, WORD, TOPIC], ()),
}

# What solc gives for each function: its result, and its log (topics, then data) under the legacy generator and
# under via-IR.
SOLC = (
    ("memoryArrayCall", 9, words(0x9388a0288fe9a6e55a6867452a533bfe08f63c39d31a0fdd2bae62fc7c7ffa74,
     0xb10e2d527612073b26eecdfd717e6a320cf44b4afac2b0732d9fcbe2b7fa0cf6, 5),
     words(0x9388a0288fe9a6e55a6867452a533bfe08f63c39d31a0fdd2bae62fc7c7ffa74,
     0x6e1540171b6c0c960b71a7020d9f60077f6af931a8bbf590da0223dacf75c7af, 5)),
    ("memoryArrayVariable", 9, words(0x9388a0288fe9a6e55a6867452a533bfe08f63c39d31a0fdd2bae62fc7c7ffa74,
     0xb10e2d527612073b26eecdfd717e6a320cf44b4afac2b0732d9fcbe2b7fa0cf6, 5),
     words(0x9388a0288fe9a6e55a6867452a533bfe08f63c39d31a0fdd2bae62fc7c7ffa74,
     0x6e1540171b6c0c960b71a7020d9f60077f6af931a8bbf590da0223dacf75c7af, 5)),
    ("memoryArrayLast", 9, words(0x41f7745a765dbc647f60f8c7233eb7ce8ac3c8ff73e86a99314147a31040eee8,
     0xb10e2d527612073b26eecdfd717e6a320cf44b4afac2b0732d9fcbe2b7fa0cf6, 5),
     words(0x41f7745a765dbc647f60f8c7233eb7ce8ac3c8ff73e86a99314147a31040eee8,
     0x6e1540171b6c0c960b71a7020d9f60077f6af931a8bbf590da0223dacf75c7af, 5)),
    ("memoryBlob", 9, words(0x892fce949fb3d8099630fb0848a2e73d63fd0cb82987a3ab24b1c4116a5b838f,
     0x22ae6da6b482f9b1b19b0b897c3fd43884180a1c5ee361e1107a1bc635649dda, 5),
     words(0x892fce949fb3d8099630fb0848a2e73d63fd0cb82987a3ab24b1c4116a5b838f,
     0x78f581a39545d5726970f5dab82edae4ffd4ad27310f2ce2e2ca884fb35337c5, 5)),
    ("storageText", 6, words(0xdb5b6148ab635764a0474280c34e5ae0a431f98e85f09b0967246bdb5ab565c2,
     0x67fad3bfa1e0321bd021ca805ce14876e50acac8ca8532eda8cbf924da565160, 5),
     words(0xdb5b6148ab635764a0474280c34e5ae0a431f98e85f09b0967246bdb5ab565c2,
     0xacd0c377fe36d5b209125185bc3ac41155ed1bf7103ef9f0c2aff4320460b6df, 5)),
    ("storageTextTwice", 6, words(0x7d0840038ad9db1c1c8acf6ac35f978dc41bc843888a8638fa1f5d8deff96cab,
     0x67fad3bfa1e0321bd021ca805ce14876e50acac8ca8532eda8cbf924da565160, 64, 5, 6, "abcdef"),
     words(0x7d0840038ad9db1c1c8acf6ac35f978dc41bc843888a8638fa1f5d8deff96cab,
     0xacd0c377fe36d5b209125185bc3ac41155ed1bf7103ef9f0c2aff4320460b6df, 64, 5, 6, "abcdef")),
    ("storageRecord", 50, words(0x787209db7eb601f312cb16d83e9b7daa918d3a3d9d10728d636d1412bcbd37ec,
     0xe90b7bceb6e7df5418fb78d8ee546e97c83a08bbccc01a0644d599ccd2a7c2e0, 5),
     words(0x787209db7eb601f312cb16d83e9b7daa918d3a3d9d10728d636d1412bcbd37ec,
     0x6d00efa09a7071d855bc5fb7d93921fbf02f2c4e3992802f2a9b08050cf48ea8, 5)),
    ("storageArray", 2, words(0x9388a0288fe9a6e55a6867452a533bfe08f63c39d31a0fdd2bae62fc7c7ffa74,
     0xb10e2d527612073b26eecdfd717e6a320cf44b4afac2b0732d9fcbe2b7fa0cf6, 5),
     words(0x9388a0288fe9a6e55a6867452a533bfe08f63c39d31a0fdd2bae62fc7c7ffa74,
     0xb39221ace053465ec3453ce2b36430bd138b997ecea25c1043da0c366812b828, 5)),
    ("storageArrayLast", 2, words(0x41f7745a765dbc647f60f8c7233eb7ce8ac3c8ff73e86a99314147a31040eee8,
     0xb10e2d527612073b26eecdfd717e6a320cf44b4afac2b0732d9fcbe2b7fa0cf6, 5),
     words(0x41f7745a765dbc647f60f8c7233eb7ce8ac3c8ff73e86a99314147a31040eee8,
     0xb39221ace053465ec3453ce2b36430bd138b997ecea25c1043da0c366812b828, 5)),
    ("two", 3, words(0x7d1f620812c8cf6efd18a8097ca0dbbc37d73fb5a71c1459433c0e4e6a9df999, 2, 1, 3),
     words(0x7d1f620812c8cf6efd18a8097ca0dbbc37d73fb5a71c1459433c0e4e6a9df999, 1, 2, 3)),
    ("three", 3, words(0xd3d2405dd719b971a7f9b4e0a312db1f22d361f171f71c9870c715833392b52b, 3, 2, 1),
     words(0xd3d2405dd719b971a7f9b4e0a312db1f22d361f171f71c9870c715833392b52b, 1, 2, 3)),
    ("mixed", 4, words(0xaeab8ec7ff23dd99e45c086a425632ecc34d13c64ea3fd108b64e5efe730dd36, 2, 1, 3, 4),
     words(0xaeab8ec7ff23dd99e45c086a425632ecc34d13c64ea3fd108b64e5efe730dd36, 2, 4, 1, 3)),
    ("unnamed", 3, words(2, 1, 3), words(1, 2, 3)),
    ("plain", 3, words(0xb2fdfed9f817d89929e867a993331c9ae15ae9144df3be0f34dc12287b809e71, 1, 2, 3),
     words(0xb2fdfed9f817d89929e867a993331c9ae15ae9144df3be0f34dc12287b809e71, 1, 2, 3)),
    ("named", 3, words(0x7d1f620812c8cf6efd18a8097ca0dbbc37d73fb5a71c1459433c0e4e6a9df999, 2, 1, 3),
     words(0x7d1f620812c8cf6efd18a8097ca0dbbc37d73fb5a71c1459433c0e4e6a9df999, 3, 2, 1)),
    ("namedMixed", 4, words(0xaeab8ec7ff23dd99e45c086a425632ecc34d13c64ea3fd108b64e5efe730dd36, 2, 1, 3, 4),
     words(0xaeab8ec7ff23dd99e45c086a425632ecc34d13c64ea3fd108b64e5efe730dd36, 3, 1, 4, 2)),
    ("readThenStep", 2, words(0x7d1f620812c8cf6efd18a8097ca0dbbc37d73fb5a71c1459433c0e4e6a9df999, 1, 1, 2),
     words(0x7d1f620812c8cf6efd18a8097ca0dbbc37d73fb5a71c1459433c0e4e6a9df999, 0, 1, 2)),
    ("stepThenRead", 2, words(0xaeab8ec7ff23dd99e45c086a425632ecc34d13c64ea3fd108b64e5efe730dd36, 0, 0, 1, 2),
     words(0xaeab8ec7ff23dd99e45c086a425632ecc34d13c64ea3fd108b64e5efe730dd36, 1, 2, 1, 2)),
)


def in_place(kind, value):
    """solc's in-place encoding of an indexed argument of a reference type, which the topic is the hash of."""
    if kind in ("string", "bytes"):
        return value.encode() if isinstance(value, str) else value
    return b"".join(word.to_bytes(32, "big") for word in value)


def logged_values(function, log):
    """The values of the event's parameters in declared order, read from solc's log (topics, then data)."""
    signed, parameters, candidates = EVENTS[function]
    topics = [kind for kind, indexed in parameters if indexed]
    indexed_words = [log[32 * i:32 * (i + 1)] for i in range(signed + len(topics))][signed:]
    data = iter(decode([kind for kind, indexed in parameters if not indexed], log[32 * (signed + len(topics)):]))
    values = []
    for kind, indexed in parameters:
        if not indexed:
            values.append(next(data))
        elif kind == "uint256":
            values.append(int.from_bytes(indexed_words.pop(0), "big"))
        else:
            topic = indexed_words.pop(0)
            (hashed,) = [value for value in candidates
                         if keccak.new(digest_bits=256, data=in_place(kind, value)).digest() == topic]
            values.append(hashed)
    return values


def arc28_fields(function, log):
    """The fields of the ARC-28 record that carries the values of solc's log."""
    kinds = [kind.replace("bytes", "byte[]") for kind, _ in EVENTS[function][1]]
    return abi.ABIType.from_string("(" + ",".join(kinds) + ")").encode(logged_values(function, log))


def deployed(harness, via_ir, profile):
    return harness.compile_and_deploy(
        SOURCE, "LegacyIndexedEventOrder", via_yul_behavior=via_ir,
        extra_args=["--contract-abi", profile, *(["--events", "evm"] if profile == "evm" else [])])


def test_results(harness, via_ir, profile):
    app = deployed(harness, via_ir, profile)
    for function, result, _, _ in SOLC:
        assert dual_call(harness, app, profile, function + "()") == (result,), function


def test_evm_logs(harness, via_ir):
    app = deployed(harness, via_ir, "evm")
    wrong = []
    for function, _, *logs in SOLC:
        _, events = evm_call_events(harness, app, function + "()")
        if events != (logs[via_ir],):
            wrong.append((function, [event.hex() for event in events], logs[via_ir].hex()))
    assert not wrong, wrong


def test_arc28_events(harness, via_ir):
    app = deployed(harness, via_ir, "arc4")
    wrong = []
    for function, _, *logs in SOLC:
        expected = arc28_fields(function, logs[via_ir])
        # An ARC-28 record is the event's selector and its fields; an anonymous event has no selector.
        records = [record[4 if EVENTS[function][0] else 0:] for record in harness.call(app, function + "()").logs]
        if expected not in records:
            wrong.append((function, [record.hex() for record in records], expected.hex()))
    assert not wrong, wrong
