"""`examples/counter/` is the contract and the script of the tutorial (getting-started/first-contract.md): the page
shows the two files as they are, and the page's own commands compile, deploy and print what it says.
"""
import os
import re
import subprocess
import sys

from framework.paths import COMPILER, PUYA, PUYA_SOL_ROOT

EXAMPLE = PUYA_SOL_ROOT / "examples" / "counter"
PAGE = PUYA_SOL_ROOT / "docs" / "src" / "content" / "docs" / "getting-started" / "first-contract.md"


def test_the_tutorial_shows_the_example_files():
    page = PAGE.read_text()
    assert "```solidity\n" + (EXAMPLE / "Counter.sol").read_text() + "```" in page
    assert "```python\n" + (EXAMPLE / "deploy.py").read_text() + "```" in page


def test_the_example_runs_as_the_tutorial_says(harness, tmp_path):
    # The page's compile command, from the repository root.
    compiled = subprocess.run([str(COMPILER), "--source", "examples/counter/Counter.sol", "--output-dir",
                               str(tmp_path / "out"), "--puya-path", str(PUYA)],
                              cwd=PUYA_SOL_ROOT, text=True, capture_output=True, timeout=300)
    assert compiled.returncode == 0, compiled.stderr
    listed = {"Counter.approval.teal", "Counter.clear.teal", "Counter.approval.bin", "Counter.clear.bin",
              "Counter.arc56.json", "awst.json", "artifact-manifest.json", "options.json", "puya-sol.log"}
    assert {path.name for path in (tmp_path / "out").iterdir()} == listed

    # The page's script, beside out/, against the node the suite uses.
    node = {"ALGOD_SERVER": "http://localhost", "ALGOD_PORT": os.environ.get("PUYASOL_ALGOD_PORT") or "4001",
            "ALGOD_TOKEN": "a" * 64, "KMD_PORT": os.environ.get("PUYASOL_KMD_PORT") or "4002"}
    ran = subprocess.run([sys.executable, str(EXAMPLE / "deploy.py")], cwd=tmp_path, env={**os.environ, **node},
                         text=True, capture_output=True, timeout=300)
    assert ran.returncode == 0, ran.stderr
    printed = dict(re.findall(r"^(.+?) -> (.+)$", ran.stdout, re.M))
    assert printed["increment(2)"] == "7" and printed["count()"] == "7"
    assert printed["owner()"] == printed["deployer"] and len(printed["deployer"]) == 58
