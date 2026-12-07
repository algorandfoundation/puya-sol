"""An event field follows the return width rule (unsigned widths kept, signed as uint256)."""
import json

SOURCE = "puyasolRegression/contracts/wire_widths.sol"


def test_return_and_event_widths(harness):
    artifacts = harness.compile(SOURCE)
    spec = json.loads((harness.out_dir / "WireWidths.arc56.json").read_text())
    (method,) = [m for m in spec["methods"] if m["name"] == "f"]
    (event,) = spec["events"]
    assert "(" + ",".join(a["type"] for a in event["args"]) + ")" == method["returns"]["type"]
    assert method["returns"]["type"].startswith("(uint256,uint24,uint64,")

    app = harness.deploy(artifacts, "WireWidths")
    result = harness.call(app, "f", -2, 70_000, 2**63, [-1, 5], (-3, 70_001, True), -5, 2**100 + 7)
    # The event logs exactly the bytes the method returns (negative values included).
    event_log, return_log = result.logs[-2], result.logs[-1]
    assert event_log[4:] == return_log[4:]
    assert return_log[4:36] == (2**256 - 2).to_bytes(32, "big")
