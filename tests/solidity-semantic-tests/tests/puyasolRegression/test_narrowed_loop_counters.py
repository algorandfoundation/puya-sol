"""A `uint256` loop counter that the compiler keeps in 64 bits, in every expression position where the 256-bit
width shows: wrapping arithmetic, shifts, conversions, encodings, indices, comparisons and call arguments.
Expectations: solc 0.8.38 on an EVM, via-IR and legacy."""
import pytest

from framework.dual import dual_call
from framework.evm import words

REVERTS = None  # in place of results: the call reverts
BYTES32 = ("bytes32",)
UINT256 = ("uint256",)

NARROWED_LOOP_COUNTERS = (  # signature, arguments, result types, results
    ("bitnot()", (), UINT256, (2**256 - 4,)),
    ("uncheckedSub()", (), UINT256, (0,)),
    ("uncheckedSub2()", (), UINT256, (2**256 - 5,)),
    ("uncheckedMul()", (), UINT256, (2**256 - 6,)),
    ("checkedSubReverts()", (), UINT256, REVERTS),
    ("shl()", (), UINT256, (0x1800000000000000000000000000000000000000000000000000000000000000,)),
    ("shlBy()", (), UINT256, (0xc000000000000000000000000000000000000000000000000000000000000000,)),
    ("shr()", (), UINT256, REVERTS),
    ("powBase()", (), UINT256, (442861,)),
    ("powExp()", (), UINT256, (0xfc00000000000000000000000000000000000000000000000000000000000000,)),
    ("toBytes32()", (), BYTES32, (words(50462976),)),
    ("narrowCast()", (), UINT256, (0xe73e5af519ea,)),
    ("signedCast()", (), ("int256",), (-6,)),
    ("ternary(uint256)", (77,), UINT256, (155,)),
    ("ternary2(uint256)", (77,), UINT256, (616,)),
    ("tupleAssign()", (), UINT256, (24,)),
    ("declWrap()", (), UINT256, (2**256 - 1,)),
    ("encode()", (), BYTES32, (words(0xb1dfe1675e1f3e50621a30de3c781878e545b811232bc4a29662d8e021a43bc4),)),
    ("encodePacked8()", (), BYTES32, (words(0x536c98b3b61f89bd23927085329abc76561a82fe710eada05df828e8d30d97b2),)),
    ("memArr()", (), UINT256, (101112,)),
    ("dynArr(uint64)", (9,), UINT256, (4163664,)),
    ("storageArr()", (), UINT256, (1234,)),
    ("mapping_()", (), UINT256, (2**256 - 1,)),
    ("ev()", (), UINT256, (1,)),
    ("bytesIdx()", (), ("bytes",), (b"ABCD",)),
    ("addmodmul()", (), UINT256, (24,)),
    ("divmod()", (), UINT256, (586,)),
    ("cmpWide()", (), UINT256, (313,)),
    ("retI(uint64)", (9,), UINT256, (7,)),
    ("callArg()", (), UINT256, REVERTS),
    ("whileForm()", (), UINT256, (2,)),
    ("whileStep2()", (), UINT256, (36,)),
    ("contStep()", (), UINT256, (135,)),
    ("andOrXor()", (), UINT256, (0xfffffffffffffcffffffffffffffffffffffffffffffffffffffffffffffffff,)),
    ("incOther()", (), UINT256, (3,)),
    ("structMember()", (), UINT256, (6,)),
    ("innerBound()", (), UINT256, (10,)),
)


RUNS = (  # ABI profile, via-IR, compiler arguments
    pytest.param("evm", True, ("--events", "evm"), id="evm-via-ir"),
    pytest.param("evm", False, ("--events", "evm"), id="evm-legacy"),
    pytest.param("arc4", True, (), id="arc4-via-ir"),
)


@pytest.mark.parametrize("profile, via_ir, arguments", RUNS)
def test_narrowed_loop_counters(harness, profile, via_ir, arguments):
    artifact = harness.compile("puyasolRegression/contracts/evm/narrowed_loop_counters.sol", via_yul_behavior=via_ir,
                               extra_args=["--contract-abi", profile, *arguments])
    app = harness.deploy(artifact, "NarrowedLoopCounters")
    wrong = []
    for sig, args, kinds, values in NARROWED_LOOP_COUNTERS:
        try:
            got = dual_call(harness, app, profile, sig, args, kinds, reverts=values is REVERTS, signed=True)
        except Exception as error:  # the harness raises on another outcome than the row's
            got = f"{type(error).__name__}: {error}"[:300]
        if got != values:
            wrong.append((sig, args, got, values))
    assert not wrong, (len(wrong), wrong[:20])
