#pragma once

/// @file AvmLimits.h
/// The limits of the Algorand protocol that the compiler builds around, under go-algorand's names: its consensus
/// parameters (config/consensus.go) and the AVM's own constants (data/transactions/logic/eval.go,
/// config/bounds/bounds.go), with Puya's name (algo_constants.py) where it has one. "Since vN": from consensus
/// version N to v42, the current one. Each is an `int`, the type of the literals it replaces.

namespace puyasol::avm
{

/// config.MaxAVMBytesSize (Puya MAX_BYTES_LENGTH), every version: one byte value; since v42 one application argument.
inline constexpr int maxAvmBytesSize = 4096;
/// Eight times logic maxByteMathSize (Puya MAX_BIGUINT_BITS), since v28 (AVM v4): the widest byte-math operand.
inline constexpr int maxBiguintBits = 512;
/// The last of logic scratchSpace's 256 slots (Puya MAX_SCRATCH_SLOT_NUMBER), every version.
inline constexpr int maxScratchSlotNumber = 255;
/// bounds.MaxEvalDeltaTotalLogSize (logic maxLogSize), since v30 (AVM v5): the bytes of all logs of one call.
inline constexpr int maxLogSize = 1024;
/// logic maxAppCallDepth, since v31 (AVM v6): how deep inner application calls nest below the top-level call.
inline constexpr int maxAppCallDepth = 8;
/// MaxAppProgramCost, since v24: the opcode budget of one application call.
inline constexpr int maxAppProgramCost = 700;
/// MaxAppKeyLen (Puya MAX_STATE_KEY_LENGTH, MAX_BOX_KEY_LENGTH), since v24: a state key, and since v36 a box name.
inline constexpr int maxAppKeyLen = 64;
/// MaxBoxSize (Puya MAX_BOX_BYTES_LENGTH), since v36.
inline constexpr int maxBoxSize = 32768;

/// MaxAppProgramLen (Puya MAX_APP_PAGE_SIZE), since v28: one page of a program.
inline constexpr int maxAppProgramLen = 2048;
/// MaxAppTotalProgramLen, since v24 (in effect since v28): one page of the approval and clear programs together.
inline constexpr int maxAppTotalProgramLen = 2048;
/// MaxAbsoluteExtraProgramPages (Puya MAX_EXTRA_APP_PAGES), since v42 (3 from v28 to v41).
inline constexpr int maxAbsoluteExtraProgramPages = 7;
/// The approval and clear programs together (Puya MAX_APP_TOTAL_PROGRAM_SIZE), since v42.
inline constexpr int maxAppTotalProgramSize = (1 + maxAbsoluteExtraProgramPages) * maxAppTotalProgramLen;
/// The byte values a program of that size takes (Puya MAX_PROGRAM_PAGE_VALUES), since v42.
inline constexpr int maxProgramPageValues = (maxAppTotalProgramSize + maxAvmBytesSize - 1) / maxAvmBytesSize;
/// MaxAbsoluteLogicSigProgramSize, since v40.
inline constexpr int maxAbsoluteLogicSigProgramSize = 16000;

/// MinBalance (microAlgos, as every balance below), since v9: the minimum balance of an account that owns nothing.
inline constexpr int minBalance = 100000;
/// AppFlatParamsMinBalance, since v24: for each application an account created, and for each of its extra pages.
inline constexpr int appFlatParamsMinBalance = 100000;
/// SchemaMinBalancePerEntry, since v24: for each entry of a state schema.
inline constexpr int schemaMinBalancePerEntry = 25000;
/// SchemaUintMinBalance, since v24: for each uint64 entry, on top of SchemaMinBalancePerEntry.
inline constexpr int schemaUintMinBalance = 3500;
/// SchemaBytesMinBalance, since v24: for each byte-slice entry, on top of SchemaMinBalancePerEntry.
inline constexpr int schemaBytesMinBalance = 25000;
/// BoxFlatMinBalance, since v36: for each box.
inline constexpr int boxFlatMinBalance = 2500;
/// BoxByteMinBalance, since v36: for each byte of a box's name and of its content.
inline constexpr int boxByteMinBalance = 400;

} // namespace puyasol::avm
