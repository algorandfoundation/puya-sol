"""Serve diagnostics are authoritative only while they match the one-shot CLI.

Known-bad AWSTs go through both `puya serve` and the one-shot `puya` CLI;
exit status and diagnostic lines must agree. Then the harness path: an
expect-compile-error source raises the same CompileError in the default
mode (serve decides) and in the one-shot reference mode, and a source that
compiles leaves the output folder of the driver's one-shot run.
"""

from __future__ import annotations

import json
import os
import re
import shutil
import subprocess
from pathlib import Path

import pytest

from . import compile as compile_module
from . import puya_serve
from .paths import COMPILER, PUYA

_ANSI = re.compile(r"\x1b\[[0-9;]*m")
_LEVEL_LINE = re.compile(r"(^|\s)(warning|error|critical): ")
_ROOT = Path(__file__).resolve().parents[1]
_SELF_CALLSUB = _ROOT / "tests/freeFunctions/contracts/free_namesake_contract_function.sol"
_FAMILY = ("contract Child { function one() external pure returns (uint64) { return 1; } }\n"
           "contract Parent { function make() external returns (address) { return address(new Child()); } }\n")
_ARITH = ("contract C {\n"
          "  function f(uint64 a) external pure returns (uint64) { return a + 7; }\n"
          "  function g(uint64 a) external pure returns (uint64) { return a * 9; }\n"
          "}\n")

pytestmark = pytest.mark.skipif(
    not COMPILER.exists() or puya_serve._DISABLED,
    reason="needs the puya-sol binary and the serve path")


def _diagnostics(text: str) -> list[str]:
    return [line for line in _ANSI.sub("", text).splitlines() if _LEVEL_LINE.search(line)]


def _frontend(source: Path, out: Path) -> None:
    env = {k: v for k, v in os.environ.items() if k != "PYTHONPATH"}
    run = subprocess.run([str(COMPILER), "--source", str(source), "--output-dir", str(out), "--no-puya"],
                         capture_output=True, text=True, env=env, timeout=120)
    assert run.returncode == 0, run.stdout + run.stderr


def _patch_constants(out: Path, values: dict[str, int]) -> int:
    """Make IntegerConstants out of range for their uint64 type (puya: error)."""
    awst = json.loads((out / "awst.json").read_text())
    patched = 0

    def walk(node):
        nonlocal patched
        if isinstance(node, dict):
            if node.get("_type") == "IntegerConstant" and str(node.get("value")) in values:
                node["value"] = values[str(node["value"])]
                patched += 1
            for value in node.values():
                walk(value)
        elif isinstance(node, list):
            for value in node:
                walk(value)

    walk(awst)
    (out / "awst.json").write_text(json.dumps(awst))
    return patched


def _bad_awsts(tmp_path: Path) -> list[Path]:
    critical = tmp_path / "critical"
    _frontend(_SELF_CALLSUB, critical)  # critical: callsub to its own first instruction
    source = tmp_path / "arith.sol"
    source.write_text(_ARITH)
    one_error = tmp_path / "one_error"
    _frontend(source, one_error)
    assert _patch_constants(one_error, {"7": 2**64 + 5}) == 1
    two_errors = tmp_path / "two_errors"
    _frontend(source, two_errors)
    assert _patch_constants(two_errors, {"7": 2**64 + 5, "9": 2**70}) == 2
    return [critical, one_error, two_errors]


def test_serve_diagnostics_match_the_one_shot_cli(tmp_path):
    env = {k: v for k, v in os.environ.items() if k != "PYTHONPATH"}
    for out in _bad_awsts(tmp_path):
        cli = subprocess.run([str(PUYA), "--awst", str(out / "awst.json"),
                              "--options", str(out / "options.json")],
                             capture_output=True, text=True, env=env, cwd=Path.cwd(), timeout=120)
        served = puya_serve.compile_via_server(out, timeout=120)
        assert cli.returncode != 0, out.name
        assert served.status == "diagnostic", (out.name, served)
        assert served.exit_code == cli.returncode, out.name
        expected = _diagnostics(cli.stdout + cli.stderr)
        assert expected and _diagnostics(served.text) == expected, out.name


@pytest.fixture
def private_cache(tmp_path, monkeypatch):
    cache = tmp_path / "cache"
    monkeypatch.setattr(compile_module, "CACHE_DIR", cache)
    monkeypatch.setattr(compile_module, "_BACKEND_CACHE_DIR", cache / "backend")


def _compile_error(source: Path, out: Path) -> compile_module.CompileError:
    with pytest.raises(compile_module.CompileError) as error:
        compile_module.compile_sol(source, out)
    return error.value


def test_harness_error_is_the_same_in_both_modes(tmp_path, monkeypatch, private_cache):
    before = puya_serve.STATS["oneshot_fallbacks"]
    served = _compile_error(_SELF_CALLSUB, tmp_path / "served")
    assert puya_serve.STATS["oneshot_fallbacks"] == before  # serve decided alone
    monkeypatch.setattr(puya_serve, "_ONESHOT_DIAGNOSTICS", True)
    reference = _compile_error(_SELF_CALLSUB, tmp_path / "reference")
    assert puya_serve.STATS["oneshot_fallbacks"] == before + 1
    assert str(served) == str(reference) == "puya-sol exited 3: error: puya exited with code: 2"
    assert _diagnostics(served.stderr) == _diagnostics(reference.stderr)
    assert "jump 'callsub' to start of same instruction cannot be encoded" in served.stderr


def _files(out: Path) -> dict[str, bytes]:
    """Every file of an output folder but the log, which the manifest does not cover."""
    return {str(path.relative_to(out)): path.read_bytes()
            for path in sorted(out.rglob("*")) if path.is_file() and path.name != "puya-sol.log"}


def test_served_compile_leaves_the_folder_of_a_one_shot_run(tmp_path, private_cache):
    """The server compiles and `puya-sol --finish-backend` finishes the folder: every file, the manifest and the
    list of box-provisioned children included, has the bytes the one-shot run writes to the same path."""
    source = tmp_path / "family.sol"
    source.write_text(_FAMILY)
    out, flags = tmp_path / "out", ["--child-programs-via-box"]
    compiled, fallbacks = puya_serve.STATS["compiled"], puya_serve.STATS["oneshot_fallbacks"]
    compile_module.compile_sol(source, out, extra_args=flags)
    assert puya_serve.STATS["compiled"] == compiled + 1 and puya_serve.STATS["oneshot_fallbacks"] == fallbacks
    served = _files(out)
    assert json.loads(served["artifact-manifest.json"])["phase"] == "backend-complete"
    assert json.loads(served["artifact-manifest.json"])["childPrograms"] == ["Child"]
    shutil.rmtree(out)
    env = {k: v for k, v in os.environ.items() if k != "PYTHONPATH"}
    one_shot = subprocess.run(
        compile_module._puya_sol_cmd(source, [source], out, None, [], None, None, None, str(PUYA), flags),
        capture_output=True, text=True, env=env, cwd=Path.cwd(), timeout=120)
    assert one_shot.returncode == 0, one_shot.stdout + one_shot.stderr
    assert _files(out) == served
