"""A reference-typed operand is read after the last sibling
argument that runs code — solc's codegen order for events, errors, tuples, abi.*, internal,
external and struct-constructor arguments."""
import pytest
from framework import as_int
from framework.dual import invoke
from framework.revert import Check

FIXTURE = "puyasolRegression/contracts/reference_operand_order.sol"


def _first_byte(result) -> bytes:
    data = bytes(result.abi_return)
    return data[:1]


@pytest.mark.parametrize("method", ["viaAbiEncode()", "viaInternal()", "viaStruct()"])
def test_reference_read_after_mutating_sibling(harness, method):
    app = harness.compile_and_deploy(FIXTURE, "RefOrder")
    assert _first_byte(harness.call(app, method)) == b"X"


def test_reference_read_after_mutating_sibling_external(harness):
    peer = harness.compile_and_deploy(FIXTURE, "Peer")
    app = harness.compile_and_deploy(FIXTURE, "RefOrder")
    address = peer.app_id.to_bytes(32, "big")
    assert invoke(harness, app, "arc4", "viaExternal(address)", [address], ("bytes1",)) == (b"X",)


def test_storage_reference_read_last(harness):
    """ABI payloads read a storage reference after every argument ran."""
    app = harness.compile_and_deploy(FIXTURE, "RefOrder")
    logs = harness.call(app, "viaEventStorage()").logs
    assert any((7).to_bytes(32, "big") in log for log in logs), [log.hex() for log in logs]
    reverted = harness.call(app, "viaErrorStorage()", expect_revert=Check('ErrS'))
    assert reverted.reverted and (7).to_bytes(32, "big") in reverted.revert_data, reverted.revert_data
    assert harness.call(app, "viaTupleStorage()").abi_return[0][0] == 7
    assert as_int(harness.call(app, "viaAbiEncodeStorage()").abi_return) == 7
    peer = harness.compile_and_deploy(FIXTURE, "PeerS")
    address = peer.app_id.to_bytes(32, "big")
    assert invoke(harness, app, "arc4", "viaExternalStorage(address)", [address]) == (8,)


def test_event_payload_read_last(harness):
    app = harness.compile_and_deploy(FIXTURE, "RefOrder")
    logs = harness.call(app, "viaEvent()").logs
    assert any(b"Xbc" in log for log in logs), [log.hex() for log in logs]


def test_error_payload_read_last(harness):
    app = harness.compile_and_deploy(FIXTURE, "RefOrder")
    reverted = harness.call(app, "viaError()", expect_revert=Check('Err'))
    assert reverted.reverted and b"Xbc" in reverted.revert_data, reverted.revert_data


def test_tuple_return_reads_last(harness):
    app = harness.compile_and_deploy(FIXTURE, "RefOrder")
    assert harness.call(app, "viaTuple()").abi_return[0] == "Xbc"


def test_storage_push_copies_at_push(harness):
    """A storage copy happens at the push, so the later mutation does not reach storage."""
    app = harness.compile_and_deploy(FIXTURE, "RefOrder")
    assert _first_byte(harness.call(app, "viaStoragePush()")) == b"a"


@pytest.mark.parametrize("via_ir, expected", [(True, 8), (False, 2)], ids=["via-ir", "legacy"])
def test_internal_call_storage_argument_conversion_time(harness, via_ir, expected):
    """IR codegen converts a storage argument after every argument ran (endVisit);
    legacy converts each argument as it is evaluated."""
    artifacts = harness.compile(FIXTURE, via_yul_behavior=via_ir)
    app = harness.deploy(artifacts, "RefOrder")
    assert as_int(harness.call(app, "viaInternalStorage()").abi_return) == expected
