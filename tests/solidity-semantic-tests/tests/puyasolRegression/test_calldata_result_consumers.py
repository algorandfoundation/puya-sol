"""A calldata result of an internal call, used where a memory object is needed.

An internal function that returns `bytes calldata`, an array or a struct in calldata hands its caller the
coordinates of the result (offset, length, data). A consumer that needs a memory object reads the coordinates and
gives the value a memory object of its own. A `return f(...)` that forwards such a result into a memory result
held by reference skipped the read and spilled the coordinates as if they were the value: Puya refused the
program (`ARC4Decode.value: expression of WType tuple`). That is every build that holds the result by reference:
with `--no-memory-promotion`, and by default when the result is written or shared.

The calls: the result returned alone, in a tuple, beside a named result and from a three-result callee; assigned
to results, declared, assigned, passed to a parameter that is written, stored into a member, into a struct
constructor, into an array element and into a struct that keeps it, through a conditional, through an internal
function with a memory result, a struct, hashed, ABI-encoded, and a slice.

Before the fix the contract does not compile with `--no-memory-promotion` on either pipeline; the default build
gives solc's values on all 22 calls. Expected values are solc 0.8.38's on py-evm, the same on both pipelines.
"""
from eth_abi import encode

SOURCE = "puyasolRegression/contracts/calldata_result_consumers.sol"
ONE, BYTES, PAIR = ("uint256",), ("bytes",), ("bytes", "uint256[]")
CASES = (  # signature, arguments, returned kinds, solc's values
    ("retOne(bytes)", [bytes.fromhex("0102030405")], BYTES, [b'\x01\x02\x03\x04\x05']),
    ("retArr(uint256[])", [[11, 12, 13]], ('uint256[]',), [[11, 12, 13]]),
    ("retStruct((bytes,uint256))", [[bytes.fromhex("61626364"), 5]], ('(bytes,uint256)',), [[b'abcd', 5]]),
    ("retPair(bytes,uint256)", [bytes.fromhex("0102030405"), 2], PAIR, [b'\x01\x02\x03\x04\x05', [0, 0]]),
    ("retPairNamed(bytes,uint256)", [bytes.fromhex("0102030405"), 2], PAIR, [b'\x01\x02\x03\x04\x05', [0, 0]]),
    ("retThree(uint256[],bytes)", [[11, 12, 13], bytes.fromhex("0102030405")], ('uint256[]', 'uint256', 'bytes'), [[11, 12, 13], 7, b'\x01\x02\x03\x04\x05']),
    ("assignedResults(bytes,uint256)", [bytes.fromhex("0102030405"), 2], PAIR, [b'z\x02\x03\x04\x05', [0, 0]]),
    ("declared(bytes,uint256)", [bytes.fromhex("0102030405"), 2], ONE, [12252]),
    ("declaredOne(uint256[])", [[11, 12, 13]], ONE, [941]),
    ("assigned(uint256[])", [[11, 12, 13]], ONE, [941]),
    ("argument(uint256[])", [[11, 12, 13]], ONE, [91]),
    ("member(bytes)", [bytes.fromhex("0102030405")], ONE, [655]),
    ("constructed(bytes)", [bytes.fromhex("0102030405")], ONE, [6553]),
    ("element(uint256[])", [[11, 12, 13]], ONE, [641]),
    ("held(uint256[])", [[11, 12, 13]], ONE, [841]),
    ("conditional(uint256[],bool)", [[11, 12, 13], True], ONE, [33]),
    ("conditional(uint256[],bool)", [[11, 12, 13], False], ONE, [31]),
    ("viaInner(bytes)", [bytes.fromhex("0102030405")], BYTES, [b'A\x02\x03\x04\x05']),
    ("structLocal((bytes,uint256))", [[bytes.fromhex("61626364"), 5]], ONE, [7664]),
    ("hashed(bytes)", [bytes.fromhex("0102030405")], ('bytes32',), [56778996391734455575707780601858355943863924243786912806594642726362879915764]),
    ("encoded(uint256[])", [[11, 12, 13]], BYTES, [encode(["uint256[]", "uint256"], [[11, 12, 13], 1])]),
    ("slice(bytes)", [bytes.fromhex("0102030405")], BYTES, [b'\x02\x03']),
)


def check(harness, via_ir, profile, call_values, extra=()):
    artifact = harness.compile(SOURCE, via_yul_behavior=via_ir, extra_args=["--contract-abi", profile, *extra])
    app = harness.deploy(artifact, "CalldataResults")
    wrong = []
    for sig, args, kinds, expected in CASES:
        got = call_values(app, sig, args, kinds)
        if got != expected:
            wrong.append((sig, args, got, expected))
    assert not wrong, wrong


def test_a_calldata_result_becomes_a_memory_object(harness, via_ir, profile, call_values):
    check(harness, via_ir, profile, call_values)


def test_with_every_object_held_by_reference(harness, via_ir, profile, call_values):
    check(harness, via_ir, profile, call_values, ["--no-memory-promotion"])
