#pragma once

/// @file SolIntType.h
/// First-class descriptor for a Solidity integer type: {bit-width, signedness}.
///
/// The AWST `WType` layer collapses every integer to a WIDTH TIER (`uint64` for
/// N<=64, `biguint` for N>64) and drops signedness on the native path. Construct
/// a SolIntType from whichever representation you have (`fromSol` / `fromArc4`)
/// and query {bits, isSigned} and the width-tier / modulus facts from it.

#include "awst/WType.h"

#include <optional>
#include <utility>

namespace solidity::frontend
{
class Type;
}

namespace puyasol::builder
{

struct SolIntType
{
	unsigned bits = 0;
	bool isSigned = false;

	/// True when this integer is backed by `biguint` (N>64) rather than `uint64`.
	/// This is the boundary the arithmetic paths branch on ("needs the biguint path").
	bool biguintBacked() const { return bits > 64; }

	/// Build from a solc `Type` (unwrapping UDVTs). Returns nullopt when `_type`
	/// is not an integer type (e.g. a bool / address / rational literal), so
	/// callers can fall through to their own handling.
	static std::optional<SolIntType> fromSol(solidity::frontend::Type const* _type);

	/// Like `fromSol`, but also treats an ENUM as its ABI encoding integer type
	/// (`enum` → its `encodingType()`, an unsigned `uintN`). For the ABI-boundary
	/// sites that need "integer OR enum-as-integer"; `fromSol` returns nullopt for enums.
	static std::optional<SolIntType> fromSolOrEnum(solidity::frontend::Type const* _type);

	/// Build from an ARC4 integer WType (signedness from `ARC4UIntN::isSigned()`).
	/// Returns nullopt for a null / non-int WType.
	static std::optional<SolIntType> fromArc4(awst::WType const* _type);
};

} // namespace puyasol::builder
