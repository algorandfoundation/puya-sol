#pragma once

#include "builder/context/TranslationContext.h"
#include "builder/context/ContractContext.h"
#include "builder/avm/BuilderOps.h"
#include "builder/types/SolIntType.h"
#include "awst/Node.h"

#include <libsolidity/ast/Types.h>

namespace puyasol::builder
{

/// The operations of one Solidity integer type (uint8..uint256, int8..int256).
/// binary_op: uint64/biguint arithmetic; setbit-based shifts; square-and-multiply exp;
///   wrapping sub; unchecked wrapping. compare: XOR-sign-bit for signed ordering.
///   Overflow check for narrow types; mixed-width promotion.
/// The integer descriptor is the SolIntType carrier (m_int); the biguint-backed
/// question is DERIVED from it (bits>64), never stored separately.
class SolIntegerBuilder
{
public:
	SolIntegerBuilder(ContractContext& _ctx, solidity::frontend::IntegerType const* _intType)
		: m_ctx(_ctx), m_scope(_ctx.scope()), m_intType(_intType), m_int{_intType->numBits(), _intType->isSigned()}
	{
	}

	/// `lhs {op} rhs`. `otherInt` is the type of `rhs`; null (not an integer) returns null.
	std::shared_ptr<awst::Expression> binary_op(
		std::shared_ptr<awst::Expression> lhs, solidity::frontend::IntegerType const* otherInt,
		std::shared_ptr<awst::Expression> rhs, BuilderBinaryOp _op, awst::SourceLocation const& _loc);

	/// `lhs {cmp} rhs`, with `otherInt` as above.
	std::shared_ptr<awst::Expression> compare(
		std::shared_ptr<awst::Expression> lhs, solidity::frontend::IntegerType const* otherInt,
		std::shared_ptr<awst::Expression> rhs, BuilderComparisonOp _op, awst::SourceLocation const& _loc);

	/// `{op} value` for Token::Sub and Token::BitNot; null for another operator.
	std::shared_ptr<awst::Expression> unary_op(
		std::shared_ptr<awst::Expression> _value, Token _op, awst::SourceLocation const& _loc);

private:
	ContractContext& m_ctx;
	/// Innermost scope at construction, including its checked/unchecked mode.
	Context& m_scope;
	solidity::frontend::IntegerType const* m_intType;
	SolIntType m_int;

	// Biguint promotion is the shared promoteToBiguint (BigUIntMathHelpers).

	/// Emit overflow check for narrow integer types.
	/// Adds assert(result <= max) to the current pre-effect frame (inline
	/// comma expression for biguint-backed types).
	/// Returns the (possibly temp-var-wrapped) result expression.
	std::shared_ptr<awst::Expression> emitOverflowCheck(
		std::shared_ptr<awst::Expression> _result,
		BuilderBinaryOp _op,
		awst::SourceLocation const& _loc);

	// ── binary_op rungs (SolIntegerBuilder.cpp), one per operator family,
	// dispatched in binary_op's check order. Operands arrive resolved (and
	// in source order); the biguint rungs get `_lhs` promoted
	// to biguint — and `_rhs` too, except the shift rung (amount stays
	// uint64). An unsigned or shift rung's result goes through canonical(). ──

	/// The rung result in the type's canonical carrier form: narrowed to a
	/// uint64 carrier, then a wrapping op (unchecked + - * **, any <<) reduced
	/// to the type width (mask, or sign extension for signed `<<`).
	std::shared_ptr<awst::Expression> canonical(
		std::shared_ptr<awst::Expression> _result, BuilderBinaryOp _op, awst::SourceLocation const& _loc);

	/// biguint `<<` / `>>`: clamped amount, SAR for signed `>>`.
	std::shared_ptr<awst::Expression> buildBigUIntShiftOp(
		BuilderBinaryOp _op, std::shared_ptr<awst::Expression> _lhs,
		std::shared_ptr<awst::Expression> _rhs, awst::SourceLocation const& _loc);
	/// Unsigned ≤ 64-bit `<<` / `>>` on the AVM shifts: 0 from amount 64 on
	/// (the opcodes trap there).
	std::shared_ptr<awst::Expression> buildUInt64ShiftOp(
		BuilderBinaryOp _op, std::shared_ptr<awst::Expression> _lhs,
		std::shared_ptr<awst::Expression> _rhs, awst::SourceLocation const& _loc);
	/// biguint `**`: square-and-multiply + overflow check.
	std::shared_ptr<awst::Expression> buildBigUIntPowOp(
		std::shared_ptr<awst::Expression> _lhs, std::shared_ptr<awst::Expression> _rhs,
		awst::SourceLocation const& _loc);
	/// Signed `**`: magnitude, signed range check and canonical two's complement.
	std::shared_ptr<awst::Expression> buildSignedPowOp(
		std::shared_ptr<awst::Expression> _lhs, std::shared_ptr<awst::Expression> _rhs,
		awst::SourceLocation const& _loc);
	/// Remaining biguint ops (add / mult / div / mod / bitwise) as a
	/// BigUIntBinaryOperation + unchecked uint256 Add/Mult wrap + overflow check.
	std::shared_ptr<awst::Expression> buildBigUIntArithBitwiseOp(
		BuilderBinaryOp _op, std::shared_ptr<awst::Expression> _lhs,
		std::shared_ptr<awst::Expression> _rhs, awst::SourceLocation const& _loc);
	/// uint64 `**` on the operation node built by the table rung (`_e` has
	/// left/right set): unchecked → biguint exp;
	/// checked → native `exp` with the `0**0 = 1` guard + overflow check.
	std::shared_ptr<awst::Expression> buildUInt64PowOp(
		std::shared_ptr<awst::UInt64BinaryOperation> _e, awst::SourceLocation const& _loc);
	/// The uint64 opcode table (add / sub with its unchecked sub-word wrap /
	/// mult / div / mod / shifts / bitwise; `**` delegates to buildUInt64PowOp)
	/// + overflow check.
	std::shared_ptr<awst::Expression> buildUInt64ArithBitwiseOp(
		BuilderBinaryOp _op, std::shared_ptr<awst::Expression> _lhs,
		std::shared_ptr<awst::Expression> _rhs, awst::SourceLocation const& _loc);
};

} // namespace puyasol::builder
