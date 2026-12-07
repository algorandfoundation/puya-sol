#pragma once

/// @file MemoryReference.h
/// Memory objects by offset: a copy from storage or from another memory object into a fresh object, and the
/// value read at an offset. Resolving an expression to its reference is ast/MemoryOperand.

#include "awst/Node.h"

#include <libsolidity/ast/Types.h>

#include <memory>

namespace puyasol::builder
{
class ContractContext;
struct Context;

class MemoryReference
{
public:
	/// Copy the storage object at `slot` into a fresh memory object of `type`; its offset.
	static std::shared_ptr<awst::Expression> copyFromStorage(
		ContractContext& ctx, Context& scope, std::shared_ptr<awst::Expression> slot,
		solidity::frontend::Type const* storageType, solidity::frontend::Type const* type,
		awst::SourceLocation const& loc);

	/// Copy the memory object at `offset` into a fresh memory object of `type`; its offset. What an
	/// ABI-encoded callee with a memory parameter receives: the content as it is when the call is encoded. The
	/// copy is made memory to memory; only an object with reference parts still passes through one value.
	static std::shared_ptr<awst::Expression> copyFromMemory(
		ContractContext& ctx, std::shared_ptr<awst::Expression> offset,
		solidity::frontend::Type const* sourceType, solidity::frontend::Type const* type,
		awst::SourceLocation const& loc);

	/// Materialise a VALUE read from the arena at `_off` for Solidity type
	/// `_solType` (materializeEvmMemoryValue: a word leaf decodes its word;
	/// bytes, arrays and structs read through a shared memory-decode helper).
	/// Returns nullptr when the type has no memory reading (error logged; the
	/// caller falls back / passes a sub-offset). Consumes `_off`.
	static std::shared_ptr<awst::Expression> readArenaValue(
		ContractContext& _ctx, std::shared_ptr<awst::Expression> _off,
		solidity::frontend::Type const* _solType,
		awst::SourceLocation const& _loc);
};

} // namespace puyasol::builder
