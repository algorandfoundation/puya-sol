"""Collection never resets LocalNet; serve requests have one deadline."""

from __future__ import annotations

import subprocess
import sys
import threading
import time
from types import SimpleNamespace

import importlib.util
from pathlib import Path

from . import puya_serve

# The suite's root conftest (a bare `import conftest` may find a nested one).
_spec = importlib.util.spec_from_file_location(
    "semantic_root_conftest", Path(__file__).resolve().parents[1] / "conftest.py")
conftest = importlib.util.module_from_spec(_spec)
_spec.loader.exec_module(conftest)


def _config(collectonly: bool):
    return SimpleNamespace(option=SimpleNamespace(collectonly=collectonly))


def test_collect_only_never_applies_the_reset_policy(monkeypatch):
    calls = []
    monkeypatch.setattr(conftest, "_maybe_reset_localnet", calls.append)
    monkeypatch.setattr(conftest, "_xdist_reset_checked", False)
    items = [object()] * 3237
    conftest.pytest_collection_finish(SimpleNamespace(config=_config(True), items=items))
    conftest.pytest_xdist_node_collection_finished(SimpleNamespace(config=_config(True)), ["t"] * 3237)
    assert calls == []
    conftest.pytest_collection_finish(SimpleNamespace(config=_config(False), items=items))
    assert calls == [3237]


def test_request_deadline_covers_a_blocked_write():
    client = puya_serve._ServeClient()
    # A live child that never reads stdin: a 1 MB request fills the pipe.
    child = subprocess.Popen([sys.executable, "-c", "import time; time.sleep(60)"],
                             stdin=subprocess.PIPE, stdout=subprocess.PIPE)
    client._proc = child
    client._ensure_started = lambda: True
    result = []
    worker = threading.Thread(
        target=lambda: result.append(client.request("compile", {"pad": "x" * (1 << 20)}, 0.1)),
        daemon=True)
    start = time.monotonic()
    worker.start()
    worker.join(5)
    try:
        assert not worker.is_alive(), "request blocked past its deadline"
        assert result == [None]
        assert time.monotonic() - start < 5
        assert child.poll() is not None  # the server was killed
        assert client.request("compile", {}, 0.1) is None  # and stays dead
    finally:
        if child.poll() is None:
            child.kill()


def test_compile_timeout_reaps_the_whole_process_group(tmp_path):
    import os
    import pytest
    from .compile import run_reaped
    pid_file = tmp_path / "grandchild.pid"
    script = f"sleep 60 & echo $! > {pid_file}; wait"
    start = time.monotonic()
    with pytest.raises(subprocess.TimeoutExpired):
        run_reaped(["sh", "-c", script], timeout=0.5, env=dict(os.environ))
    assert time.monotonic() - start < 10
    grandchild = int(pid_file.read_text())
    deadline = time.monotonic() + 5
    while time.monotonic() < deadline:
        try:
            os.kill(grandchild, 0)
        except ProcessLookupError:
            return
        time.sleep(0.05)
    os.kill(grandchild, 9)
    raise AssertionError("a grandchild outlived the compile timeout")
