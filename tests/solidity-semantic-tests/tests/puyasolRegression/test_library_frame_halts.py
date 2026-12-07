"""A Yul stop in a public library function ends that library call, and the caller goes on.

solc reaches a public library function by DELEGATECALL, a frame of its own: return/stop there end the library call
and the caller continues; with results declared, the caller decodes the returned bytes and reverts when they are too
short. The compiler runs the function as a subroutine of its caller, and a halt there used to end the whole
application call (`afterStop()` answered nothing, `stopWithResult()` succeeded). In place only `stop` is left: a Yul
return reads the memory it returns, and assembly that touches memory is refused in a library call
(test_library_frame_memory.py, where the linked library's return ends its own call). A halt that would have to end
the library call from elsewhere (an internal callee, a modifier, a public library function that also runs by internal
calls) is a compile error; --link-library runs the library in its own application, whose call the halt ends. Only a
function a DELEGATECALL enters (`L.f()` from outside the library) has a frame of its own: a public library function
reached only through a call by name inside the library runs in its caller's frame, where `return` ends the whole call
(`returnByName()`, refused before). "Also runs by internal calls" is this program's: a call by name in a library
function the program never runs does not count (`stopCalledElsewhere()`). Expected values are solc 0.8.38's on
py-evm, the same on both pipelines.
"""
import re
from pathlib import Path

import pytest

from framework.compile import CompileError
from framework.dual import dual_call

HALTS = "puyasolRegression/contracts/library_frame_halts.sol"
REFUSED = "puyasolRegression/contracts/library_frame_halts_refused.sol"
MESSAGE = "[unsupported EVM feature: Yul return/stop inside a public library call]"
CALLS = (  # signature, arguments, result (None: reverts)
    ("afterStop()", (), 101),
    ("afterEarlyStop(bool)", (True,), 103),
    ("afterEarlyStop(bool)", (False,), 204),
    ("afterYulFunctionStop()", (), 105),
    ("stopWithResult()", (), None),
    ("returnByName()", (), 7),
    ("stopCalledElsewhere()", (), 107),  # the library's call by name is in a function this program never runs
)
LINKED_CALLS = (  # signature, arguments, result (None: reverts, (): no result)
    ("viaInternal()", (), None),
    ("viaPublic()", (), None),
    ("viaPublicDirectly()", (), ()),
    ("viaModifier()", (), ()),
    ("viaHaltingModifier(bool)", (True,), ()),
    ("viaHaltingModifier(bool)", (False,), ()),
    ("bothWaysCalled()", (), 8),
    ("bothWaysByName()", (), 7),
)


def test_a_halt_in_a_public_library_function_ends_only_the_library_call(harness, via_ir, profile):
    artifacts = harness.compile(HALTS, via_yul_behavior=via_ir, extra_args=["--contract-abi", profile])
    app = harness.deploy(artifacts, "LibraryFrameHalts", extra_funding_microalgos=10_000_000)
    wrong = []
    for signature, arguments, expected in CALLS:
        got = dual_call(harness, app, profile, signature, arguments, reverts=expected is None, extra_fee=60_000)
        if got != (None if expected is None else (expected,)):
            wrong.append((signature, arguments, got, expected))
    assert not wrong


@pytest.mark.parametrize("profile", ["arc4", "evm"])
def test_a_halt_that_would_end_a_library_call_from_elsewhere_is_refused(harness, profile):
    source = Path(__file__).parent / "contracts" / "library_frame_halts_refused.sol"
    expected = {n for n, line in enumerate(source.read_text().splitlines(), 1) if line.rstrip().endswith("// halts")}
    with pytest.raises(CompileError) as excinfo:
        harness.compile(REFUSED, extra_args=["--contract-abi", profile])
    output = excinfo.value.stdout + excinfo.value.stderr
    reported = {int(n) for n in re.findall(r":(\d+) error: " + re.escape(MESSAGE), output)}
    assert reported == expected


@pytest.mark.parametrize("profile", ["arc4", "evm"])
def test_a_linked_library_ends_its_own_call(harness, profile):
    artifacts = harness.compile(REFUSED, extra_args=["--contract-abi", profile, "--delegatable", "--delegate-calls",
                                                      "--link-library", "RefusedHalts"])
    library = harness.deploy(artifacts, "RefusedHalts", fund_wei=20_000_000)
    caller = harness.deploy(artifacts, "RefusedLibraryFrameHalts", fund_wei=20_000_000,
                            template_values={"TMPL_LIB_RefusedHalts": library.app_id})
    wrong = []
    for signature, arguments, expected in LINKED_CALLS:
        got = dual_call(harness, caller, profile, signature, arguments, returns=() if expected == () else ("uint256",),
                        reverts=expected is None, extra_fee=60_000)
        if got != (expected if expected in (None, ()) else (expected,)):
            wrong.append((signature, arguments, got, expected))
    assert not wrong
