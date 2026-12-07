"""Every construct that reads a memory operand after later operands ran reads it then.

The family of test_abi_argument_reference.py. solc fixes a memory argument's reference where the argument is
evaluated and reads its content when the operand list is consumed: when an external call, a public library call
(a DELEGATECALL), a call through an external function pointer, `new`, an event or an error is encoded, and when a
tuple is returned or assigned. Three fixtures: the shapes of argument (an index read from state, members, nested
calls, aliases, storage, bytes, structs), the constructs, and public library functions that hold their parameter
by pointer. Expected values are solc 0.8.38's on py-evm with the libraries linked, the same on both pipelines.
One documented difference is left out: under the legacy pipeline solc hashes an indexed event argument where it
evaluates it (the test checks that function's return value only).
"""
import pytest

from framework.dual import dual_call
from framework.evm import evm_call
from framework.revert import Check

SHAPES = (  # signature, arguments, legacy value, via-IR value (None: reverts)
    ("indexState()", (), 105, 105),
    ("indexWrite()", (), 705, 705),
    ("member()", (), 705, 705),
    ("memberOfCall()", (), 705, 705),
    ("nestedCalls()", (), 705, 705),
    ("picked(bool)", (True,), 705, 705),
    ("picked(bool)", (False,), 205, 205),
    ("tupleAlias()", (), 705, 705),
    ("localAlias()", (), 705, 705),
    ("bothRefs()", (), 707, 707),
    ("order()", (), 12, 12),
    ("orderMember()", (), 12, 12),
    ("storageArg()", (), 705, 705),
    ("bytesCall()", (), 705, 705),
    ("bytesDirect()", (), 705, 705),
    ("structNested()", (), 785, 785),
    ("structDirect()", (), 785, 785),
    ("selfCall()", (), 705, 705),
    ("encodeCall_()", (), 705, 705),
    ("encode()", (), 705, 705),
    ("created()", (), 705, 705),
    ("event_()", (), 1, 1),
    ("libraryCall()", (), 705, 705),
    ("libraryDirect()", (), 705, 705),
)
CONSTRUCTS = (
    ("ptrCall()", (), 705, 705),
    ("tryCall()", (), 705, 705),
    ("boundPublic()", (), 705, 705),
    ("libraryBytes()", (), 705, 705),
    ("libraryBytesDirect()", (), 705, 705),
    ("indexedEvent()", (), 7, 7),
    ("requireError(bool)", (True,), 7, 7),
    ("requireError(bool)", (False,), None, None),
    ("returnedInner()", (), 705, 705),
    ("tupleAssign()", (), 705, 705),
    ("structCtor()", (), 705, 705),
    ("structCtorDirect()", (), 705, 705),
    ("inlineArray()", (), 707, 707),
    ("valueOption()", (), 705, 705),
    ("namedArgs()", (), 705, 705),
)
LIBRARY = (
    ("pwDirect()", (), 705, 705),
    ("pwCall()", (), 705, 705),
    ("pmutCopy()", (), 11051, 11051),
    ("pmutCall()", (), 17057, 17057),
    ("chainCall()", (), 706, 706),
    ("psDirect()", (), 705, 705),
    ("psCall()", (), 705, 705),
    ("ptrBytes()", (), 705, 705),
    ("ptrBytesCall()", (), 705, 705),
    ("stringArg()", (), 705, 705),
)
FIXTURES = {
    "abi_argument_shapes": ("AbiArgumentShapes", SHAPES),
    "abi_argument_constructs": ("AbiArgumentConstructs", CONSTRUCTS),
    "abi_argument_library": ("AbiArgumentLibrary", LIBRARY),
}


def deploy(harness, fixture, via_ir, profile):
    artifacts = harness.compile(f"puyasolRegression/contracts/{fixture}.sol", via_yul_behavior=via_ir,
                                extra_args=["--contract-abi", profile])
    app = harness.deploy(artifacts, FIXTURES[fixture][0], extra_funding_microalgos=30_000_000)
    dual_call(harness, app, profile, "mk()", (), (), extra_fee=200_000, budget_pool=12)
    return app


@pytest.mark.parametrize("fixture", sorted(FIXTURES))
def test_memory_operands_are_read_when_consumed(harness, via_ir, profile, fixture):
    app = deploy(harness, fixture, via_ir, profile)
    for sig, args, legacy, ir in FIXTURES[fixture][1]:
        expected = ir if via_ir else legacy
        if expected is None:
            dual_call(harness, app, profile, sig, args, reverts=Check('Er'), extra_fee=200_000, budget_pool=12)
        else:
            assert dual_call(harness, app, profile, sig, args, extra_fee=200_000, budget_pool=12) == (expected,), sig


def test_a_returned_tuple_reads_its_memory_component_last(harness, via_ir):
    app = deploy(harness, "abi_argument_constructs", via_ir, "evm")
    for sig in ("returned()", "returnedDirect()"):
        assert evm_call(harness, app, sig, (), ["uint256[]", "uint256"], extra_fee=200_000, budget_pool=12) == ((7,), 5), sig
