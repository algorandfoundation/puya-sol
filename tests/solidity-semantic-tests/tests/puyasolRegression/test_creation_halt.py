"""Yul return/stop that can run during contract creation is a compile error.

On EVM the constructor is initcode and whatever it returns becomes the deployed code:
`return(p, s)` deploys memory [p, p+s) instead of the contract and `stop()` deploys none, so
every later call finds no functions (legacy and via-IR solc 0.8.34: `f()` returns empty data).
An AVM application's program is set by its create transaction (only an update replaces it); the compiler used to end
creation and deploy the whole contract (`f()` returned 5). The scope is solc's creation call
graph. Halts outside it (runtime-only, never-called Yul functions, public library frames) still
compile; expectations for those are legacy and via-IR solc 0.8.34.
"""
import re
from pathlib import Path

import pytest

from framework import as_int
from framework.compile import CompileError

REFUSED = "puyasolRegression/contracts/creation_halt_refused.sol"
ALLOWED = "puyasolRegression/contracts/creation_halt_allowed.sol"
MESSAGE = "[unsupported EVM feature: Yul return/stop during contract creation]"
MODES = [
    pytest.param([], id="arc4"),
    pytest.param(["--contract-abi", "evm"], id="evm-abi"),
]


@pytest.mark.parametrize("extra_args", MODES)
def test_halts_reachable_during_creation_are_refused(harness, extra_args):
    source = Path(__file__).parent / "contracts" / "creation_halt_refused.sol"
    expected = {n for n, line in enumerate(source.read_text().splitlines(), 1) if line.rstrip().endswith("// halts")}
    with pytest.raises(CompileError) as excinfo:
        harness.compile(REFUSED, extra_args=extra_args)
    output = excinfo.value.stdout + excinfo.value.stderr
    reported = {int(n) for n in re.findall(r":(\d+) error: " + re.escape(MESSAGE), output)}
    assert reported == expected


def test_halts_outside_the_creation_frame_still_compile(harness):
    compiled = harness.compile(ALLOWED)

    def value(name, sig):
        app = harness.deploy(compiled, name)
        return as_int(harness.call(app, sig).abi_return)

    assert value("RuntimeOnly", "x()") == 5
    assert value("RuntimeOnly", "f()") == 9
    assert value("UnusedYulFunction", "x()") == 6
    assert value("ViaPublicLibrary", "x()") == 43
