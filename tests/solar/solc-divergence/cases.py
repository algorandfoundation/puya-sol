"""The calls each probe makes, in order, on one deployment. Shared by the EVM oracle (evm_oracle.py) and the AVM
test (test_solc_divergence.py).

A call is (signature, arguments): the arguments are Python values that eth_abi encodes with the signature's
types, or a `Raw` body of hand-made calldata (dirty words that no encoder produces). Every result is the raw
return or revert data, so the comparison needs no return types.
"""
from __future__ import annotations

from dataclasses import dataclass


@dataclass(frozen=True)
class Raw:
    body: str  # hex calldata after the selector


def word(value: int) -> str:
    return f"{value % (1 << 256):064x}"


PROBES: dict[str, tuple[str, list[tuple[str, tuple | Raw]]]] = {
    # file stem: (contract, calls)
    "codegen_013_constants_arithmetic_mode": ("ConstantsArithmeticMode", [
        ("checkedRead()", ()),
        ("uncheckedRead()", ()),
        ("uncheckedWide()", ()),
        ("checkedWide()", ()),
        ("uncheckedNegate()", ()),
        ("checkedNegate()", ()),
    ]),
    "codegen_001_assembly_dirty_bits": ("AssemblyDirtyBits", [
        ("compare()", ()),
        ("arithmetic()", ()),
        ("encode()", ()),
        ("copyBackToAssembly()", ()),
        ("returnBackToAssembly()", ()),
        ("returnValue()", ()),
        ("mappingKey()", ()),
        ("addressCompare()", ()),
        ("boolBranch()", ()),
    ]),
    "codegen_005_dirty_storage_array_index": ("DirtyStorageArrayIndex", [
        ("storageDynamic()", ()),
        ("storageFixed()", ()),
        ("memoryDynamic()", ()),
        ("memoryFixed()", ()),
        ("calldataIndex(uint256[])", ([50, 51],)),
        ("storageWrite()", ()),
    ]),
    "codegen_004_getter_out_of_bounds": ("GetterOutOfBounds", [
        ("dynamicArray(uint256)", (0,)),
        ("dynamicArray(uint256)", (5,)),
        ("fixedArray(uint256)", (1,)),
        ("fixedArray(uint256)", (2,)),
        ("mappingOfArrays(uint256,uint256)", (7, 0)),
        ("mappingOfArrays(uint256,uint256)", (7, 1)),
        ("mappingOfArrays(uint256,uint256)", (8, 0)),
        ("nested(uint256,uint256)", (0, 0)),
        ("nested(uint256,uint256)", (0, 1)),
        ("nested(uint256,uint256)", (1, 0)),
        ("at(uint256)", (5,)),
    ]),
    "codegen_011_abicoder_v1": ("AbiCoderV1", [
        ("flag(bool)", Raw(word(1))),
        ("flag(bool)", Raw(word(2))),
        ("narrow(uint8)", Raw(word(0x1FF))),
        ("account(address)", Raw(word((1 << 160) | 5))),
        ("signed(int8)", Raw(word(0x17F))),
        ("signed(int8)", Raw(word(-1))),
        ("flag(bool)", Raw("")),
    ]),
    "codegen_011_abicoder_v2_reference": ("AbiCoderV2Reference", [
        ("flag(bool)", Raw(word(2))),
        ("narrow(uint8)", Raw(word(0x1FF))),
    ]),
    "codegen_012_function_pointer_suffixes": ("FunctionPointerSuffixes", [
        ("rawInAssembly()", ()),
        ("cleanInSolidity()", ()),
        ("rawSelectorInAssembly()", ()),
        ("cleanRoundTrip()", ()),
    ]),
    "codegen_010_free_memory_pointer": ("FreeMemoryPointer", [
        ("initial()", ()),
        ("lowered()", ()),
        ("raised()", ()),
        ("constantAddressSurvivesCall()", ()),
        ("scratchSurvivesCall()", ()),
        ("reusedAfterLowering()", ()),
    ]),
    "typeck_006_oversized_copy": ("OversizedCopy", [
        ("indexedWrite()", ()),
        ("copyArray()", ()),
    ]),
    "typeck_006_oversized_struct_copy": ("OversizedStructCopy", [
        ("copyStruct()", ()),
    ]),
}


# Calls where puya-sol deliberately differs from solc, with the docs page that says so: (probe, pipeline, call
# index) -> (puya-sol's result, page). Everything else must match solc.
OTHER = "evm/other-entries.md"
DOCUMENTED: dict[tuple[str, str, int], tuple[str, str]] = {
    **{("codegen_011_abicoder_v1", "legacy", i): ("revert:", "evm/wire-conventions.md: ABI coder v1 is not supported")
       for i in (1, 2, 3, 4)},
    ("codegen_005_dirty_storage_array_index", "via-ir", 0): (word(11), f"{OTHER}: dirty storage-array index"),
    ("codegen_005_dirty_storage_array_index", "via-ir", 1): (word(21), f"{OTHER}: dirty storage-array index"),
    ("codegen_005_dirty_storage_array_index", "via-ir", 5): (word(99), f"{OTHER}: dirty storage-array index"),
    **{("codegen_012_function_pointer_suffixes", pipeline, i): (
        "revert:", "evm/buffers-precompiles-calls.md: f.address must name an application")
       for pipeline in ("legacy", "via-ir") for i in (0, 1)},
    **{("codegen_012_function_pointer_suffixes", pipeline, 2): (word(0xFFFFFFFF), f"{OTHER}: .selector keeps 4 bytes")
       for pipeline in ("legacy", "via-ir")},
}
