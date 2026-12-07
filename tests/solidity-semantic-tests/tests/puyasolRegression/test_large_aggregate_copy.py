"""Copies of aggregates that may exceed 4 KB (one AVM value), between storage locations and between storage and
memory, as solc copies them: member by member and element by element, the destination's old tail cleared, dirty
bytes outside the copied values dropped, a self-copy left as it was. Expected return data: solc 0.8.37 on py-evm,
legacy and via-IR, optimizer on and off (all four agree); solc's Panic 0x41 is an empty revert here."""
import pytest

from framework.values import evm_selector
from framework.revert import Check

CALLS = {
    "LargeStorageCopy": [
        ("copyBig()", (1, 0, 2, 3)),
        ("copyPair()", (4, 5, 0)),
        ("copyNested()", (7, 0, 8)),
        ("copyStaticOfStructs()", (0, 2, 3)),
        ("copyWords()", (130, 1, 130)),
        ("copyPacked()", (25, 1, 10, 25)),
        ("copyDyn()", (130, 136, 46, 0x6c << 248, 5)),
        ("copyMapping(uint256)", (2, 12, 0x7a << 248, 13)),
        ("copyList()", (2, 130, 129, 0x71 << 248)),
        ("copyBytes()", (4100, 0x01 << 248, 0x07 << 248)),
        ("copyBytesShort()", (3, 64, 3, 0x616263 << 232)),
        ("pushBig()", (1, 41, 42)),
    ],
    "StorageCopyTails": [
        ("shrinkWords()", (3, 3, 0, 0)),
        ("packedDirty()", (0, 0, 0, 12)),
        ("shrinkBytes()", ((0x6869 << 240) + 0x55, 0x02 << 192, 0, 0)),
        ("shrinkStruct()", (1, 0, 6, 7)),
        ("selfCopy()", (2, 0xcc)),
        ("memoryDirtyTail()", (33, 0)),
    ],
    "LargeMemoryCopy": [
        ("toStorageBig()", (1, 0, 2, 3)),
        ("toStorageWords()", (130, 1, 2)),
        ("toStorageLanes()", (140, 0x123456, 0xabcdef, 7)),
        ("toStorageBytes()", (4100, 0x01 << 248, 0x07 << 248)),
        ("toStorageDyn()", (130, 6, 4100, 0x08 << 248, 4)),
        ("toStoragePacked()", (1, 2, 0x1234, 0xdeadbeef << 224, 1, 5)),
        ("fromStorageBig()", (11, 12, 13)),
        ("fromStorageDyn()", (260, 6, 4100, 0x09 << 248, 10)),
        ("fromStoragePacked()", (21, 22, 0x5678, 0x01020304 << 224, 1, 23)),
        ("fromStorageList()", (1, 31, 32)),
        ("pushMemory()", (2, 51, 52)),
        ("toStorageConstructed(uint256)", (130, 71, 4100, 0x72 << 248, 7)),
        ("toStorageConstructedDirect(uint256)", (140, 4100, 8)),
        ("toStorageFlags()", (140, 1, 0, 1, 1)),
    ],
}
# Memory arrays of structs and of strings to storage: via-IR only (legacy solc does not support these copies).
VIA_IR_CALLS = [
    ("toStorageList()", (2, 61, 4100, 0x62 << 248)),
    ("toStorageNames()", (2, 0, 4100)),
    ("toStorageConverted()", (1, 4100)),
]
# Call arguments, for the signatures that take one.
ARGUMENTS = {"copyMapping(uint256)": [5], "toStorageConstructed(uint256)": [4100],
             "toStorageConstructedDirect(uint256)": [140]}


def words(values):
    return b"".join(v.to_bytes(32, "big") for v in values)


@pytest.mark.parametrize("contract", [*CALLS, "HugeStructCopy"])
@pytest.mark.parametrize("via_ir", [False, True], ids=["legacy", "via-ir"])
def test_large_aggregate_copy(harness, via_ir, contract):
    artifacts = harness.compile("puyasolRegression/contracts/evm/large_aggregate_copy.sol",
                                via_yul_behavior=via_ir, extra_args=["--contract-abi", "evm"])
    # Boxes for about 30 KB of storage: their minimum balance.
    app = harness.deploy(artifacts, contract, extra_funding_microalgos=20_000_000)
    if contract == "HugeStructCopy":
        harness.call_raw(app, evm_selector("copyHuge()"), extra_args=(b"",),
                         expect_revert=Check("storage array copy too large"))
        return
    for signature, expected in CALLS[contract]:
        body = words(ARGUMENTS.get(signature, []))
        result = harness.call_raw(app, evm_selector(signature), extra_args=(body,), extra_fee=1_000_000,
                                  budget_pool=16)
        assert result.logs[-1][4:] == words(expected), signature


def test_large_memory_list_copy(harness):
    artifacts = harness.compile("puyasolRegression/contracts/evm/large_aggregate_copy_viair.sol",
                                via_yul_behavior=True, extra_args=["--contract-abi", "evm"])
    app = harness.deploy(artifacts, "LargeMemoryListCopy", extra_funding_microalgos=20_000_000)
    for signature, expected in VIA_IR_CALLS:
        result = harness.call_raw(app, evm_selector(signature), extra_args=(b"",), extra_fee=1_000_000, budget_pool=16)
        assert result.logs[-1][4:] == words(expected), signature
