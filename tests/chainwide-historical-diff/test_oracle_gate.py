"""Oracle-lane gate: coverage buckets, replay floors, selftest.check()
and byte-exact hex observables. Offline: synthetic reports only."""
import json
import sys
from pathlib import Path

sys.path.insert(0, str(Path(__file__).resolve().parent))

import ci_oracle_lane as lane  # noqa: E402
import selftest  # noqa: E402
from differ import _obs_equal  # noqa: E402


def _report(replayed, **findings):
    return {"replayed": replayed, "findings": findings,
            "counts": {k: len(v) for k, v in findings.items()}}


def test_clean_case_passes(tmp_path):
    assert lane.gate("pol", _report(21), tmp_path) == []


def test_replay_floor(tmp_path):
    assert lane.gate("pol", _report(20), tmp_path) == ["pol: replayed 20 < floor 21"]
    assert lane.gate("newcase", _report(0), tmp_path)  # unknown tag: at least one txn


def test_coverage_buckets_gated(tmp_path):
    rep = _report(245, storage_maps_uncompared=[{"maps": ["_x"]}])
    assert lane.gate("eul", rep, tmp_path) == [
        "eul: coverage storage_maps_uncompared=1 > 0"]
    rep = _report(245, probe_platform_limits=[{"probe": 3}])
    assert lane.gate("eul", rep, tmp_path)


def test_coverage_allowance_is_a_ceiling(tmp_path, monkeypatch):
    monkeypatch.setitem(lane.COVERAGE_ALLOW, "vanry", {"storage_blind_slots": 3})
    ok = _report(9, storage_blind_slots=[{"slots": 3}])
    assert lane.gate("vanry", ok, tmp_path) == []
    grew = _report(9, storage_blind_slots=[{"slots": 4}])
    assert lane.gate("vanry", grew, tmp_path) == [
        "vanry: coverage storage_blind_slots=4 > 3"]
    monkeypatch.delitem(lane.COVERAGE_ALLOW, "vanry")
    assert lane.gate("vanry", ok, tmp_path) == ["vanry: coverage storage_blind_slots=3 > 0"]


def _selftest_case(tmp_path, avm_maps):
    full = {name: {str(i): i for i in range(want)}
            for name, want in selftest.EXPECT.items()}
    (tmp_path / "evm_results.json").write_text(json.dumps({"storage": {"maps": full}}))
    (tmp_path / "avm_results.json").write_text(json.dumps({"storage": {"maps": avm_maps(full)}}))
    return tmp_path


def test_selftest_check_runs(tmp_path):
    good = _selftest_case(tmp_path, lambda m: m)
    assert lane.gate("selftest", _report(17), good) == []
    short = _selftest_case(tmp_path, lambda m: {**m, "ckpts": {}})
    assert "selftest.check() failed (1)" in lane.gate("selftest", _report(17), short)[0]


def test_selftest_missing_results_fails(tmp_path):
    assert "selftest.check() failed" in lane.gate("selftest", _report(17), tmp_path)[0]


def test_hex_compared_as_bytes():
    assert not _obs_equal("0x01", "0x0001")            # length kept
    assert not _obs_equal("0x", "0x00")
    assert not _obs_equal(["0x00ab"], ["0xab"])
    assert _obs_equal("?0xAB", "0xab")                  # marker and case dropped
    # address width: a 32-byte word with 12 zero high bytes == its 20-byte form
    addr = "11" * 20
    assert _obs_equal("0x" + addr, "?0x" + "00" * 12 + addr)
    assert not _obs_equal("0x" + addr, "0x" + "00" * 11 + addr)


def test_hex_vs_int_stays_numeric():
    assert _obs_equal("0x" + "00" * 31 + "01", 1)
    assert _obs_equal([3], ["0x03"])
    assert not _obs_equal("0x02", 1)
    assert not _obs_equal("0x01", True)
