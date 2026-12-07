#pragma once

#include "builder/ast/SolExpression.h"

#include <libsolidity/ast/AST.h>
#include <libsolidity/ast/Types.h>

namespace puyasol::builder
{

/// Array/mapping index access: arr[i], mapping[key].
/// Handles storage slots (keccak mapping keys), memory and calldata references, value builder dispatch.
class SolIndexAccess: public SolExpression
{
public:
	SolIndexAccess(ContractContext& _ctx, solidity::frontend::IndexAccess const& _node);
	std::shared_ptr<awst::Expression> toAwst();

private:
	solidity::frontend::IndexAccess const& m_indexAccess;

	std::shared_ptr<awst::Expression> handleRegularIndex();
	std::shared_ptr<awst::Expression> handleSlicedIndex();
};

/// arr[start:end] range access.
class SolIndexRangeAccess: public SolExpression
{
public:
	SolIndexRangeAccess(ContractContext& _ctx, solidity::frontend::IndexRangeAccess const& _node);
	std::shared_ptr<awst::Expression> toAwst();

	struct Bounds { std::shared_ptr<awst::Expression> start, end; };
	struct Slice { std::shared_ptr<awst::Expression> base, offset, length; };
	/// Flatten non-byte array slices for indexing/length without materializing them.
	static std::optional<Slice> resolveSlice(ContractContext& _ctx,
		solidity::frontend::Expression const& _source, awst::SourceLocation const& _loc);
	/// Evaluate bounds once, reject wide indexes before narrowing, and assert
	/// solc's start <= end <= parent length even when the result is discarded.
	static Bounds resolveBounds(ContractContext& _ctx,
		solidity::frontend::IndexRangeAccess const& _range,
		std::shared_ptr<awst::Expression> _length, awst::SourceLocation const& _loc);

private:
	solidity::frontend::IndexRangeAccess const& m_rangeAccess;
};

} // namespace puyasol::builder
