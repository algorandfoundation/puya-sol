/// @file BitwiseShiftOps.cpp
/// byte and signextend (shifts and div live in ArithmeticOps).

#include "builder/yul/AssemblyBuilder.h"
#include "builder/avm/BigUIntMathHelpers.h"
#include "builder/types/TypeCoercion.h"

#include <libsolutil/Numeric.h>

namespace puyasol::builder
{

std::shared_ptr<awst::Expression> AssemblyBuilder::handleByte(
	std::vector<std::shared_ptr<awst::Expression>> const& _args,
	awst::SourceLocation const& _loc
)
{
	// byte(n, x): extract byte n from 32-byte big-endian x → biguint.

	auto padded = padTo32Bytes(_args[1], _loc);

	// n >= 32: EVM byte() returns 0 (out of range). Range-check the ORIGINAL n as a
	// biguint — checking the btoi-truncated value is wrong: a huge n (>= 2^64)
	// truncates to a small in-range index and wrongly extracts a byte (found
	// fuzzing Solady DateTimeLib.daysInMonth: byte(2^128+5, ...) returned 31, not
	// 0). The conditional only evaluates the extract on the taken branch (n < 32),
	// so the btoi used there is always in range and never OOB-reverts.
	auto nBig = awst::makeEvalOnce(ensureBiguint(_args[0], _loc), _loc);
	auto inRange = awst::makeNumericCompare(
		nBig, awst::NumericComparison::Lt,
		awst::makeIntegerConstant("32", _loc, awst::WType::biguintType()), _loc);
	auto nU64 = awst::makeBiguintToUInt64(nBig, _loc);
	auto extracted = awst::makeAsBiguint(
		awst::makeExtract3(std::move(padded), std::move(nU64), awst::makeOne(_loc), _loc), _loc);
	return awst::makeConditional(
		std::move(inRange), std::move(extracted),
		awst::makeBiguintConstant("0", _loc), awst::WType::biguintType(), _loc);
}

std::shared_ptr<awst::Expression> AssemblyBuilder::handleSignextend(
	std::vector<std::shared_ptr<awst::Expression>> const& _args,
	awst::SourceLocation const& _loc
)
{
	auto x = ensureBiguint(_args[1], _loc);
	std::shared_ptr<awst::Expression> shift;
	if (auto const* literal = dynamic_cast<awst::IntegerConstant const*>(_args[0].get()))
	{
		// Yul constants are full EVM words. Check the no-op range BEFORE narrowing.
		auto const byte = solidity::u256(literal->value);
		if (byte >= 31) return x;
		return IntCoercion::signExtendBytes(std::move(x), static_cast<int>(byte) + 1, _loc);
	}
	else
	{
		auto byte = awst::makeEvalOnce(shiftAmountToUint64(ensureBiguint(_args[0], _loc), _loc), _loc);
		shift = awst::makeConditional(awst::makeNumericCompare(byte, awst::NumericComparison::Lt,
			awst::makeIntegerConstant(31, _loc), _loc),
			awst::makeUInt64BinOp(awst::makeIntegerConstant(248, _loc), awst::UInt64BinaryOperator::Sub,
				awst::makeUInt64BinOp(byte, awst::UInt64BinaryOperator::Mult, awst::makeIntegerConstant(8, _loc), _loc), _loc),
			awst::makeZero(_loc), awst::WType::uint64Type(), _loc);
	}
	// signextend(b, x) = sar(s, shl(s, x)), s = 248 - 8*min(b, 31).
	shift = awst::makeEvalOnce(std::move(shift), _loc);
	return buildBigUIntArithmeticShiftRight(m_typeMapper, buildBigUIntShift(m_typeMapper,
		std::move(x), shift, true, _loc), shift, _loc);
}


} // namespace puyasol::builder
