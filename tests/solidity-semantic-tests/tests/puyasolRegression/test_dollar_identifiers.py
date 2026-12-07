"""`$` in Solidity identifiers: artifact names, a `$` child and library, and exact ARC-28 event names."""

from framework import arc4_event_log, arc4_event_topic, arc4_selector, as_int, lpad

_RETURN = bytes.fromhex("151f7c75")


def _events(result):
    logs = list(result.logs)
    if result.abi_return is not None and logs and logs[-1].startswith(_RETURN):
        logs = logs[:-1]
    return logs


def test_dollar_names_compile_and_run(harness):
    app = harness.compile_and_deploy(
        "puyasolRegression/contracts/dollar_identifiers.sol", contract_name="$Vault")
    result = harness.call(app, "$make(uint256)", 5)
    # The `$` library doubles, its internal helper increments, the `$` child stores it.
    assert as_int(result.abi_return) == 11
    # `$Moved` keeps its name (puya's emit would cut it to `Moved`): its own selector.
    assert _events(result) == [
        arc4_event_log("$Moved(uint256)", [5]),
        arc4_event_log("Moved(uint256)", [6]),
        arc4_selector("$Ping()"),
    ]


def test_dollar_event_selectors_match_their_logs(harness):
    app = harness.compile_and_deploy(
        "puyasolRegression/contracts/dollar_identifiers.sol", contract_name="$Vault")
    result = harness.call(app, "selectors()")
    assert tuple(as_int(x) for x in result.abi_return) == (
        arc4_event_topic("$Moved(uint256)"),
        arc4_event_topic("Moved(uint256)"),
        arc4_event_topic("$Ping()"),
    )
