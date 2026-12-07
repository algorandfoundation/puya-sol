"""Yul call value and variable-length raw logs share existing AVM conventions."""
import importlib

import pytest

from framework import as_int


@pytest.fixture(params=[True], ids=["via-ir"])
def app(harness, request):
    return harness.compile_and_deploy(
        "puyasolRegression/contracts/yul_value_logs.sol", "YulValueLogs",
        via_yul_behavior=request.param)


def test_callvalue_matches_msg_value(harness, app):
    # Accepted divergence: microAlgos, a warning and no --allow-divergence.
    log = (harness.out_dir / "puya-sol.log").read_text()
    assert "[allowed AVM adaptation: msg.value]" in log and "unapproved" not in log
    for amount in (0, 1, 300_000):
        result = harness.call(app, "value()", payment_wei=amount)
        assert tuple(map(as_int, result.abi_return)) == (amount, amount, amount + 7)


def test_all_log_topics_and_dynamic_payloads(harness, app, monkeypatch):
    # Revert simulations normally relax log limits to collect diagnostic data.
    call_module = importlib.import_module("framework.call")
    request = call_module.SimulateRequest
    monkeypatch.setattr(call_module, "SimulateRequest",
                        lambda **kwargs: request(**(kwargs | {"allow_more_logs": False})))
    first = 2**255 + 17
    for topics in range(5):
        prefix = b"".join(n.to_bytes(32, "big") for n in [first, 2, 3, 4][:topics])
        for data in (b"", b"\x00\xff\x01", bytes(range(256)), b"x" * (1024 - 32 * topics)):
            result = harness.call(app, "payload(bytes,uint256,uint256)", data, topics, first)
            assert result.logs == [prefix + data]
        assert harness.call(app, "payload(bytes,uint256,uint256)",
                            b"x" * (1025 - 32 * topics), topics, first,
                            expect_revert="logs").reverted


def test_log_ranges_expand_memory_and_skip_empty_offsets(harness, app):
    for topics in range(5):
        prefix = b"".join(n.to_bytes(32, "big") for n in range(1, topics + 1))
        for offset, length, expected in ((200, 33, 256), (4095, 2, 4128), (2**256 - 1, 0, 96)):
            result = harness.call(app, "range(uint256,uint256,uint256)", offset, length, topics)
            assert result.logs[0] == prefix + bytes(length)
            assert as_int(result.abi_return) == expected


def test_log_operands_evaluated_once_right_to_left(harness, app):
    result = harness.call(app, "order()")
    assert result.logs[0] == b"".join(n.to_bytes(32, "big") for n in (11, 22, 33, 44))
    assert as_int(result.abi_return) == 432156
