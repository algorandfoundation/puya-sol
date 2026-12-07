#pragma once

#include "builder/context/ContractContext.h"

#include <libsolidity/ast/AST.h>

#include <memory>
#include <string>
#include <utility>
#include <vector>

namespace puyasol::builder
{

/// Utilities for compound assignment and the ARC4 encoding of values held in ARC4 aggregates.
class AssignmentHelper
{
public:
	/// `current op rhs` through the target type's builder; `_rhsSolType` is the type `_rhs` is carried in (the
	/// target's, or its own for the amount of a shift).
	static std::shared_ptr<awst::Expression> computeCompound(
		ContractContext& _ctx,
		solidity::frontend::Token _op,
		solidity::frontend::Type const* _targetSolType,
		std::shared_ptr<awst::Expression> _current,
		solidity::frontend::Type const* _rhsSolType,
		std::shared_ptr<awst::Expression> _rhs,
		awst::SourceLocation const& _loc);

	/// ARC4-encode `_value` as `_target` when needed:
	/// structural-equivalence no-op, string→bytes, arc4 array element-width
	/// widening, uint64→arc4.uintN narrowing, bytes→dynamic byte-array
	/// header build, else plain ARC4Encode. Shared by a write to a non-slot
	/// destination, inline arrays, struct constructors and the value of a `push`.
	static std::shared_ptr<awst::Expression> arc4EncodeForType(
		ContractContext& _ctx,
		std::shared_ptr<awst::Expression> _value,
		awst::WType const* _target,
		awst::SourceLocation const& _loc);
};

} // namespace puyasol::builder
