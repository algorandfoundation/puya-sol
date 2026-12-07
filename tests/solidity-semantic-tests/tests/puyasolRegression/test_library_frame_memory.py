"""Assembly that touches memory is a compile error in a public library call; other code runs there.

solc reaches a public library function by DELEGATECALL, a frame of its own: empty memory, the free memory pointer at
0x80, the arguments decoded from 0x80 on. The compiler runs the function as a subroutine of its caller, in the
caller's memory, and copies arguments and results at the call. Assembly the call reaches saw the caller's memory, and
some of it answered differently with no error: poseidon-solidity's PoseidonT3.hash shape, `hashed`, gave 9009 where
EVM gives 3013; a block marked memory-safe that returns the free memory pointer, `markedPointer()`, gave 257 where EVM
gives 129; a scratch word the block had not written, `scratchLeft()`, gave 57005 where EVM gives 0; the word after an
argument, `pastObject()`, gave 77 where EVM gives 0; an argument's padding, `paddingOfArgument()`, gave 5066061 where
EVM gives 0. Which blocks are safe is not decided case by case: assembly in the call (the function, a function it
calls, a modifier) that reads or writes memory, or names a memory variable, is refused, a Yul return or revert among
it, whether or not it is marked memory-safe. --link-library runs the library in its own application, with memory of
its own, and the error ends with the libraries to link and the options to pass. What runs in place: assembly that
touches no memory, and Solidity code that uses memory. Only a function a DELEGATECALL enters (`L.f()` from outside the
library) has a frame of its own: an internal library function, and a public one reached only through a call by name
inside the library, run in their caller's memory on EVM too and are not refused. Expected values are solc 0.8.38's on
py-evm, the same on both pipelines.
"""
import re
from pathlib import Path

import pytest

from framework.compile import CompileError
from framework.dual import dual_call

IN_PLACE = "puyasolRegression/contracts/library_frame_memory.sol"
REFUSED = "puyasolRegression/contracts/library_frame_memory_refused.sol"
MESSAGE = "[unsupported EVM feature: Yul memory access inside a public library call]"
IN_PLACE_CALLS = (  # signature, arguments, result
    ("mixed(uint256,uint256)", (3, 4), 3004),
    ("storedLength()", (), 2),
    ("summed(uint256,uint256)", (3, 4), 7),
    ("pointerHere()", (), 257),
    ("pointerByName()", (), 257),  # a public library function no DELEGATECALL enters: the caller's memory
)
LINKED_CALLS = (  # signature, arguments, result (None: reverts)
    ("hashed(uint256,uint256)", (3, 4), 3013),
    ("written(uint256)", (5,), 507),
    ("pointer()", (), 129),
    ("past()", (), 0),
    ("internalWord()", (), 3),
    ("modified()", (), 6),
    ("freeWord()", (), 4),
    ("bothWaysCalled()", (), 129),
    ("bothWaysByName()", (), 257),
    ("revertedUnwritten(uint256)", (5,), 5),
    ("goesOn(uint256)", (5,), 5),
    ("goesOn(uint256)", (0,), 0),
    ("unwritten(uint256)", (3,), 7290387335634266486249037663595860854047133815481999773725367799777733655940),
    ("leaks(uint256)", (4,), 133),
    ("anySize(uint256)", (5,), 5),
    ("markedPointer()", (), 129),
    ("scratchLeft()", (), 0),
    ("scratchSecondLeft()", (), 0),
    ("pastObject()", (), 0),
    ("paddingOfArgument()", (), 0),
    ("pointerValue()", (), 129),
    ("markedAllocates(uint256)", (5,), 506),
    ("scratched(uint256)", (4,), 7),
    ("named(uint256,uint256)", (3, 4), 3013),
    ("reverted(uint256)", (5,), 8),
    ("reverted(uint256)", (0,), None),
    ("bare(uint256)", (5,), 5),
    ("bare(uint256)", (0,), None),
    ("temporary(uint256,uint256)", (3, 4),
     20847553505133914552257704385947491495280584372107674490781730384335512955557),
    ("returned(uint256)", (41,), 45),
    ("afterReturn(uint256)", (2,), 1042),  # a Yul return ends the library's own call, and the caller goes on
    ("sized(uint256)", (32,), 43),
    ("sized(uint256)", (64,), 43),
    ("sized(uint256)", (0,), None),  # the caller decodes the returned bytes: too short
    ("sized(uint256)", (16,), None),
)


def test_code_that_touches_no_memory_in_assembly_runs_in_a_public_library_call(harness, via_ir, profile):
    artifacts = harness.compile(IN_PLACE, via_yul_behavior=via_ir, extra_args=["--contract-abi", profile])
    app = harness.deploy(artifacts, "LibraryFrameMemory", fund_wei=20_000_000)
    got = [dual_call(harness, app, profile, signature, arguments) for signature, arguments, _ in IN_PLACE_CALLS]
    assert got == [(expected,) for _, _, expected in IN_PLACE_CALLS]


@pytest.mark.parametrize("profile", ["arc4", "evm"])
def test_assembly_that_touches_memory_is_refused_in_a_public_library_call(harness, profile):
    source = Path(__file__).parent / "contracts" / "library_frame_memory_refused.sol"
    expected = {n for n, line in enumerate(source.read_text().splitlines(), 1) if line.rstrip().endswith("// memory")}
    with pytest.raises(CompileError) as excinfo:
        harness.compile(REFUSED, extra_args=["--contract-abi", profile])
    output = excinfo.value.stdout + excinfo.value.stderr
    reported = {int(n) for n in re.findall(r":(\d+) error: " + re.escape(MESSAGE), output)}
    assert reported == expected
    # Each error names what to link: the library whose public function the DELEGATECALL enters.
    remedies = set(re.findall(r"Link the library, which then runs in its own application with memory of its own:"
                              r"((?: --[a-z-]+(?: \w+)?)+)\.", output))
    assert remedies == {" --delegatable --delegate-calls --link-library LayoutReads"}


def test_the_remedy_compiles_when_self_calls_make_the_program_delegatable(harness):
    """--self-calls makes the program delegatable, but --link-library needs --delegatable and --delegate-calls: the
    error names them."""
    fixture = "puyasolRegression/contracts/library_frame_memory_self_call.sol"
    with pytest.raises(CompileError) as excinfo:
        harness.compile(fixture, extra_args=["--self-calls"])
    output = excinfo.value.stdout + excinfo.value.stderr
    remedies = set(re.findall(r"Link the library, which then runs in its own application with memory of its own:"
                              r"((?: --[a-z-]+(?: \w+)?)+)\.", output))
    assert remedies == {" --delegatable --delegate-calls --link-library SelfCallLayout"}, output
    harness.compile(fixture, extra_args=["--self-calls", *next(iter(remedies)).split()])


@pytest.mark.parametrize("profile", ["arc4", "evm"])
def test_a_linked_library_has_memory_of_its_own(harness, profile):
    artifacts = harness.compile(REFUSED, extra_args=["--contract-abi", profile, "--delegatable", "--delegate-calls",
                                                      "--link-library", "LayoutReads"])
    library = harness.deploy(artifacts, "LayoutReads", fund_wei=20_000_000)
    caller = harness.deploy(artifacts, "RefusedLibraryFrameMemory", fund_wei=20_000_000,
                            template_values={"TMPL_LIB_LayoutReads": library.app_id})
    wrong = []
    for signature, arguments, expected in LINKED_CALLS:
        got = dual_call(harness, caller, profile, signature, arguments, reverts=expected is None, extra_fee=60_000)
        if got != (None if expected is None else (expected,)):
            wrong.append((signature, arguments, got, expected))
    assert not wrong, "\n".join(map(repr, wrong))
