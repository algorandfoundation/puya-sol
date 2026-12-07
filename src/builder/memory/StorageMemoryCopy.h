#pragma once

/// @file StorageMemoryCopy.h
/// Storage array/bytes → fresh memory object, streamed: the data is copied
/// page by page (≤ 64 words per box_extract) into the arena, never held as
/// one AVM value, so the copy has no 4 KB bound. Value consumers (ABI
/// returns, abi.encode, events, promoted locals) keep the direct whole-value
/// read; only copies that must be memory references come here.

#include "awst/Node.h"

#include <libsolidity/ast/Types.h>

#include <memory>

namespace puyasol::builder
{
class ContractContext;
struct Context;
class TypeMapper;

/// A storage array or bytes/string whose memory copy may exceed one AVM
/// value: bytes/string, dynamic arrays, and static arrays over 4 KB or with
/// dynamic parts. Static arrays that provably fit keep the single read.
bool storageCopyStreams(TypeMapper& types, solidity::frontend::Type const* source);

struct StorageMemoryCopy
{
	/// Copy the storage object at `handle` (biguint) of storage type `source`
	/// into a fresh memory object; returns its offset (uint64, bound in
	/// ctx.preEffects()). One outlined helper per array shape.
	static std::shared_ptr<awst::Expression> copy(ContractContext& ctx, Context& scope,
		std::shared_ptr<awst::Expression> handle, solidity::frontend::Type const* source,
		awst::SourceLocation const& loc);
};

} // namespace puyasol::builder
