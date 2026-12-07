#pragma once

/// @file EvmMemoryAccess.h
/// Static primitives over the EVM memory arena in scratch slots: allocation,
/// word/range/byte reads and writes, bounded copies. Shared by the Yul
/// builder, the memory codecs and AST lowering.

#include "awst/Node.h"
#include "builder/types/ScratchLayout.h"

#include <cstdint>
#include <memory>
#include <optional>
#include <string>
#include <vector>

namespace puyasol::builder
{

class TypeMapper;

class EvmMemoryAccess
{
public:
	/// The id of a memory helper: a reader or writer of a word, of an unaligned word, or of a byte range.
	enum class MemoryHelper { Word, UnalignedWord, Range };
	static std::string memoryHelperId(bool _write, MemoryHelper _kind);

	static constexpr int SLOT_SIZE = ScratchLayout::slotSize;

	/// Record that the program uses EVM memory (reserve-on-use, init-on-use).
	static void noteMemoryUse(TypeMapper& _typeMapper);

	static std::vector<std::shared_ptr<awst::Statement>> emitMemoryAlloc(
		TypeMapper& _typeMapper,
		std::shared_ptr<awst::Expression> _sizeU64,
		std::string const& _offVar, awst::SourceLocation const& _loc);

	/// Allocate a `new bytes(len)` / `new string(len)` in the memory arena for asm use:
	/// binds `_offVar` (uint64) to the current FMP (the EVM pointer), writes the
	/// 32-byte length word at that offset, and bumps FMP by 32 + ceil(len/32)*32.
	/// `_lenU64` is the runtime length (uint64). The buffer's data lives at
	/// `_offVar + 32`, matching EVM string/bytes memory layout, so `add(buf, 32)` in
	/// asm points at the data and value-reads materialise [len word][data].
	static std::vector<std::shared_ptr<awst::Statement>> emitBytesArenaAlloc(
		TypeMapper& _typeMapper,
		std::shared_ptr<awst::Expression> _lenU64, std::string const& _offVar,
		int _uniqueId, awst::SourceLocation const& _loc);

	/// Read [off, off+len) from the multi-slot memory arena as a stack VALUE,
	/// stitching a SLOT_SIZE straddle. Expression-only (emits no statements),
	/// so it is usable from return-value positions. A stack value is at most
	/// one AVM element (SLOT_SIZE bytes) and therefore spans at most 2 slots;
	/// larger stack values are rejected explicitly.
	/// A constant offset gives its residue mod 32; `_aligned` says that an offset
	/// which is not constant is a multiple of 32. A known residue r with a
	/// length L <= 32 and L + r <= 32 means the access cannot cross a slot
	/// boundary, so the straddle arm is not emitted. Otherwise the offset is
	/// taken as unaligned, which is always correct, just larger.
	static std::shared_ptr<awst::Expression> readMemStackRange(
		TypeMapper& _typeMapper,
		std::shared_ptr<awst::Expression> _offset,
		std::shared_ptr<awst::Expression> _length,
		awst::SourceLocation const& _loc,
		bool _aligned = false);

	/// Read one word from shared scratch memory. A constant offset stays
	/// inline; any other calls the shared cross-page reader.
	/// Both paths check the complete word's bounds. `_offset` is already uint64.
	/// `_unaligned` disables the word-field alignment inference (Yul offsets).
	static std::shared_ptr<awst::Expression> readMemWordDirect(
		TypeMapper& _typeMapper,
		std::shared_ptr<awst::Expression> _offset,
		awst::SourceLocation const& _loc,
		bool _unaligned = false
	);

	/// Read exactly `_byteLen` bytes at a DYNAMIC offset: up to 32 bytes inline,
	/// a longer range through the shared range reader. For materialising a small
	/// (<=SLOT_SIZE) aggregate value from the arena.
	static std::shared_ptr<awst::Expression> readMemRangeDirect(
		TypeMapper& _typeMapper,
		std::shared_ptr<awst::Expression> _offset,
		int _byteLen,
		awst::SourceLocation const& _loc
	);

	/// The byte at a dynamic offset. A program that tracks the memory size reads the 32 bytes there and takes
	/// the first.
	static std::shared_ptr<awst::Expression> readMemByte(
		TypeMapper& _typeMapper, std::shared_ptr<awst::Expression> _offset, awst::SourceLocation const& _loc);

	/// Fixed bytes at a dynamic offset through the shared range writer: one
	/// call per access, straddles handled inside. Neither pads nor rounds.
	static void writeMemFixedDirect(
		TypeMapper& _typeMapper,
		std::shared_ptr<awst::Expression> _offset,
		std::shared_ptr<awst::Expression> _bytes,
		awst::SourceLocation const& _loc,
		std::vector<std::shared_ptr<awst::Statement>>& _out);
	/// Write a RUNTIME-LENGTH byte string into the arena starting at `_offU64`
	/// through the shared range writer, zero-padding only its final partial
	/// word. `_uniqueId` namespaces the pinned value.
	static void writeMemBytesDirect(
		TypeMapper& _typeMapper,
		std::shared_ptr<awst::Expression> _offU64,
		std::shared_ptr<awst::Expression> _bytesValue,
		int _uniqueId,
		awst::SourceLocation const& _loc,
		std::vector<std::shared_ptr<awst::Statement>>& _out
	);

	/// Write one word, inline for a constant offset and through the shared
	/// cross-page writer otherwise. Both paths check bounds.
	/// `_unaligned` disables the word-field alignment inference for byte cursors.
	static void writeMemWordDirect(
		TypeMapper& _typeMapper,
		std::shared_ptr<awst::Expression> _offset,
		std::shared_ptr<awst::Expression> _value32,
		awst::SourceLocation const& _loc,
		std::vector<std::shared_ptr<awst::Statement>>& _out,
		bool _unaligned = false
	);

	/// Write exactly one byte at a dynamic EVM-memory offset.  Unlike the word
	/// writer this remains valid at the last byte of a scratch slot/arena and is
	/// used for Solidity bytes/string element stores.
	static void writeMemByteDirect(
		TypeMapper& _typeMapper,
		std::shared_ptr<awst::Expression> _offset,
		std::shared_ptr<awst::Expression> _valueByte,
		awst::SourceLocation const& _loc,
		std::vector<std::shared_ptr<awst::Statement>>& _out
	);

	/// Copy a bounded arena range with memmove semantics, in AVM-sized chunks.
	static void copyMemRangeDirect(
		TypeMapper& typeMapper, std::shared_ptr<awst::Expression> destination,
		std::shared_ptr<awst::Expression> source, std::shared_ptr<awst::Expression> length,
		awst::SourceLocation const& loc, std::vector<std::shared_ptr<awst::Statement>>& out);

	static std::shared_ptr<awst::Expression> checkedMemoryRangeOffset(
		TypeMapper& _typeMapper,
		std::shared_ptr<awst::Expression> _offset,
		std::shared_ptr<awst::Expression> _length,
		awst::SourceLocation const& _loc, bool _stackValue = true);
	static std::string memoryBufferSubroutine(
		TypeMapper& _typeMapper, bool _write, awst::SourceLocation const& _loc,
		bool _byteRange = false, bool _unaligned = false);
	static void writeMemRangeInline(
		TypeMapper& _typeMapper,
		std::shared_ptr<awst::Expression> _offset,
		std::shared_ptr<awst::Expression> _value32,
		awst::SourceLocation const& _loc,
		std::vector<std::shared_ptr<awst::Statement>>& _out,
		bool _aligned, bool _word = false);
};

} // namespace puyasol::builder
