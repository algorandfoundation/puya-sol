"""The value a library function is called on (`x.f(args)`), when it is a storage reference and the function's
first parameter is in memory.

A public library function is reached by DELEGATECALL. solc evaluates the callee before the arguments on both
pipelines, and with it the value the function is called on, which it converts to the parameter's type there:
the copy is taken before any argument ran, from the slot the reference names at that moment. An internal
library function follows the pipeline: under via-IR the same, under legacy the arguments run first.

The builder read the storage value of a public library function's receiver after every argument ran, as it
does for the arguments of such a call (those are encoded then), and under legacy it evaluated the receiver
after the arguments. Each function of the fixture calls a library function on a storage value beside an
argument that writes that storage or changes what the value names; the calls by name, the internal twins, a
storage parameter and a memory receiver are the neighbours that were right.

Before the fix 6 of the 16 calls of `BoundLibraryReceiver` differ from solc under via-IR and 8 under legacy with
the library inlined, with and without `--no-memory-promotion`, and with it linked 4 and 7 of the 14 calls that
have no conditional. `ReceiverForms` adds a function's storage result, an array element, a nested member and
library functions declared external as the value. Expected values are solc 0.8.38's on py-evm.
"""
import pytest

SOURCE = "puyasolRegression/contracts/bound_library_receiver.sol"
CASES = {"BoundLibraryReceiver": (  # signature, arguments, solc's value under via-IR, under legacy
    ("structReceiver()", [], 11, 11),
    ("arrayReceiver()", [], 11, 11),
    ("bytesReceiver()", [], 21, 21),
    ("stringReceiver()", [], 21, 21),
    ("mappingReceiver()", [], 12, 12),
    ("pointerReceiver()", [], 11, 11),
    ("conditionalReceiver(bool)", [True], 11, 11),
    ("conditionalReceiver(bool)", [False], 31, 31),
    ("order()", [], 12, 12),
    ("storageSelf()", [], 501, 501),
    ("memoryReceiver()", [], 91, 91),
    ("structArgument()", [], 501, 501),
    ("arrayArgument()", [], 21, 21),
    ("structReceiverInternal()", [], 11, 501),
    ("arrayReceiverInternal()", [], 11, 21),
    ("orderInternal()", [], 12, 21),
), "ReceiverForms": (
    ("resultReceiver()", [], 11, 11),
    ("resultOrder()", [], 12, 12),
    ("elementReceiver()", [], 11, 11),
    ("elementDesignator()", [], 11, 11),
    ("memberReceiver()", [], 11, 11),
    ("nestedDesignator()", [], 11, 11),
    ("externalStruct()", [], 11, 11),
    ("externalArray()", [], 11, 11),
)}


def check(harness, via_ir, profile, call_values, extra=(), linked=False):
    flags = ["--contract-abi", profile, *extra]
    if linked:
        flags += ["--delegatable", "--delegate-calls", "--link-library", "Records"]
    artifact = harness.compile(SOURCE, via_yul_behavior=via_ir, extra_args=flags)
    library = harness.deploy(artifact, "Records", fund_wei=20_000_000) if linked else None
    wrong = []
    for contract, cases in CASES.items():
        if linked:
            app = harness.deploy(artifact, contract, fund_wei=20_000_000,
                                 template_values={"TMPL_LIB_Records": library.app_id})
        else:
            app = harness.deploy(artifact, contract)
        for sig, args, ir, legacy in cases:
            expected = [ir if via_ir else legacy]
            got = call_values(app, sig, args, ("uint256",))
            if got != expected:
                wrong.append((contract, sig, args, got, expected))
    assert not wrong, wrong


def test_a_library_function_s_receiver_is_copied_where_solc_evaluates_it(harness, via_ir, profile, call_values):
    check(harness, via_ir, profile, call_values)


def test_with_every_object_held_by_reference(harness, via_ir, profile, call_values):
    check(harness, via_ir, profile, call_values, ["--no-memory-promotion"])


def test_with_the_library_linked(harness, via_ir, profile, call_values):
    check(harness, via_ir, profile, call_values, linked=True)
