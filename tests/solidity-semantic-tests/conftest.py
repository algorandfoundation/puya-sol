"""Pytest fixtures for the puya-sol semantic test suite.

Architecture:
  framework/      — shared library (compile, deploy, call, harness).
  tests/<cat>/    — Solidity test fixtures + a single test_<cat>.py per category.

This conftest exposes a `harness` fixture: each test gets a fresh output
directory, a per-test Harness, and shares one session-scoped LocalNet
client + funded dispenser account.

To run:
    pytest tests/                       # everything
    pytest tests/smoke                  # one category
    pytest tests/smoke -k alignment     # one test
    pytest -n 8 tests/                  # parallel via pytest-xdist
"""
from __future__ import annotations

import os
import shlex
import sys
import shutil
from pathlib import Path

import pytest

from framework import Harness
from framework.localnet import LocalNet
from framework.paths import OUT_DIR


@pytest.fixture(scope="session")
def localnet() -> LocalNet:
    return LocalNet()


@pytest.fixture
def harness(localnet: LocalNet, request: pytest.FixtureRequest):
    """Per-test Harness with a fresh output directory.

    The output dir is named after the nodeid so collisions don't happen
    even with parallel xdist workers (`-n auto`).
    """
    nodeid = request.node.nodeid.replace("/", "_").replace("::", "_").replace("[", "_").replace("]", "_")
    test_out = OUT_DIR / nodeid
    if test_out.exists():
        shutil.rmtree(test_out, ignore_errors=True)
    h = Harness(localnet, test_out)
    yield h
    # Keep out dir on failure for post-mortem; clean on pass.
    rep_call = getattr(request.node, "rep_call", None)
    if rep_call is not None and rep_call.passed:
        h.cleanup()


# A non-strict xfail mark is for behaviour that is purposely unsupported (abicoder v1), and tests under one may pass by
# accident. passes-under-xfail.txt lists the ones that do; the report hook below fails a listed test that fails and
# an unlisted one that passes, so neither changes unseen.
PASSES_UNDER_XFAIL = Path(__file__).with_name("passes-under-xfail.txt")
_passes_under_xfail: frozenset[str] | None = None


def _listed_as_passing(item) -> bool:
    global _passes_under_xfail
    if _passes_under_xfail is None:
        _passes_under_xfail = frozenset(line.strip() for line in PASSES_UNDER_XFAIL.read_text().splitlines()
                                        if line.strip() and not line.startswith("#"))
    here = Path(__file__).parent
    if not Path(item.path).is_relative_to(here):
        return False
    return f"{Path(item.path).relative_to(here).as_posix()}::{item.nodeid.split('::', 1)[1]}" in _passes_under_xfail


def _check_pass_under_xfail(item, call, rep) -> None:
    """Applies passes-under-xfail.txt to the call report of a test under a non-strict xfail mark."""
    mark = item.get_closest_marker("xfail")
    if rep.when != "call" or not hasattr(rep, "wasxfail") or mark is None or mark.kwargs.get("strict", False):
        return
    listed = _listed_as_passing(item)
    if rep.passed and not listed:
        message = f"passes under its non-strict xfail mark, but {PASSES_UNDER_XFAIL.name} does not list it"
    elif rep.skipped and listed:
        failure = call.excinfo.getrepr(style="short") if call.excinfo else ""
        message = f"{PASSES_UNDER_XFAIL.name} lists it as passing under its non-strict xfail mark, but it failed\n{failure}"
    else:
        return
    rep.outcome, rep.longrepr = "failed", message
    del rep.wasxfail


# Capture per-test outcome so the harness fixture can decide whether to
# preserve the output dir for debugging.
@pytest.hookimpl(tryfirst=True, hookwrapper=True)
def pytest_runtest_makereport(item, call):
    outcome = yield
    rep = outcome.get_result()
    _check_pass_under_xfail(item, call, rep)
    setattr(item, f"rep_{rep.when}", rep)


def pytest_sessionstart(session):
    """Drop compile-cache entries of other compiler builds (framework.compile.evict_stale_entries): each rebuild
    used to leave every earlier entry on disk for good. Once per run (not per xdist worker);
    PUYA_SOL_CACHE_KEEP_STALE=1 keeps them, for runs that alternate between two compiler binaries."""
    if os.environ.get("PYTEST_XDIST_WORKER") or os.environ.get("PUYA_SOL_CACHE_KEEP_STALE") == "1":
        return
    from framework.compile import evict_stale_entries
    removed = evict_stale_entries()
    if removed:
        print(f"compile cache: removed {removed} entries of other compiler builds", file=sys.stderr)


def pytest_configure(config):
    """Pre-register per-category markers so filtering with `-m cat_smoke` works
    without the PytestUnknownMarkWarning noise."""
    from framework.paths import TESTS_DIR
    for d in TESTS_DIR.iterdir():
        if d.is_dir():
            config.addinivalue_line("markers", f"cat_{d.name}: tests under tests/{d.name}/")
    config.addinivalue_line("markers", "needs_promotion(reason): the test is about memory promotion itself, or needs "
                            "the size or opcode budget of the promoted program; skipped when the suite runs with "
                            "--no-memory-promotion in PUYA_SOL_EXTRA_ARGS (the by-reference lane)")
    config.addinivalue_line("markers", "one_program(reason): the test is about the one program of a contract with a "
                            "deferred constructor (it ends the construction itself, reads that program, or compares "
                            "it with the pair); skipped when the suite runs with --creation-runtime-separation in "
                            "PUYA_SOL_EXTRA_ARGS")


# Auto-reset thresholds (see pytest_collection_finish): a collection at least
# this large is a "full-suite-ish" run…
_LOCALNET_RESET_AUTO_THRESHOLD = 300
# …but the reset itself costs ~100 s (docker restart + cold algod), while the
# ledger only grows ~25 MB / ~7.5k rounds per full run — so only reset once the
# ledger has actually aged. ~50k rounds ≈ 6-7 full runs of accumulation; the
# measured death spiral (2.1 GB ledger, +600 s/run) took dozens of runs.
_LOCALNET_RESET_ROUND_THRESHOLD = 50_000


def _localnet_last_round() -> int | None:
    """Current round of the local algod via REST (algokit default port/token);
    None if unreachable."""
    import json, urllib.request
    try:
        req = urllib.request.Request(
            "http://localhost:4001/v2/status",
            headers={"X-Algo-API-Token": "a" * 64},
        )
        with urllib.request.urlopen(req, timeout=5) as resp:
            return int(json.load(resp).get("last-round", 0))
    except Exception:
        return None


def _reset_localnet(reason: str) -> None:
    import subprocess
    try:
        r = subprocess.run(
            ["algokit", "localnet", "reset"],
            capture_output=True, text=True, timeout=180,
        )
        if r.returncode != 0:
            print(f"[localnet-reset] failed (rc={r.returncode}): {r.stderr[:200]}",
                  flush=True)
        else:
            print(f"[localnet-reset] OK ({reason})", flush=True)
    except FileNotFoundError:
        print("[localnet-reset] algokit not on PATH; skipped", flush=True)
    except subprocess.TimeoutExpired:
        print("[localnet-reset] timed out; continuing on the old ledger", flush=True)


def _maybe_reset_localnet(n: int) -> None:
    """Apply the reset policy to a run of n collected tests (see below)."""
    import os
    flag = os.environ.get("PUYASOL_LOCALNET_RESET")
    # A private node (PUYASOL_ALGOD_PORT) is not algokit's to reset.
    if os.environ.get("PUYASOL_ALGOD_PORT"):
        return
    if flag == "0":
        return
    if flag == "1":
        _reset_localnet(f"forced by env; {n} tests collected")
        return
    if flag is None and n >= _LOCALNET_RESET_AUTO_THRESHOLD:
        rounds = _localnet_last_round()
        if rounds is None or rounds >= _LOCALNET_RESET_ROUND_THRESHOLD:
            _reset_localnet(
                f"auto: {n} tests, ledger at round {rounds} >= {_LOCALNET_RESET_ROUND_THRESHOLD}")
        else:
            print(f"[localnet-reset] skipped: ledger young (round {rounds} < "
                  f"{_LOCALNET_RESET_ROUND_THRESHOLD})", flush=True)


def pytest_collection_finish(session):
    """Reset the algokit localnet before large runs (default-on).

    A long-lived localnet accumulates rounds/apps/boxes — a multi-day ledger
    measured 2.1 GB and made identical full-suite runs drift from ~7 min to
    ~17 min (every simulate/confirm scans the growing state). Resetting keeps
    the app-id space small and run timings comparable.

    Policy (PUYASOL_LOCALNET_RESET):
      "1"   → always reset, any run size.
      "0"   → never reset.
      unset → reset automatically when the collected run is large
              (>= _LOCALNET_RESET_AUTO_THRESHOLD tests) AND the ledger has
              aged past _LOCALNET_RESET_ROUND_THRESHOLD rounds. A young
              localnet skips the ~100 s reset entirely; an aged one pays it
              once and recovers the fast floor. Small selections never reset.

    Under pytest-xdist the controller never collects (this hook does not run
    there) and workers must not reset under each other, so the controller
    applies the policy in pytest_xdist_node_collection_finished instead.
    Collection alone (--collect-only) never resets.
    """
    if hasattr(session.config, "workerinput") or session.config.option.collectonly:
        return
    _maybe_reset_localnet(len(getattr(session, "items", []) or []))


_xdist_reset_checked = False


@pytest.hookimpl(optionalhook=True)
def pytest_xdist_node_collection_finished(node, ids):
    """xdist controller: the first worker's collection, before scheduling."""
    global _xdist_reset_checked
    config = getattr(node, "config", None)
    if config is not None and config.option.collectonly:
        return
    if not _xdist_reset_checked:
        _xdist_reset_checked = True
        _maybe_reset_localnet(len(ids))


def pytest_collection_modifyitems(config, items):
    """Tag tests by category for filtering with -m cat_<name>; in the by-reference lane skip what needs promotion."""
    lane = shlex.split(os.environ.get("PUYA_SOL_EXTRA_ARGS", ""))
    by_reference, separated = "--no-memory-promotion" in lane, "--creation-runtime-separation" in lane
    for item in items:
        if by_reference and (marker := item.get_closest_marker("needs_promotion")):
            item.add_marker(pytest.mark.skip(reason="needs memory promotion: " + (marker.args[0] if marker.args else "")))
        if separated and (marker := item.get_closest_marker("one_program")):
            item.add_marker(pytest.mark.skip(reason="about the one program: " + (marker.args[0] if marker.args else "")))
        parts = item.nodeid.split("/")
        if "tests" in parts:
            idx = parts.index("tests")
            if idx + 1 < len(parts):
                category = parts[idx + 1]
                item.add_marker(getattr(pytest.mark, f"cat_{category}"))
