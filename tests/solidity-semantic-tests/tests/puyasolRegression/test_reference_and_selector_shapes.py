"""Reference, getter and selector shapes."""
from framework import as_int, as_signed_int
from eth_utils import keccak
from framework.revert import Check, Panic, Trap

FIXTURE = "puyasolRegression/contracts/reference_and_selector_shapes.sol"


def _selector(sig: str) -> bytes:
    return keccak(text=sig)[:4]


def test_storage_string_reference_reads_its_content(harness):
    """A `string storage` local as a mapping key, revert payload, event and abi.encode value."""
    app = harness.compile_and_deploy(FIXTURE, "K")
    harness.call(app, "add(string)", "a")
    harness.call(app, "f(uint256)", 0)
    assert as_int(harness.call(app, "g(string)", "a").abi_return) == 1
    reverted = harness.call(app, "r(uint256)", 0, expect_revert=Check('E'))
    assert reverted.reverted and b"a" in reverted.revert_data
    assert any(b"a" in log for log in harness.call(app, "e(uint256)", 0).logs)
    assert b"a" in bytes(harness.call(app, "enc(uint256)", 0).abi_return)


def test_udvt_wrap_sign_extends(harness):
    """`I256.wrap(int8(-1))` is -1, not 2^64-1."""
    app = harness.compile_and_deploy(FIXTURE, "W")
    assert as_signed_int(harness.call(app, "w256(int8)", -1).abi_return) == -1
    assert as_signed_int(harness.call(app, "w128(int8)", -1).abi_return) == -1


def test_chained_reference_assignment_aliases(harness):
    """`a = b = c` and `(a = b)[0] = v` write through one object."""
    app = harness.compile_and_deploy(FIXTURE, "A")
    assert as_int(harness.call(app, "v()").abi_return) == 9
    assert as_int(harness.call(app, "t()").abi_return) == 5


def test_interface_id_includes_public_getter(harness):
    """An abstract contract's interfaceId counts its public getter like a function."""
    app = harness.compile_and_deploy(FIXTURE, "InterfaceIdGetter")
    assert harness.call(app, "same()").abi_return is True


def test_selector_only_call_dispatches(harness):
    """EVM profile: one app arg reaches the route; a zero-argument function runs,
    one with parameters fails on the missing body, an unknown selector runs fallback()."""
    app = harness.compile_and_deploy(FIXTURE, "D", extra_args=["--contract-abi", "evm"])
    # A raw call decodes nothing: the return record is the last log (prefix ++ ABI word).
    assert int.from_bytes(harness.call_raw(app, _selector("zero()")).logs[-1][4:], "big") == 7
    assert harness.call_raw(app, _selector("one(uint256)"), expect_revert=Trap('invalid applicationargs index 1')).reverted
    harness.call_raw(app, _selector("nothing()"))
    assert int.from_bytes(harness.call_raw(app, _selector("hits()")).logs[-1][4:], "big") == 1


def test_one_encoding_per_signed_value(harness):
    """`a + b` and `int8(-2)` log the same bytes for -2."""
    app = harness.compile_and_deploy(FIXTURE, "V")
    logs = harness.call(app, "f(int8,int8)", -1, -1).logs
    events = [log for log in logs if len(log) == 4 + 32]  # A signed field is a uint256 word
    assert len(events) == 2 and events[0] == events[1], [log.hex() for log in logs]
    assert harness.call(app, "g(int8)", -128, expect_revert=Panic(0x11)).reverted
    assert as_signed_int(harness.call(app, "g(int8)", 5).abi_return) == -5
