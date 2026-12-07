#pragma once

/// @file TypeCoercion.h
/// Centralised type coercion / conversion utilities for AWST expressions.
///
/// All WType→WType transforms live here so that callers (ContractBuilder,
/// construct classes, value builders, AssemblyBuilder) share one
/// implementation instead of copy-pasting padding / casting / sign-extension
/// logic in every visitor.

#include "awst/Node.h"
#include "builder/types/IntCoercion.h"

#include <libsolutil/Numeric.h>

#include <functional>
#include <memory>
#include <optional>
#include <string>
#include <utility>
#include <vector>

namespace solidity::frontend
{
class Type;
}

namespace puyasol::builder
{

class TypeMapper;

class TypeCoercion
{
public:
	// ── Numeric ──────────────────────────────────────────────────

	/// The message of an enum range check, wherever one is emitted.
	static constexpr char enumOutOfRange[] = "enum out of range";
	/// Validate an enum ordinal at solc conversion/encoding boundaries, before
	/// narrowing its numeric carrier. Non-enum types pass through unchanged.
	/// With effects, emit an explicit assertion even if the value is discarded.
	/// A value that arrives through a check against a bound no larger (the bound travels on the node that
	/// checked it) is not checked again.
	static std::shared_ptr<awst::Expression> checkedEnum(
		std::shared_ptr<awst::Expression> value,
		solidity::frontend::Type const* type, awst::SourceLocation const& loc,
		std::vector<std::shared_ptr<awst::Statement>>* effects = nullptr);

	/// Adapt scalar representations (integers, bytes, strings and addresses).
	/// Semantic conversion legality belongs to solc/convertValue. A pair of types
	/// no rule converts is a compile error (the expression is returned unchanged).
	static std::shared_ptr<awst::Expression> coerceScalar(
		std::shared_ptr<awst::Expression> _expr,
		awst::WType const* _targetType,
		awst::SourceLocation const& _loc
	);

	// ── Bytes ────────────────────────────────────────────────────

	/// Low-N-byte big-endian bytes of a non-negative integer-literal decimal
	/// string (for `bytesN x = <intlit>`). Re-parses via solidity::u256
	/// (boost::multiprecision) rather than a hand-rolled digit loop; bytes
	/// beyond N are dropped, missing high bytes stay 0. N<=32 so it fits u256.
	static std::vector<uint8_t> intLiteralToBytesN(std::string const& _decimal, int _n);

	/// Coerce an expression's type to match a target type for assignment.
	/// Handles: IntegerConstant→BytesConstant(bytes[N]), string→bytes,
	/// uint64/biguint numeric casts, ReinterpretCast for bytes-compatible types.
	/// Returns the original expression if no coercion needed. A pair of types no
	/// rule converts is a compile error.
	static std::shared_ptr<awst::Expression> coerceForAssignment(
		std::shared_ptr<awst::Expression> _expr,
		awst::WType const* _targetType,
		awst::SourceLocation const& _loc,
		std::vector<std::shared_ptr<awst::Statement>>* _pre = nullptr
	);

	// ── Defaults ─────────────────────────────────────────────────

	/// Type-correct default value expression (0 / false / empty bytes / …).
	static std::shared_ptr<awst::Expression> makeDefaultValue(
		awst::WType const* _type,
		awst::SourceLocation const& _loc
	);

private:
	/// Threshold (bytes) above which default zero values are emitted as
	/// runtime `bzero(N)` instead of a baked-in BytesConstant (Puya folds
	/// `bzero` into a constant only under its `expand_all_bytes` option).
	static constexpr int kLargeBytesRuntimeThreshold = 64;
};

} // namespace puyasol::builder
