#pragma once

/// @file SlotHandleAccess.h
/// The general storage word API: word and span reads/writes through the
/// runtime codec, slot hashing, and element (slot, byteOffset) arithmetic for
/// slot handles (including ones bound from inline assembly). A storage handle
/// is the EVM slot itself, a biguint.

#include "awst/Node.h"

#include "builder/solc/SolcFwd.h"
#include <libsolutil/Numeric.h>
#include <functional>

namespace puyasol::builder
{

class TypeMapper;
struct TargetProfile;

struct SlotHandleAccess
{
	/// How elements of a fixed array lay out in EVM slots.
	struct ElemLayout
	{
		solidity::u256 strideSlots = 1; ///< solc logical stride, not a materialized size
		unsigned perSlot = 1;      ///< packed elems: elements per slot (strideSlots==1)
		unsigned size = 32;        ///< element byte size within its slot
	};
	static ElemLayout layoutFor(solidity::frontend::Type const* _elemType);

	/// FIXED-size arrays: queue `assert(idx < length)` into _preStmts (EVM
	/// Panic 0x32 shape — OOB slot-handle access would silently read/write a
	/// NEIGHBORING state variable's slot) and return the idx pinned to a temp,
	/// safe to reference again in the address math. Dynamic arrays and a
	/// null _arrType pass through untouched.
	static std::shared_ptr<awst::Expression> boundsCheckIndex(
		std::vector<std::shared_ptr<awst::Statement>>& _preStmts,
		std::shared_ptr<awst::Expression> _idx,
		solidity::frontend::ArrayType const* _arrType,
		awst::SourceLocation const& _loc);

	/// `_h` + `_words` words (`_words` is uint64, or a constant of either type).
	static std::shared_ptr<awst::Expression> advance(std::shared_ptr<awst::Expression> _h,
		std::shared_ptr<awst::Expression> _words, awst::SourceLocation const& _loc);
	/// A slot that is a hash (or a non-zero constant), never a declared slot's zero.
	static bool isHashedBase(awst::Expression const& _e);
	/// The helper-call argument carrying `_h`: `__slot` (`_named` false: positional).
	static std::vector<awst::CallArg> slotArgs(std::shared_ptr<awst::Expression> _h, awst::SourceLocation const& _loc,
		bool _named = true);
	/// A helper's parameter carrying a slot, and its value: `<_prefix>slot`.
	static std::pair<std::vector<awst::SubroutineArgument>, std::shared_ptr<awst::Expression>> handleParams(
		std::string const& _prefix, awst::SourceLocation const& _loc);
	/// The 32-byte name of slot `_slot`'s page box: the slot with its low 6 bits cleared.
	static std::vector<uint8_t> pageName(solidity::bigint const& _slot);

	/// __puyasol___storage_read(slot) → biguint word.
	static std::shared_ptr<awst::Expression> readSlot(
		std::shared_ptr<awst::Expression> _slot, awst::SourceLocation const& _loc);
	/// __puyasol___storage_write(slot, word) statement.
	static std::shared_ptr<awst::Statement> writeSlot(
		std::shared_ptr<awst::Expression> _slot,
		std::shared_ptr<awst::Expression> _valueBiguint,
		awst::SourceLocation const& _loc);

	/// __storage_read_span(slot, n) → n consecutive words (32·n bytes).
	static std::shared_ptr<awst::Expression> readSpan(
		std::shared_ptr<awst::Expression> _slot, std::shared_ptr<awst::Expression> _count,
		awst::SourceLocation const& _loc);
	/// __storage_write_span(slot, words) statement.
	static std::shared_ptr<awst::Statement> writeSpan(
		std::shared_ptr<awst::Expression> _slot, std::shared_ptr<awst::Expression> _words,
		awst::SourceLocation const& _loc);

	/// Appends the return of `size` bytes of box `key` from byte `at`, zero past
	/// the box's end (an absent box reads as zeros); `have` is the uint64 local
	/// that carries the box length and the clamped run.
	static void returnBoundedBoxRead(std::vector<std::shared_ptr<awst::Statement>>& out, TypeMapper& types,
		std::function<std::shared_ptr<awst::Expression>()> const& key,
		std::function<std::shared_ptr<awst::Expression>()> const& at,
		std::function<std::shared_ptr<awst::Expression>()> const& size,
		std::string const& have, awst::SourceLocation const& loc);
	/// `box_<op>`, or `app_box_<op>` on the execution context's storage app
	/// (--delegatable copies); `args` follow.
	static std::shared_ptr<awst::IntrinsicCall> boxOp(
		std::string const& op, awst::WType const* type,
		std::vector<std::shared_ptr<awst::Expression>> args, bool appBoxes, awst::SourceLocation const& loc);
	/// `boxOp` on the program's storage: a re-entry frame through its overlay, a copy on its storage app.
	static std::shared_ptr<awst::Expression> profileBoxOp(TypeMapper& types, std::string const& op, awst::WType const* type,
		std::vector<std::shared_ptr<awst::Expression>> args, awst::SourceLocation const& loc);

	/// The slot-derivation hash (mapping entries, array/bytes data):
	/// keccak256, or sha256 under --storage-hash sha256.
	static std::shared_ptr<awst::Expression> slotHash(
		std::shared_ptr<awst::Expression> preimage, TargetProfile const& profile, awst::SourceLocation const& loc);
	/// slotHash of a constant preimage, folded at compile time (32 bytes).
	static std::vector<uint8_t> foldSlotHash(std::vector<uint8_t> const& preimage, TargetProfile const& profile);

	/// Emit a typed storage operation for each index in an exact solc extent.
	/// Tiny extents are unrolled; larger ones share a counted loop body.
	static bool forEachIndex(solidity::u256 const& _count,
		std::vector<std::shared_ptr<awst::Statement>>& _out,
		awst::SourceLocation const& _loc,
		std::function<bool(std::shared_ptr<awst::Expression>,
			std::vector<std::shared_ptr<awst::Statement>>&)> const& _emit);
};

} // namespace puyasol::builder
