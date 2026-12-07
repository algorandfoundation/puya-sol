"""The long-running oracle process (lanes.ServedOracle): one process answers a line per request, a crash or a
timeout is reported with its stderr, the next request starts a new process, and a binary without `--serve` is
recognised from its build info."""
import json
import sys

import pytest

from lanes import ServedOracle, oracle_serves

FAKE = f"""#!{sys.executable}
import json, sys, time
if sys.argv[1:] == ["--build-info"]:
    print(json.dumps({{"serve": True}})); sys.exit(0)
for line in sys.stdin:
    request = json.loads(line)
    if request.get("crash"):
        print("the oracle broke", file=sys.stderr); sys.exit(3)
    if request.get("hang"):
        time.sleep(30)
    print(json.dumps({{"echo": request["n"]}}), flush=True)
"""


@pytest.fixture
def fake_oracle(tmp_path):
    path = tmp_path / "avmoracle"
    path.write_text(FAKE)
    path.chmod(0o755)
    return path


def test_one_process_answers_every_request(fake_oracle):
    oracle = ServedOracle(fake_oracle, timeout=10)
    assert [json.loads(oracle.ask(json.dumps({"n": n})))["echo"] for n in range(5)] == list(range(5))
    assert oracle.starts == 1
    oracle.close()


def test_a_crash_is_reported_and_the_next_request_starts_a_new_process(fake_oracle):
    oracle = ServedOracle(fake_oracle, timeout=10)
    oracle.ask(json.dumps({"n": 1}))
    with pytest.raises(RuntimeError, match="exited 3: the oracle broke"):
        oracle.ask(json.dumps({"crash": True}))
    assert json.loads(oracle.ask(json.dumps({"n": 2})))["echo"] == 2
    assert oracle.starts == 2
    oracle.close()


def test_a_request_without_an_answer_times_out(fake_oracle):
    oracle = ServedOracle(fake_oracle, timeout=1)
    with pytest.raises(RuntimeError, match="timed out"):
        oracle.ask(json.dumps({"hang": True}))
    oracle.close()


def test_a_binary_serves_only_when_its_build_info_says_so(fake_oracle, tmp_path):
    assert oracle_serves(fake_oracle)
    old = tmp_path / "old"
    old.write_text(f"#!{sys.executable}\nimport json\nprint(json.dumps({{'source_digest': 'x'}}))\n")
    old.chmod(0o755)
    assert not oracle_serves(old)
    assert not oracle_serves(tmp_path / "missing")
