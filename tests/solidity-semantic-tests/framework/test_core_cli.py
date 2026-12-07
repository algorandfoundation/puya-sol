"""CLI cancellation, import identity and backend completion regressions."""

import ctypes
import json
import os
import re
import select
import signal
import subprocess
import sys
import time

import pytest

from .paths import COMPILER, PUYA, PUYA_SOL_ROOT


def command(tmp_path, backend=None):
    source = tmp_path / "C.sol"
    source.write_text("pragma solidity ^0.8.20; contract C {}")
    return [str(COMPILER), "--source", str(source), "--output-dir", str(tmp_path / "out"),
            "--log-level", "error", "--no-output-logs",
            *(["--puya-path", str(backend)] if backend else ["--no-puya"])]


@pytest.mark.parametrize("stop", [signal.SIGINT, signal.SIGTERM, signal.SIGHUP, signal.SIGQUIT])
def test_cli_cancellation_reaps_backend_group(tmp_path, stop):
    if not sys.platform.startswith("linux"):
        pytest.skip("Linux process/subreaper regression")
    libc = ctypes.CDLL(None)
    previous = ctypes.c_int()
    assert libc.prctl(37, ctypes.byref(previous), 0, 0, 0) == 0
    assert libc.prctl(36, 1, 0, 0, 0) == 0
    backend = tmp_path / "backend"
    backend.write_text("#!/usr/bin/env python3\nimport os, signal\n"
                       "child = os.fork()\n"
                       "if child: print(os.getpid(), child, flush=True)\n"
                       "while True: signal.pause()\n")
    backend.chmod(0o755)
    process = subprocess.Popen(command(tmp_path, backend), stdout=subprocess.PIPE,
                               stderr=subprocess.PIPE, text=True, start_new_session=True)
    parent = child = None
    try:
        # the backend's output comes through the compiler's stderr
        assert select.select([process.stderr], [], [], 30)[0], "backend did not start"
        parent, child = map(int, process.stderr.readline().split())
        assert os.getpgid(parent) == parent
        os.killpg(process.pid, stop)
        assert process.wait(timeout=10) == 128 + stop
        with pytest.raises(ProcessLookupError):
            os.kill(parent, 0)
        deadline = time.monotonic() + 5
        while time.monotonic() < deadline:
            reaped, status = os.waitpid(child, os.WNOHANG)
            if reaped:
                assert os.WIFSIGNALED(status) and os.WTERMSIG(status) == signal.SIGKILL
                child = None
                break
            time.sleep(0.01)
        assert child is None, "backend descendant survived cancellation"
    finally:
        if process.poll() is None:
            os.killpg(process.pid, signal.SIGKILL)
            process.wait(timeout=10)
        if parent:
            try:
                os.killpg(parent, signal.SIGKILL)
            except ProcessLookupError:
                pass
        for pid in (parent, child):
            if pid:
                try:
                    os.waitpid(pid, 0)
                except ChildProcessError:
                    pass
        libc.prctl(36, previous.value, 0, 0, 0)


def test_cli_rejects_backend_without_arc56(tmp_path):
    backend = tmp_path / "backend"
    backend.write_text("#!/usr/bin/env python3\nimport pathlib, sys\n"
                       "out = pathlib.Path(sys.argv[sys.argv.index('--awst') + 1]).parent\n"
                       "for suffix in ('.approval.bin', '.clear.bin', '.approval.teal', '.clear.teal'):\n"
                       "    (out / ('C' + suffix)).write_bytes(b'fresh')\n")
    backend.chmod(0o755)
    result = subprocess.run(command(tmp_path, backend), capture_output=True, text=True, timeout=30)
    assert result.returncode == 3, result.stderr          # the backend left incomplete artifacts
    assert "arc56.json" in result.stderr
    assert json.loads((tmp_path / "out/artifact-manifest.json").read_text())["phase"] == "frontend-ready"


@pytest.mark.parametrize("code", [1, 2])
@pytest.mark.parametrize("level", ["0", "2"])
def test_cli_names_an_internal_error_of_the_backend(tmp_path, code, level):
    """Puya exits with 2 on an internal error and with 1 on an error in the program."""
    backend = tmp_path / "backend"
    backend.write_text(f"#!/bin/sh\nexit {code}\n")
    backend.chmod(0o755)
    args = command(tmp_path, backend)
    args[args.index("--log-level") + 1] = "info"
    result = subprocess.run([*args, "--optimization-level", level], capture_output=True, text=True, timeout=30)
    assert result.returncode != 0
    named = "the backend stopped on an internal error" in result.stderr
    lower = "a lower --optimization-level" in result.stderr
    assert (named, lower) == (code == 2, code == 2 and level != "0"), result.stderr


def test_import_alias_keeps_local_event(tmp_path):
    args = command(tmp_path)
    (tmp_path / "I.sol").write_text("pragma solidity ^0.8.20; interface I { event E(uint value); }")
    (tmp_path / "C.sol").write_text('pragma solidity ^0.8.20; import {I as J} from "./I.sol"; '
                                  'contract I {} contract C is I { event E(uint value); '
                                  'function f() external { emit E(7); } }')
    result = subprocess.run(args, capture_output=True, text=True, timeout=30)
    assert result.returncode == 0, result.stderr


def test_shared_awst_and_immutability_match_pinned_backend(tmp_path):
    args = command(tmp_path)
    (tmp_path / "C.sol").write_text("pragma solidity ^0.8.20; contract C { "
        "function f(uint[] memory a) public pure returns(uint[] memory, uint) { return (a, a.length); } }")
    result = subprocess.run(args, capture_output=True, text=True, timeout=30)
    assert result.returncode == 0, result.stderr
    script = r'''
import copy, json, sys
from puya.awst.serialize import awst_from_json, awst_to_json, get_converter
from puya.awst import wtypes
raw = json.load(open(sys.argv[1]))
definitions, references, tuples = {}, set(), []
def gather(value):
    if isinstance(value, dict):
        if '_$%!#ID' in value:
            assert value['_$%!#ID'] not in definitions
            definitions[value['_$%!#ID']] = value
        if '_$%!#REF' in value: references.add(value['_$%!#REF'])
        if value.get('_type') in ('WTuple', 'ARC4Tuple', 'ARC4Struct'): tuples.append(value)
        for child in value.values(): gather(child)
    elif isinstance(value, list):
        for child in value: gather(child)
gather(raw)
assert references and references <= definitions.keys()
assert tuples and any(not item['immutable'] for item in tuples)
for item in tuples:
    assert get_converter().structure(copy.deepcopy(item), wtypes.WType).immutable == item['immutable']
def expand(value):
    if isinstance(value, dict):
        if '_$%!#REF' in value: return expand(definitions[value['_$%!#REF']])
        return {key: expand(child) for key, child in value.items() if key != '_$%!#ID'}
    if isinstance(value, list): return [expand(child) for child in value]
    return value
compact = awst_from_json(json.dumps(raw))
expanded = awst_from_json(json.dumps(expand(raw)))
assert awst_to_json(compact) == awst_to_json(expanded)
'''
    result = subprocess.run([str(PUYA.parent / "python"), "-c", script, str(tmp_path / "out/awst.json")],
                            capture_output=True, text=True, timeout=30)
    assert result.returncode == 0, result.stderr


def test_output_ir_directory_is_published_and_replaced(tmp_path):
    """Puya writes one file per IR stage into `<Contract>.ir/`: each is a manifest record, and a second compile into
    the same output directory replaces them."""
    args = [*command(tmp_path, PUYA), "--output-ir"]
    for _ in range(2):
        result = subprocess.run(args, capture_output=True, text=True, timeout=300)
        assert result.returncode == 0, result.stderr
        manifest = json.loads((tmp_path / "out/artifact-manifest.json").read_text())
        assert manifest["phase"] == "backend-complete"
        listed = sorted(a["path"] for a in manifest["files"] if a["role"] == "backend-ir")
        assert listed and listed == sorted("C.ir/" + p.name for p in (tmp_path / "out/C.ir").iterdir())


def test_cli_output_exit_statuses_and_help(tmp_path):
    """A run prints its warnings, errors and a line per program built, all on stderr; the backend's lines go there
    and into puya-sol.log. A usage error exits 2 without the whole usage, a failed backend 3. --help has sections."""
    source = tmp_path / "C.sol"
    source.write_text("pragma solidity ^0.8.20;\n"
                      "contract C { function f() external pure returns (uint256) { return 1; } }")
    out = tmp_path / "out"
    built = subprocess.run([str(COMPILER), "--source", str(source), "--output-dir", str(out),
                            "--puya-path", str(PUYA)], capture_output=True, text=True, timeout=300)
    assert built.returncode == 0, built.stderr
    assert built.stdout == ""
    assert "built C: approval " in built.stderr and "Parsing and type-checking" not in built.stderr
    failed = subprocess.run([str(COMPILER), "--source", str(source), "--output-dir", str(out), "--puya-path",
                             "/bin/false"], capture_output=True, text=True, timeout=300)
    assert failed.returncode == 3, failed.stderr
    for arguments, text in ((["--no-such-option"], "Unknown option: --no-such-option"),
                            (["--output-dir", str(out)], "--source is required"),
                            (["--source", str(source)], "--puya-path is required"),
                            (["--source", str(source), "--puya-path", str(tmp_path / "none")],
                             f"--puya-path {tmp_path / 'none'}: not an executable file"),
                            (["--source", str(source), "--no-puya", "--import-path", str(tmp_path / "none")],
                             f"--import-path {tmp_path / 'none'}: no such directory")):
        usage = subprocess.run([str(COMPILER), *arguments], capture_output=True, text=True, timeout=60)
        assert usage.returncode == 2 and text in usage.stderr, usage.stderr
        assert "Usage:" not in usage.stdout + usage.stderr
    shown = subprocess.run([str(COMPILER), "--help"], capture_output=True, text=True, timeout=60)
    assert shown.returncode == 0
    for section in ("Input and output:", "ABI and wire format:", "Acknowledging divergences:", "Experimental:"):
        assert section in shown.stdout


def test_help_and_the_reference_pages_list_the_same_options():
    """--help groups the options as the CLI reference page does, in its order, and leaves none outside a group;
    the divergence names it accepts are the ones the two reference pages describe."""
    shown = subprocess.run([str(COMPILER), "--help"], capture_output=True, text=True, timeout=60).stdout
    groups, title = {}, None
    for line in shown.splitlines():
        if re.fullmatch(r"\S.*:", line):
            title = line[:-1]
            groups[title] = []
        elif option := re.match(r"  (--[a-z0-9-]+)", line):
            groups[title].append(option[1])
    reference = PUYA_SOL_ROOT / "docs" / "src" / "content" / "docs" / "reference"
    documented, names, heading = {}, [], None
    for line in (reference / "cli.md").read_text().splitlines():
        if line.startswith("## "):
            heading = line[3:]
        elif row := re.match(r"\| `(--[a-z0-9-]+)", line):
            documented.setdefault(heading, []).append(row[1])
        elif heading == "Acknowledging divergences" and line.startswith("| `"):
            names += re.findall(r"`([a-z0-9-]+)`", line.split("|")[1])
    # The CLI reference describes --allow-divergence by its table of names.
    assert groups.pop("Acknowledging divergences") == ["--allow-divergence"]
    assert groups == documented
    accepted = re.search(r"Valid names: (.*)", shown)[1].split(", ")
    section = (reference / "options.md").read_text().split("\n## Acknowledging divergences\n")[1].split("\n## ")[0]
    explained = re.findall(r"^- `([a-z0-9-]+)`:", section, re.M)
    assert sorted(accepted) == sorted(names) == sorted(explained)
