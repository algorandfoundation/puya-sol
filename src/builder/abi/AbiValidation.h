#pragma once

/// @file AbiValidation.h
/// ARC4 counterpart of solc's ABI decoder validators at every ARC4
/// boundary: entry parameters, getter keys, constructor arguments and
/// external-call returns. Puya's ARC4FromBytes(validate) owns sizes and tail offsets
/// (canonical encoding); this walker owns the values ARC4 can carry but solc rejects:
///   - bool: its byte is 0x00/0x80; a packed run of tuple/struct bools has zero padding bits;
///   - bool[N] / bool[]: the bits past the length are zero;
///   - enum: v < members, at any depth;
///   - an integer carried wider than declared (sub-64-bit entry carriers as uint64,
///     signed returns as uint256): in range / exactly sign-extended (rejected, not cleaned).
/// Each checked shape is one generated subroutine; Puya decides whether to inline it.

#include "awst/Node.h"
#include "builder/solc/SolcFwd.h"

#include <memory>
#include <vector>

namespace puyasol::builder
{
class TypeMapper;

/// Checks on `value`: a structurally valid ARC4 value of `type` (or its uint64 entry carrier).
void appendArc4Validation(TypeMapper& types, solidity::frontend::Type const* type,
	std::shared_ptr<awst::Expression> value, awst::SourceLocation const& loc,
	std::vector<std::shared_ptr<awst::Statement>>& out);

/// The same for several values carried as one ARC4 tuple (a multi-value return).
void appendArc4Validation(TypeMapper& types, std::vector<solidity::frontend::Type const*> const& members,
	std::shared_ptr<awst::Expression> tuple, awst::SourceLocation const& loc,
	std::vector<std::shared_ptr<awst::Statement>>& out);

/// The same checks plus Puya's ARC4FromBytes(validate) (exact size, canonical offsets) on
/// raw `bytes` of `wireType` (one member: the value itself; several: an ARC4 tuple), as a
/// bool that never fails. For the routed low-level call, which must not revert on bad
/// return data (solc: only a later abi.decode does).
std::shared_ptr<awst::Expression> arc4EncodingValid(TypeMapper& types,
	std::vector<solidity::frontend::Type const*> const& members, awst::WType const* wireType,
	std::shared_ptr<awst::Expression> bytes, awst::SourceLocation const& loc);

} // namespace puyasol::builder
