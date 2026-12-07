"""The executed opcode costs of the replay steps: a call's cost from the oracle's per-app costs, the rows a step's
output gives, and the committed table's round trip and comparison (tests/sizes/costs.py)."""
import importlib.util
import json
import sys
from pathlib import Path

import pytest

from lanes import program_cost

HERE = Path(__file__).resolve().parent
spec = importlib.util.spec_from_file_location("costs", HERE.parents[1] / "tests" / "sizes" / "costs.py")
costs = importlib.util.module_from_spec(spec)
sys.modules["costs"] = costs
spec.loader.exec_module(costs)


def test_a_call_costs_the_programs_of_every_app_but_the_harness():
    response = {"app_costs": [{"app": 8001, "cost": 40}, {"app": 9001, "cost": 700}, {"app": 100004, "cost": 25}]}
    assert program_cost(response, {8001}) == 725
    assert program_cost(response, {8001, 9001}) == 25
    assert program_cost({"app_costs": []}, {9001}) == 0


def test_a_response_without_app_costs_has_no_cost():
    assert program_cost({"result": "ACCEPT"}, set()) is None


def test_an_accepted_call_without_a_cost_is_an_error(tmp_path):
    path = tmp_path / "avm_results.json"
    path.write_text(json.dumps({"costs": {"0": {"sig": "f()", "result": "ACCEPT", "cost": None}}}))
    with pytest.raises(SystemExit, match="no app_costs"):
        costs.extract("case", path, "case/x")


def test_a_refused_call_has_no_cost(tmp_path):
    path = tmp_path / "avm_results.json"
    path.write_text(json.dumps({"costs": {"deploy": {"sig": "deploy", "result": "ACCEPT", "cost": 11},
                                          "0": {"sig": "f()", "result": "PANIC", "cost": None}}}))
    assert costs.extract("case", path, "case/x") == [("case/x", "deploy", "ACCEPT", "11", "deploy"),
                                                    ("case/x", "0", "PANIC", "-", "f()")]


def test_the_table_reads_back_what_it_wrote_in_call_order(tmp_path):
    rows = {("case/x", "10"): ("ACCEPT", "5", "g(uint256)"), ("case/x", "2"): ("ACCEPT", "7", "f()"),
            ("case/x", "deploy"): ("ACCEPT", "11", "deploy"), ("univ2", "3.pre0"): ("FAIL", "9", "-")}
    path = tmp_path / "table.txt"
    path.write_text(costs.render(rows))
    assert costs.read_rows(path) == rows
    calls = [line.split()[1] for line in path.read_text().splitlines() if not line.startswith("#")]
    assert calls == ["deploy", "2", "10", "3.pre0"]


def test_the_comparison_reports_costlier_and_cheaper_calls():
    old = {("cctp1", "a:1"): ("ACCEPT", "100", "f()"), ("cctp1", "a:2"): ("ACCEPT", "100", "f()")}
    new = {("cctp1", "a:1"): ("ACCEPT", "130", "f()"), ("cctp1", "a:2"): ("ACCEPT", "90", "f()")}
    changed, text = costs.compare(old, new)
    assert changed
    assert "200 -> 220 opcodes (+20)" in text and "costlier 1 (+30" in text and "cheaper 1 (-10" in text
    assert costs.compare(old, old)[0] is False
