"""A memory object is read, or copied, when solc reads or copies it.

A memory variable that nothing else names was held as one AVM value, and as an operand of a struct constructor, an
inline array, an external call, `try`, `new`, an event or an error it was copied into memory where it stood: a later
operand of the same consumer that wrote the variable came after the copy. `c.firstS(TimingPair(a, a[0] = 5))` gave
5 where solc gives 505, `c.firstB(b, b[0] = 0x41)` 65 where solc gives 65065, and the event and the error carried the
old element. What a memory operand refers to, a variable too, is now in memory whenever another operand of the same
consumer runs code.

A public library function lowered in place gets an object of its own for each memory argument (solc calls it by
DELEGATECALL), and a struct constructor or an inline array was taken as that object, though its members are the
caller's objects: after `bumpStruct(Wrapped(a))` wrote `w.xs[0] = 99` the caller's `a[0]` was 99 where solc keeps 1,
and `member(Wrapped(a))`, which returns `w.xs`, returned the caller's array. Such an argument is copied now; a fresh
object that holds no pointer is still passed as it is.

A storage array assigned to a memory destination, or returned beside other components, is copied where solc copies
it: via-IR after the destination's index ran, legacy where the source is evaluated, and a returned tuple's component
after every component ran. The free-memory pointer shows when the copy ran. These two calls gave solc's values
before the change too; they keep the order now that no condition decides it.

A string literal or a `bytes` constant over 4,096 bytes was one bytes constant, which the backend refuses ("bytes
constant exceeds stack size limits"): it is now created in memory a piece at a time.

Expected values are solc 0.8.38's on py-evm with the library deployed and linked, the same on both pipelines except
where a test says otherwise. Events and errors are checked under `--contract-abi evm --events evm`; a custom error's
body is ARC-4 encoded there (a documented difference, wire-conventions.md).
"""
import pytest
from eth_abi import encode

from framework.dual import dual_call
from framework.evm import evm_call_result
from framework.values import evm_selector, keccak256
from framework.revert import Check, Panic

SOURCE = "puyasolRegression/contracts/memory_copy_timing.sol"
CALL = {"extra_fee": 200_000, "budget_pool": 12}

CONSUMED = (  # signature, solc's value
    ("structToCall()", 505),
    ("structToStorage()", 505),
    ("structPushed()", 505),
    ("inlineArrayToCall()", 500),
    ("bytesToCall()", 65065),
    ("bytesToTry()", 65065),
    ("bytesToNew()", 65065),
    ("bytesMemberToCall()", 65065),
    ("alone()", 65066),
    ("writtenFirst()", 505),
)
LIBRARY = (  # signature, solc's values
    ("viaStruct()", (1, 1)),
    ("viaInlineArray()", (1, 1)),
    ("viaStructBig()", (200, 1)),
    ("viaInlineArrayBig()", (200, 1)),
    ("viaStructAliased()", (1, 1)),
    ("viaMemberResultBig()", (44, 1)),
    ("viaPlain()", (200, 1)),
    ("viaResultBig()", (44, 1)),
)


def deploy(harness, via_ir, profile, name, setup=None, extra=()):
    artifacts = harness.compile(SOURCE, via_yul_behavior=via_ir, extra_args=["--contract-abi", profile, *extra])
    app = harness.deploy(artifacts, name, extra_funding_microalgos=30_000_000)
    if setup:
        dual_call(harness, app, profile, setup, (), (), **CALL)
    return app


def test_operands_are_read_when_the_consumer_runs(harness, via_ir, profile, call_values):
    app = deploy(harness, via_ir, profile, "CopyTiming", "mk()")
    for signature, value in CONSUMED:
        assert dual_call(harness, app, profile, signature, (), **CALL) == (value,), signature
    assert call_values(app, "structReturned()", (), ["(uint256[],uint256)"]) == [[[5], 5]]


def test_event_and_error_payloads_carry_the_later_write(harness, via_ir):
    app = deploy(harness, via_ir, "evm", "CopyTiming", "mk()", ["--events", "evm"])
    logged = evm_call_result(harness, app, "structEvent()", (), **CALL).logs
    pair = keccak256(b"PairLogged((uint256[],uint256))") + encode(["(uint256[],uint256)"], [([5], 5)])
    assert pair in logged, [log.hex() for log in logged]
    logged = evm_call_result(harness, app, "bytesEvent()", (), **CALL).logs
    pair = keccak256(b"BytesLogged(bytes,bytes1)") + encode(["bytes", "bytes1"], [b"\x41\x00", b"\x41"])
    assert pair in logged, [log.hex() for log in logged]  # solc: b = 0x4100
    # The struct's ARC-4 encoding ends with its array's length and element: (34, 5, [5]).
    word = lambda value: value.to_bytes(32, "big")
    data = evm_call_result(harness, app, "structError()", (), reverts=Check('PairFailed'), **CALL).revert_data
    assert data[:4] == evm_selector("PairFailed((uint256[],uint256))"), data.hex()
    assert data.endswith((34).to_bytes(2, "big") + word(5) + (1).to_bytes(2, "big") + word(5)), data.hex()
    # `bytes` ends the body with its length and its bytes.
    data = evm_call_result(harness, app, "bytesError()", (), reverts=Check('BytesFailed'), **CALL).revert_data
    assert data[:4] == evm_selector("BytesFailed(bytes,bytes1)") and data.endswith(b"\x00\x02\x41\x00"), data.hex()


def test_library_arguments_are_the_callees_own(harness, via_ir, profile):
    app = deploy(harness, via_ir, profile, "FreshAlias")
    for signature, values in LIBRARY:
        assert dual_call(harness, app, profile, signature, (), ("uint256", "uint256"), **CALL) == values, signature


def test_storage_source_is_copied_when_solc_copies_it(harness, via_ir, profile, call_values):
    app = deploy(harness, via_ir, profile, "HeldStorageSource", "init()")
    # via-IR indexes first and then copies (m[0]); legacy copies first, and the index the copy moved is out of
    # bounds (solc: Panic 0x32).
    if via_ir:
        assert dual_call(harness, app, profile, "indexAfterSource()", (), **CALL) == (2,)
    else:
        dual_call(harness, app, profile, "indexAfterSource()", (), reverts=Panic(0x32), **CALL)
    assert call_values(app, "tupleAfterSource()", (), ["uint256[]", "uint256"]) == [[1, 2], 0]


BIG = 5200  # bytes: more than one AVM value (4,096) holds


def big_source():
    """A 5,200-byte literal (byte i is the digit i % 10) as a memory variable's initial value, as a struct member and
    as a constant's initializer, one program each. Each `read()` returns the length and the bytes at 4,095, 4,096
    (the first of a second piece) and the last one."""
    text = "".join(str(i % 10) for i in range(BIG))

    def probe(d):
        return (f"{d}.length * 1e9 + uint256(uint8({d}[4095])) * 1e6 + uint256(uint8({d}[4096])) * 1e3"
                f" + uint8({d}[{d}.length - 1])")
    read = "    function read() external pure returns (uint256) {{ {} return {}; }}\n"
    return (
        "// SPDX-License-Identifier: MIT\npragma solidity ^0.8.26;\n"
        "contract BigLiteral {\n"
        + read.format(f'string memory s = "{text}";', probe("bytes(s)")) +
        "}\n"
        "contract BigLiteralMember {\n"
        "    struct Holder { string s; }\n"
        + read.format(f'Holder memory h = Holder("{text}");', probe("bytes(h.s)")) +
        "}\n"
        "contract BigConstant {\n"
        f'    bytes constant DATA = hex"{text.encode().hex()}";\n'
        + read.format("bytes memory d = DATA;", probe("d")) +
        "}\n")


@pytest.mark.parametrize("contract", ["BigLiteral", "BigLiteralMember", "BigConstant"])
def test_literal_over_one_value_is_created_in_memory(harness, tmp_path, via_ir, profile, contract):
    source = tmp_path / "big_literal.sol"
    source.write_text(big_source())
    artifacts = harness.compile(source, via_yul_behavior=via_ir, extra_args=["--contract-abi", profile])
    app = harness.deploy(artifacts, contract)
    # solc: 5,200 bytes; '5', '6' and '9' (0x35, 0x36, 0x39) at 4,095, 4,096 and 5,199.
    assert dual_call(harness, app, profile, "read()", (), **CALL) == (5200053054057,)
