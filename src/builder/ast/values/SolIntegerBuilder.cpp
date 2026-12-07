/// @file SolIntegerBuilder.cpp
/// Solidity integer type builder — handles all int/uint operations with full
/// Solidity semantics including overflow checking, signed comparison, wrapping.

#include "builder/ast/values/SolIntegerBuilder.h"
#include "builder/ast/values/SolValueBuilders.h"
#include "awst/NameGen.h"
#include "builder/avm/BigUIntMathHelpers.h"

#include "builder/types/TypeCoercion.h"
#include "builder/solc/SolcTypes.h"

#include <libsolidity/ast/TypeProvider.h>
#include <libsolutil/Numeric.h>
#include <sstream>
#include <stdexcept>

namespace puyasol::builder
{

// ─────────────────────────────────────────────────────────────────────
// binary_op
// ─────────────────────────────────────────────────────────────────────

std::shared_ptr<awst::Expression> SolIntegerBuilder::binary_op(
	std::shared_ptr<awst::Expression> lhs, solidity::frontend::IntegerType const* otherInt,
	std::shared_ptr<awst::Expression> rhs, BuilderBinaryOp _op, awst::SourceLocation const& _loc)
{
	if (!otherInt)
		return nullptr;

	bool otherIsBigUInt = otherInt->numBits() > 64;
	// Shifts default to the biguint path: uint64 `shl`/`shr` fail for an amount >= 64, where
	// Solidity saturates to 0 (or sign-fills) and never reverts.
	bool needsBigUInt = m_int.biguintBacked() || otherIsBigUInt
		|| _op == BuilderBinaryOp::LShift || _op == BuilderBinaryOp::RShift;

	// Unsigned ≤ 64-bit values shift natively; the biguint form below costs
	// 12–16 opcodes and a 32-byte constant per site.
	if ((_op == BuilderBinaryOp::LShift || _op == BuilderBinaryOp::RShift)
		&& !m_int.biguintBacked() && !m_int.isSigned)
		return canonical(buildUInt64ShiftOp(_op, std::move(lhs), std::move(rhs), _loc), _op, _loc);
	if (_op == BuilderBinaryOp::FloorDiv || _op == BuilderBinaryOp::Mod)
	{
		// Solidity's zero-divisor panic is observable even when the quotient
		// is unused. Keep it explicit: the backend may DCE the arithmetic op.
		auto pin = [&](auto value) { return m_ctx.emitSequencedOperand({}, std::move(value), true, _loc); };
		if (m_ctx.viaIRSequencing()) { lhs = pin(std::move(lhs)); rhs = pin(std::move(rhs)); }
		else { rhs = pin(std::move(rhs)); lhs = pin(std::move(lhs)); }
		m_ctx.queuePreExpression(awst::makeAssert(awst::makeNumericCompare(rhs,
			awst::NumericComparison::Ne, awst::makeIntegerConstant("0", _loc, rhs->wtype), _loc),
			_loc, "division by zero (Panic 0x12)"), _loc);
	}

	// These operations reuse operands for sign, range or 0**0 checks.
	if (m_int.isSigned || _op == BuilderBinaryOp::Pow)
	{
		lhs = awst::makeEvalOnce(std::move(lhs), _loc);
		rhs = awst::makeEvalOnce(std::move(rhs), _loc);
	}
	if (m_int.isSigned)
	{
		// Puya's signed-multiply codegen needs a real local for a complex
		// left operand; SingleEvaluation alone can miscount stack slots.
		if (_op == BuilderBinaryOp::Mult
			&& dynamic_cast<awst::SingleEvaluation const*>(lhs.get()))
			lhs = m_ctx.emitSequencedOperand({}, std::move(lhs), true, _loc);
		if (_op == BuilderBinaryOp::Add || _op == BuilderBinaryOp::Sub || _op == BuilderBinaryOp::Mult)
			return buildSignedArithmetic(m_ctx, m_scope.isUnchecked(), _op,
				std::move(lhs), std::move(rhs), m_int.bits, _loc);
		if (_op == BuilderBinaryOp::Pow)
			return buildSignedPowOp(std::move(lhs), std::move(rhs), _loc);
		// At most 64 bits: `/`, `%` and `>>` on the 64-bit two's complement carriers, not through 256 bits.
		if (!m_int.biguintBacked() && !otherIsBigUInt && (_op == BuilderBinaryOp::FloorDiv || _op == BuilderBinaryOp::Mod))
			return buildSignedModDiv64(m_ctx.typeMapper, std::move(lhs), std::move(rhs), _op, m_int.bits,
				!m_scope.isUnchecked(), _loc);
		if (!m_int.biguintBacked() && _op == BuilderBinaryOp::RShift)
			return buildArithmeticShiftRight64(m_ctx.typeMapper, std::move(lhs),
				shiftAmountToUint64(std::move(rhs), _loc), _loc);
	}

	// ── BigUInt path: rungs in shape order (shift → signed div/mod → sub → pow → rest) ──
	if (needsBigUInt)
	{
		lhs = promoteToBiguint(std::move(lhs), _loc);

		// Shift amount stays uint64 (don't promote) — the shift rung clamps it.
		if (_op == BuilderBinaryOp::LShift || _op == BuilderBinaryOp::RShift)
			return canonical(buildBigUIntShiftOp(_op, std::move(lhs), std::move(rhs), _loc), _op, _loc);

		rhs = promoteToBiguint(std::move(rhs), _loc);

		if (m_int.isSigned && (_op == BuilderBinaryOp::Mod || _op == BuilderBinaryOp::FloorDiv))
			return buildSignedModDiv(m_ctx.typeMapper, std::move(lhs), std::move(rhs), _op, m_int.bits,
				!m_scope.isUnchecked(), _loc);
		if (_op == BuilderBinaryOp::Sub)
			return canonical(buildWrappingSubtract(m_ctx, m_scope.isUnchecked(), std::move(lhs), std::move(rhs), _loc), _op, _loc);
		if (_op == BuilderBinaryOp::Pow)
			return canonical(buildBigUIntPowOp(std::move(lhs), std::move(rhs), _loc), _op, _loc);
		return canonical(buildBigUIntArithBitwiseOp(_op, std::move(lhs), std::move(rhs), _loc), _op, _loc);
	}

	// Widen whenever the intermediate can overflow AVM uint64. Products of
	// uint40/48/56 need this too.
	if (m_scope.isUnchecked() && !m_int.isSigned
		&& ((_op == BuilderBinaryOp::Add && m_int.bits == 64)
			|| (_op == BuilderBinaryOp::Mult && m_int.bits + otherInt->numBits() > 64)))
		return canonical(lowWord(_op == BuilderBinaryOp::Add ? "addw" : "mulw",
			TypeCoercion::coerceScalar(std::move(lhs), awst::WType::uint64Type(), _loc),
			TypeCoercion::coerceScalar(std::move(rhs), awst::WType::uint64Type(), _loc), _loc), _op, _loc);
	return canonical(buildUInt64ArithBitwiseOp(_op, std::move(lhs), std::move(rhs), _loc), _op, _loc);
}

std::shared_ptr<awst::Expression> SolIntegerBuilder::canonical(
	std::shared_ptr<awst::Expression> _result, BuilderBinaryOp _op, awst::SourceLocation const& _loc)
{
	bool const wraps = _op == BuilderBinaryOp::LShift || (m_scope.isUnchecked() && (_op == BuilderBinaryOp::Add
		|| _op == BuilderBinaryOp::Sub || _op == BuilderBinaryOp::Mult || _op == BuilderBinaryOp::Pow));
	bool const wide = _result->wtype == awst::WType::biguintType();
	// Unsigned: reduce before narrowing, which is then a plain btoi.
	if (wraps && !m_int.isSigned && m_int.bits < (wide ? 256u : 64u))
		_result = wide ? IntCoercion::maskUnsignedToWidth(std::move(_result), m_int.bits, _loc)
			: awst::makeMaskToBits(std::move(_result), static_cast<int>(m_int.bits), _loc);
	if (!m_int.biguintBacked() && wide)
		_result = IntCoercion::wordToUInt64(std::move(_result), _loc);
	// Signed: extend on the (narrower) carrier.
	if (!wraps || !m_int.isSigned) return _result;
	return _result->wtype == awst::WType::biguintType()
		? IntCoercion::signExtendToUint256(std::move(_result), m_int.bits, _loc)
		: IntCoercion::signExtendToUint64(std::move(_result), m_int.bits, _loc);
}

// ── binary_op rungs ──────────────────────────────────────────────────

std::shared_ptr<awst::Expression> SolIntegerBuilder::buildBigUIntShiftOp(
	BuilderBinaryOp _op, std::shared_ptr<awst::Expression> _lhs,
	std::shared_ptr<awst::Expression> _rhs, awst::SourceLocation const& _loc)
{
	// Shift amount stays uint64 (don't promote) — but a biguint-typed amount
	// must be CLAMPED, not low-64-truncated: `x >> 2^128` would shift by 0 where
	// EVM saturates for any amount >= 256. shiftAmountToUint64 selects 256
	// for huge amounts, which the shift builders below saturate on.
	auto shiftAmt = shiftAmountToUint64(std::move(_rhs), _loc);
	// Signed >> = SAR (sign-filling) of the 256-bit sign extension, whose negativity
	// test (v >= 2^255) then sees the sign (int8(-1) >> 256 == -1, not 0); its result
	// is canonical. Logical FloorDiv would zero-fill negatives.
	if (m_int.isSigned && _op == BuilderBinaryOp::RShift)
		return buildBigUIntArithmeticShiftRight(m_ctx.typeMapper,
			IntCoercion::signExtendToUint256(std::move(_lhs), m_int.bits, _loc), std::move(shiftAmt), _loc);
	return buildBigUIntShift(m_ctx.typeMapper, std::move(_lhs), std::move(shiftAmt), _op == BuilderBinaryOp::LShift, _loc);
}

std::shared_ptr<awst::Expression> SolIntegerBuilder::buildUInt64ShiftOp(
	BuilderBinaryOp _op, std::shared_ptr<awst::Expression> _lhs,
	std::shared_ptr<awst::Expression> _rhs, awst::SourceLocation const& _loc)
{
	auto* u64 = awst::WType::uint64Type();
	bool const left = _op == BuilderBinaryOp::LShift;
	auto value = TypeCoercion::coerceScalar(std::move(_lhs), u64, _loc);
	// The amount feeds the guard and the shift; a huge biguint amount selects 256.
	auto amount = awst::makeEvalOnce(shiftAmountToUint64(std::move(_rhs), _loc), _loc);
	auto shifted = [&](std::shared_ptr<awst::Expression> v) {
		return awst::makeUInt64BinOp(std::move(v),
			left ? awst::UInt64BinaryOperator::LShift : awst::UInt64BinaryOperator::RShift, amount, _loc);
	};
	// The value is pinned eagerly: the saturation branch would not evaluate it. A constant amount folds in the
	// backend (the comparison, then the branch not taken).
	auto const v = awst::Local::fresh("__shift_v_", "SolIntegerBuilder.shift", u64);
	auto bindV = awst::makeAssignmentExpression(v.at(_loc), std::move(value), _loc, u64);
	auto guarded = awst::makeConditional(
		awst::makeNumericCompare(amount, awst::NumericComparison::Lt, awst::makeIntegerConstant("64", _loc), _loc),
		shifted(v.at(_loc)), awst::makeZero(_loc), u64, _loc);
	return awst::makeCommaExpression(u64, _loc, {std::move(bindV), std::move(guarded)});
}

std::shared_ptr<awst::Expression> SolIntegerBuilder::buildBigUIntPowOp(
	std::shared_ptr<awst::Expression> _lhs, std::shared_ptr<awst::Expression> _rhs,
	awst::SourceLocation const& _loc)
{
	// Unchecked exp wraps mod 2^256; canonical() reduces it to the type width and
	// narrows a uint64 base (a wide exponent keeps the base's type).
	return emitOverflowCheck(buildBigUIntExp(m_ctx.typeMapper, m_scope.isUnchecked(),
		std::move(_lhs), std::move(_rhs), _loc), BuilderBinaryOp::Pow, _loc);
}

std::shared_ptr<awst::Expression> SolIntegerBuilder::buildSignedPowOp(
	std::shared_ptr<awst::Expression> base, std::shared_ptr<awst::Expression> exponent,
	awst::SourceLocation const& loc)
{
	auto const [modulus, half] = IntCoercion::pow2NAndHalf(m_int.bits);
	auto constant = [&](std::string const& value) {
		return awst::makeIntegerConstant(value, loc, awst::WType::biguintType());
	};
	base = promoteToBiguint(std::move(base), loc);
	exponent = promoteToBiguint(std::move(exponent), loc);
	if (m_int.bits < 256)
		base = awst::makeBigUIntBinOp(std::move(base), awst::BigUIntBinaryOperator::Mod, constant(modulus), loc);
	// The sign logic below reads base, exponent and the power inside short-circuit `&&` and conditional branches.
	// An operand evaluated once (a SingleEvaluation, such as an unchecked narrow `18 - d`) would be computed where it
	// is first read, in one of those branches, and be undefined on the other path ("used but never defined"). Pin
	// them where the power is evaluated.
	base = m_ctx.emitSequencedOperand({}, std::move(base), true, loc);
	exponent = m_ctx.emitSequencedOperand({}, std::move(exponent), true, loc);
	auto negative = awst::makeNumericCompare(base, awst::NumericComparison::Gte, constant(half), loc);
	auto magnitude = awst::makeConditional(negative,
		awst::makeBigUIntBinOp(constant(modulus), awst::BigUIntBinaryOperator::Sub, base, loc),
		base, awst::WType::biguintType(), loc);
	auto odd = awst::makeNumericCompare(awst::makeBigUIntBinOp(exponent,
		awst::BigUIntBinaryOperator::Mod, constant("2"), loc),
		awst::NumericComparison::Ne, constant("0"), loc);
	auto resultNegative = awst::makeBoolBinOp(negative, awst::BinaryBooleanOperator::And, odd, loc);
	auto result = buildBigUIntExp(m_ctx.typeMapper, m_scope.isUnchecked(), std::move(magnitude), exponent, loc);
	// Wrap before negation, which otherwise underflows for an overflowing magnitude.
	if (m_scope.isUnchecked() && m_int.bits < 256)
		result = awst::makeBigUIntBinOp(std::move(result), awst::BigUIntBinaryOperator::Mod, constant(modulus), loc);
	result = m_ctx.emitSequencedOperand({}, std::move(result), true, loc);
	if (!m_scope.isUnchecked())
	{
		auto inRange = awst::makeConditional(resultNegative,
			awst::makeNumericCompare(result, awst::NumericComparison::Lte, constant(half), loc),
			awst::makeNumericCompare(result, awst::NumericComparison::Lt, constant(half), loc),
			awst::WType::boolType(), loc);
		m_ctx.queuePreExpression(awst::makeAssert(inRange, loc, "signed exp overflow"), loc);
	}
	auto negate = awst::makeBoolBinOp(resultNegative, awst::BinaryBooleanOperator::And,
		awst::makeNumericCompare(result, awst::NumericComparison::Ne, constant("0"), loc), loc);
	result = awst::makeConditional(negate,
		awst::makeBigUIntBinOp(constant(modulus), awst::BigUIntBinaryOperator::Sub, result, loc),
		result, awst::WType::biguintType(), loc);
	// Every consumer receives the native carrier's canonical two's complement,
	// including when the power is a subexpression rather than a whole return.
	result = IntCoercion::signExtendToUint256(std::move(result), m_int.bits, loc);
	if (!m_int.biguintBacked())
		result = TypeCoercion::coerceScalar(std::move(result), awst::WType::uint64Type(), loc);
	return result;
}

std::shared_ptr<awst::Expression> SolIntegerBuilder::buildBigUIntArithBitwiseOp(
	BuilderBinaryOp _op, std::shared_ptr<awst::Expression> _lhs,
	std::shared_ptr<awst::Expression> _rhs, awst::SourceLocation const& _loc)
{
	awst::BigUIntBinaryOperator bigOp;
	switch (_op)
	{
	case BuilderBinaryOp::Add: bigOp = awst::BigUIntBinaryOperator::Add; break;
	case BuilderBinaryOp::Mult: bigOp = awst::BigUIntBinaryOperator::Mult; break;
	case BuilderBinaryOp::FloorDiv: bigOp = awst::BigUIntBinaryOperator::FloorDiv; break;
	case BuilderBinaryOp::Mod: bigOp = awst::BigUIntBinaryOperator::Mod; break;
	case BuilderBinaryOp::BitOr: bigOp = awst::BigUIntBinaryOperator::BitOr; break;
	case BuilderBinaryOp::BitXor: bigOp = awst::BigUIntBinaryOperator::BitXor; break;
	case BuilderBinaryOp::BitAnd: bigOp = awst::BigUIntBinaryOperator::BitAnd; break;
	default: throw std::logic_error("buildBigUIntArithBitwiseOp: operator has its own rung");
	}
	std::shared_ptr<awst::Expression> result = awst::makeBigUIntBinOp(std::move(_lhs), bigOp, std::move(_rhs), _loc);
	// Unchecked uint256 wraps at the word; a narrower width at canonical(). A consumer
	// such as `(a*~c)/x` must not see a too-wide value.
	if (m_scope.isUnchecked() && m_int.bits == 256
		&& (_op == BuilderBinaryOp::Add || _op == BuilderBinaryOp::Mult))
		result = wrapMod256(std::move(result), _loc);
	return emitOverflowCheck(std::move(result), _op, _loc);
}

std::shared_ptr<awst::Expression> SolIntegerBuilder::buildUInt64PowOp(
	std::shared_ptr<awst::UInt64BinaryOperation> _e, awst::SourceLocation const& _loc)
{
	// Unchecked exp: AVM `exp` asserts on overflow where Solidity wraps. Route through
	// biguint square-and-multiply; canonical() reduces it to the type width.
	if (m_scope.isUnchecked())
		return buildBigUIntPowOp(std::move(_e->left), std::move(_e->right), _loc);

	// AVM `exp` asserts on 0^0; Solidity defines 0**0=1. Branch-free: a zero exponent takes base 1
	// (`select`, which Puya folds for a constant exponent). A conditional around `exp` would let Puya drop
	// the trap of an unused overflowing power even at O0; a bare `exp` stays like `+`/`*`. A
	// constant nonzero base or exponent cannot make 0^0.
	auto const nonzeroConstant = [](awst::Expression const* _x) {
		while (auto const* once = dynamic_cast<awst::SingleEvaluation const*>(_x)) _x = once->source.get();
		auto const* c = dynamic_cast<awst::IntegerConstant const*>(_x);
		return c && c->value.find_first_not_of('0') != std::string::npos;
	};
	if (!nonzeroConstant(_e->left.get()) && !nonzeroConstant(_e->right.get()))
		_e->left = awst::makeIntrinsicCall("select", awst::WType::uint64Type(), _loc,
			{awst::makeOne(_loc), std::move(_e->left), _e->right});
	_e->op = awst::UInt64BinaryOperator::Pow;
	return emitOverflowCheck(std::move(_e), BuilderBinaryOp::Pow, _loc);
}

std::shared_ptr<awst::Expression> SolIntegerBuilder::buildUInt64ArithBitwiseOp(
	BuilderBinaryOp _op, std::shared_ptr<awst::Expression> _lhs,
	std::shared_ptr<awst::Expression> _rhs, awst::SourceLocation const& _loc)
{
	auto e = awst::makeUInt64BinOp(std::move(_lhs), _op, std::move(_rhs), _loc);

	// Exp is its own rung: both of its shapes return from inside it.
	if (_op == BuilderBinaryOp::Pow)
		return buildUInt64PowOp(std::move(e), _loc);
	// Unchecked unsigned sub wraps where AVM `-` panics on underflow. At 64
	// bits: a - b mod 2^64 is the low word of a + (2^64 - b), and 2^64 - b the
	// low word of ~b + 1 (0 for b = 0). Narrower: (a + 2^N - b) cannot overflow,
	// and canonical() reduces it.
	if (_op == BuilderBinaryOp::Sub && m_scope.isUnchecked() && !m_int.isSigned && m_int.bits == 64)
	{
		auto negated = lowWord("addw", awst::makeUInt64BinOp(std::move(e->right), awst::UInt64BinaryOperator::BitXor,
			awst::makeIntegerConstant(~uint64_t{0}, _loc), _loc), awst::makeOne(_loc), _loc);
		return lowWord("addw", std::move(e->left), std::move(negated), _loc);
	}
	if (_op == BuilderBinaryOp::Sub && m_scope.isUnchecked() && m_int.bits < 64)
		e->left = awst::makeUInt64BinOp(std::move(e->left), awst::UInt64BinaryOperator::Add,
			awst::makeIntegerConstant(uint64_t(1) << m_int.bits, _loc), _loc);

	return emitOverflowCheck(std::move(e), _op, _loc);
}

// ─────────────────────────────────────────────────────────────────────
// compare — includes signed comparison via XOR with sign bit
// ─────────────────────────────────────────────────────────────────────

std::shared_ptr<awst::Expression> SolIntegerBuilder::compare(
	std::shared_ptr<awst::Expression> lhs, solidity::frontend::IntegerType const* otherInt,
	std::shared_ptr<awst::Expression> rhs, BuilderComparisonOp _op, awst::SourceLocation const& _loc)
{
	if (!otherInt)
		return nullptr;

	bool otherIsBigUInt = otherInt->numBits() > 64;
	bool needsBigUInt = m_int.biguintBacked() || otherIsBigUInt;
	bool isSigned = m_int.isSigned || otherInt->isSigned();

	// Operands arrive at solc's commonType, canonical (SolBinaryOperation's
	// coerceToCommonInt): only the biguint promotion and the signed-ordering
	// sign-bit XOR remain.

	if (needsBigUInt)
	{
		lhs = promoteToBiguint(std::move(lhs), _loc);
		rhs = promoteToBiguint(std::move(rhs), _loc);
	}

	bool isOrderingOp = (_op == BuilderComparisonOp::Lt || _op == BuilderComparisonOp::Lte
		|| _op == BuilderComparisonOp::Gt || _op == BuilderComparisonOp::Gte);

	// Ordering additionally XORs the sign bit to convert signed → unsigned ordering
	// (operands are already canonical above; equality compares them directly).
	if (isSigned && isOrderingOp)
	{
		lhs = IntCoercion::signedOrderOperand(std::move(lhs), needsBigUInt, _loc);
		rhs = IntCoercion::signedOrderOperand(std::move(rhs), needsBigUInt, _loc);
	}

	return awst::makeNumericCompare(std::move(lhs), _op, std::move(rhs), _loc);
}

// ─────────────────────────────────────────────────────────────────────
// unary_op
// ─────────────────────────────────────────────────────────────────────

std::shared_ptr<awst::Expression> SolIntegerBuilder::unary_op(
	std::shared_ptr<awst::Expression> _value, Token _op, awst::SourceLocation const& _loc)
{
	if (_op != Token::Sub && _op != Token::BitNot)
		return nullptr;

	auto* carrier = m_int.biguintBacked()
		? awst::WType::biguintType() : awst::WType::uint64Type();
	// The uint64 carrier is canonical 64-bit two's complement wherever it is
	// produced; the biguint one is re-canonicalised around the operation.
	auto operand = awst::makeEvalOnce(m_int.biguintBacked()
		? IntCoercion::coerceToCommonInt(std::move(_value), m_intType, carrier, _loc) : std::move(_value), _loc);
	// solc checks the declared signed width, not just the AVM carrier.
	// Normalize first: a narrow shift/complement can have dirty upper bits.
	if (_op == Token::Sub && m_int.isSigned && !m_scope.isUnchecked())
	{
		solidity::u256 min = solidity::u256(0) - (solidity::u256(1) << (m_int.bits - 1));
		auto check = awst::makeNumericCompare(operand, awst::NumericComparison::Ne,
			IntCoercion::canonicalIntConstant(min, m_int.biguintBacked() ? 256 : 64, _loc), _loc);
		m_ctx.queuePreExpression(awst::makeAssert(check, _loc, "signed negation overflow"), _loc);
	}
	std::shared_ptr<awst::Expression> result;
	if (!m_int.biguintBacked())
	{
		auto inverted = awst::makeIntrinsicCall("~", carrier, _loc, {}, {std::move(operand)});
		if (_op == Token::BitNot)
			return !m_int.isSigned && m_int.bits < 64
				? awst::makeMaskToBits(std::move(inverted), static_cast<int>(m_int.bits), _loc) : inverted;
		// -x = ~x + 1, wrapping (the low word of addw); re-extend when the width is narrower.
		result = lowWord("addw", std::move(inverted), awst::makeOne(_loc), _loc);
		// The operand is signed: solc refuses `-x` of an unsigned integer.
		if (m_int.bits < 64 && m_scope.isUnchecked())
			result = IntCoercion::signExtendToUint64(std::move(result), m_int.bits, _loc);
		return result;
	}
	if (_op == Token::Sub)
	{
		auto modulus = makePow256(_loc);
		result = awst::makeBigUIntBinOp(
			awst::makeBigUIntBinOp(modulus, awst::BigUIntBinaryOperator::Sub,
				promoteToBiguint(std::move(operand), _loc), _loc),
			awst::BigUIntBinaryOperator::Mod, modulus, _loc);
	}
	else
	{
		// AVM b~ only inverts actual bytes; first materialize the full word.
		result = awst::makeAsBiguint(awst::makeBitInvert(
			awst::makeFittingWord32(std::move(operand), _loc),
			awst::WType::bytesType(), _loc), _loc);
		if (!m_int.isSigned && m_int.bits < 256)
			result = IntCoercion::maskUnsignedToWidth(std::move(result), m_int.bits, _loc);
	}
	return IntCoercion::coerceToCommonInt(std::move(result), m_intType, carrier, _loc);
}

// ─────────────────────────────────────────────────────────────────────
// Overflow checking
// ─────────────────────────────────────────────────────────────────────

std::shared_ptr<awst::Expression> SolIntegerBuilder::emitOverflowCheck(
	std::shared_ptr<awst::Expression> _result,
	BuilderBinaryOp _op,
	awst::SourceLocation const& _loc)
{
	if (m_scope.isUnchecked())
		return _result;

	bool needsCheck = (_op == BuilderBinaryOp::Add || _op == BuilderBinaryOp::Sub
		|| _op == BuilderBinaryOp::Mult || _op == BuilderBinaryOp::Pow);
	if (!needsCheck)
		return _result;

	unsigned maxBits = m_int.biguintBacked() ? 256 : 64;
	// A uint64 result computed on the biguint carrier (a wide exponent)
	// has no opcode trap: check it like any other width.
	bool const wideCarrier = !m_int.biguintBacked() && _result->wtype == awst::WType::biguintType();
	// uint64: the AVM +/*/exp opcodes trap at the max width themselves. Biguint is
	// arbitrary precision (uint256 `s+1` is exactly 2^256), so check every width, 256 included.
	if (m_int.bits >= maxBits && !m_int.biguintBacked() && !wideCarrier)
		return _result;

	auto* resType = _result->wtype;
	std::string const maxValStr = ((solidity::u256(1) << m_int.bits) - 1).str();

	// biguint: `bitlen(t) <= N` (no 2^N−1 constant); uint64: `t <= 2^N−1`.
	auto mkCmp = [&](std::string const& _name) -> std::shared_ptr<awst::Expression> {
		auto t = awst::makeVarExpression(_name, resType, _loc);
		if (resType == awst::WType::biguintType())
			return awst::makeNumericCompare(awst::makeIntrinsicCall("bitlen", awst::WType::uint64Type(), _loc, {},
				{std::move(t)}), awst::NumericComparison::Lte, awst::makeIntegerConstant(uint64_t{m_int.bits}, _loc), _loc);
		return awst::makeNumericCompare(std::move(t), awst::NumericComparison::Lte,
			awst::makeIntegerConstant(std::string(maxValStr), _loc, resType), _loc);
	};

	// Biguint-backed: check inline as a comma `(t=res, assert, t)`, a value that
	// composes anywhere; the uint64 carrier queues the check as pre-statements.
	if (m_int.biguintBacked())
	{
		std::string const tmpName = awst::NameGen::local("__checked_", "SolIntegerBuilder.checkedCounter");
		auto bind = awst::makeAssignmentExpression(
			awst::makeVarExpression(tmpName, resType, _loc), std::move(_result), _loc, resType);
		auto assertExpr = awst::makeAssert(mkCmp(tmpName), _loc, "overflow");
		return awst::makeCommaExpression(resType, _loc,
			{std::move(bind), std::move(assertExpr), awst::makeVarExpression(tmpName, resType, _loc)});
	}

	auto checked = awst::makePinned(m_ctx.preEffects(), "__checked_", "SolIntegerBuilder.checkedCounter", std::move(_result), _loc);
	m_ctx.preEffects().push_back(awst::makeAssertStatement(mkCmp(checked->name), _loc, "overflow"));
	// Read after the assert: below 2^bits (maxUInt64Bits).
	if (resType == awst::WType::uint64Type()) checked->maxBits = static_cast<int>(m_int.bits);
	return checked;
}

} // namespace puyasol::builder
