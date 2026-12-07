/// @file SignedOps.cpp
/// Signed arithmetic: sdiv, smod, slt, sgt (sar lives in ArithmeticOps).

#include "builder/yul/AssemblyBuilder.h"
#include "builder/types/TypeCoercion.h"
#include "builder/avm/BigUIntMathHelpers.h"

namespace puyasol::builder
{

std::shared_ptr<awst::Expression> AssemblyBuilder::buildSignedDivMod(
	std::vector<std::shared_ptr<awst::Expression>> const& _args,
	bool _isDiv, awst::SourceLocation const& _loc
)
{
	// sdiv(a, b) / smod(a, b): |a| op |b|, then re-apply the sign — sign(a) XOR
	// sign(b) for the quotient, sign(a) for the remainder. sdiv(a,0) = smod(a,0) = 0.

	auto a = ensureBiguint(_args[0], _loc);
	auto b = ensureBiguint(_args[1], _loc);

	auto signedResult = buildSignedModDiv(m_typeMapper, a, b,
		_isDiv ? BuilderBinaryOp::FloorDiv : BuilderBinaryOp::Mod,
		256, /*checked=*/false, _loc);

	// b==0 guard: AVM b/ and b% panic; the conditional only evaluates the taken branch.
	auto bNonZero = awst::makeNumericCompare(
		b, awst::NumericComparison::Ne, awst::makeBiguintConstant("0", _loc), _loc);
	return awst::makeConditional(
		std::move(bNonZero), std::move(signedResult),
		awst::makeBiguintConstant("0", _loc), awst::WType::biguintType(), _loc);
}

std::shared_ptr<awst::Expression> AssemblyBuilder::handleSlt(
	std::vector<std::shared_ptr<awst::Expression>> const& _args,
	awst::SourceLocation const& _loc
)
{
	// slt(a,b): signed less-than (two's complement).

	auto a = ensureBiguint(_args[0], _loc);
	auto b = ensureBiguint(_args[1], _loc);

	// slt(x,0) = isNegative(x): avoids puya constant-folding `a<0` to false.
	if (auto* bConst = dynamic_cast<awst::IntegerConstant*>(b.get()); bConst && bConst->value == "0")
		return ensureBiguint(IntCoercion::isNegativeSigned(a, 256, _loc), _loc);

	// slt(0,x) = x>0 && x<2^255 (positive non-zero).
	if (auto* aConst = dynamic_cast<awst::IntegerConstant*>(a.get()); aConst && aConst->value == "0")
	{
		auto signThreshold = awst::makeIntegerConstant(kHalfMax_256, _loc, awst::WType::biguintType());
		auto andExpr = awst::makeBoolBinOp(
			awst::makeNumericCompare(b, awst::NumericComparison::Gt,
				awst::makeBiguintConstant("0", _loc), _loc),
			awst::BinaryBooleanOperator::And,
			awst::makeNumericCompare(b, awst::NumericComparison::Lt,
				std::move(signThreshold), _loc), _loc);
		return ensureBiguint(andExpr, _loc);
	}

	// General: the unsigned order of the words with their sign bits flipped, as Solidity's `<` on int256.
	return ensureBiguint(awst::makeNumericCompare(IntCoercion::signedOrderOperand(std::move(a), true, _loc),
		awst::NumericComparison::Lt, IntCoercion::signedOrderOperand(std::move(b), true, _loc), _loc), _loc);
}

} // namespace puyasol::builder
