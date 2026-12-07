/// @file ArithmeticOps.cpp
/// Arithmetic, comparison, bitwise and shift words (add .. mulmod, eq/lt/gt/iszero,
/// and/or/xor/not, shl/shr/sar) and exp.

#include "builder/yul/AssemblyBuilder.h"
#include "builder/storage/slot/SlotHandleAccess.h"
#include "builder/avm/BigUIntMathHelpers.h"
#include "builder/types/TypeCoercion.h"

#include <boost/multiprecision/cpp_int.hpp>
#include <libsolutil/Numeric.h>
#include <string>

namespace puyasol::builder
{

std::shared_ptr<awst::Expression> AssemblyBuilder::buildArithmetic(
	Arithmetic _op,
	std::vector<std::shared_ptr<awst::Expression>> const& _args,
	awst::SourceLocation const& _loc)
{
	using Op = Arithmetic;
	if (_op == Op::Add || _op == Op::Mul || _op == Op::AddMod || _op == Op::MulMod)
	{
		auto value = makeBigUIntBinOp(_args[0],
			_op == Op::Add || _op == Op::AddMod ? awst::BigUIntBinaryOperator::Add : awst::BigUIntBinaryOperator::Mult,
			_args[1], _loc);
		// add/mul wrap; addmod/mulmod retain full precision before modulus.
		auto result = _op == Op::AddMod || _op == Op::MulMod
			? safeDivMod(std::move(value), awst::BigUIntBinaryOperator::Mod, _args[2], _loc)
			: wrapMod256(std::move(value), _loc);
		// `add(p.slot, k)`: word k of p's object, the handle plus k.
		if (_op == Op::Add)
			for (size_t side = 0; side < 2; ++side)
				if (auto handle = handleForSlot(_args[side].get()))
					if (auto const* k = dynamic_cast<awst::IntegerConstant const*>(_args[1 - side].get());
						k && solidity::bigint(k->value) < (solidity::bigint(1) << 32))
						m_frame.slotHandles[result.get()] = {result, SlotHandleAccess::advance(handle,
							awst::makeIntegerConstant(k->value, _loc, awst::WType::biguintType()), _loc)};
		return result;
	}
	if (_op == Op::Mod) return safeDivMod(_args[0], awst::BigUIntBinaryOperator::Mod, _args[1], _loc);
	if (_op == Op::Div)
		return safeDivMod(ensureBiguint(_args[0], _loc), awst::BigUIntBinaryOperator::FloorDiv,
			ensureBiguint(_args[1], _loc), _loc);
	if (_op == Op::Eq || _op == Op::Lt || _op == Op::Gt)
		return awst::makeNumericCompare(ensureBiguint(_args[0], _loc),
			_op == Op::Eq ? awst::NumericComparison::Eq
				: _op == Op::Lt ? awst::NumericComparison::Lt : awst::NumericComparison::Gt,
			ensureBiguint(_args[1], _loc), _loc);
	if (_op == Op::And || _op == Op::Or || _op == Op::Xor)
	{
		// Missing high bytes act as zero; only NOT needs 32-byte padding.
		auto const* opcode = _op == Op::And ? "b&" : _op == Op::Or ? "b|" : "b^";
		auto call = awst::makeIntrinsicCall(opcode, awst::WType::bytesType(), _loc,
			{awst::makeAsBytes(ensureBiguint(_args[0], _loc), _loc), awst::makeAsBytes(ensureBiguint(_args[1], _loc), _loc)});
		return awst::makeAsBiguint(std::move(call), _loc);
	}
	if (_op == Op::Shl || _op == Op::Shr)
	{
		// A resolved constant amount takes buildBigUIntShift's whole-byte path.
		auto const k = awst::uint64Literal(_args[0].get());
		auto amount = k ? awst::makeIntegerConstant(std::min<uint64_t>(*k, 256), _loc)
			: shiftAmountToUint64(ensureBiguint(_args[0], _loc), _loc);
		return buildBigUIntShift(m_typeMapper, ensureBiguint(_args[1], _loc), std::move(amount), _op == Op::Shl, _loc);
	}
	if (_op == Op::Sar)
		return buildBigUIntArithmeticShiftRight(m_typeMapper, ensureBiguint(_args[1], _loc),
			shiftAmountToUint64(ensureBiguint(_args[0], _loc), _loc), _loc);
	// EVM sub wraps mod 2^256: (a + 2^256 - b) mod 2^256. Avoids AVM biguint underflow when a < b.
	if (_op == Op::Sub)
		return wrapMod256(makeBigUIntBinOp(
			makeBigUIntBinOp(_args[0], awst::BigUIntBinaryOperator::Add, makePow256(_loc), _loc),
			awst::BigUIntBinaryOperator::Sub, _args[1], _loc), _loc);
	if (_op == Op::IsZero && _args[0]->wtype == awst::WType::boolType())
		return awst::makeNot(_args[0], _loc);
	if (_op == Op::IsZero)
		return awst::makeNumericCompare(ensureBiguint(_args[0], _loc), awst::NumericComparison::Eq,
			awst::makeBiguintConstant("0", _loc), _loc);
	solAssert(_op == Op::Not, "an arithmetic builtin without a lowering");
	// AVM `b~` operates on actual byte length; pad to 32 so b~ gives the 256-bit result (not(0) = MAX_UINT256).
	return awst::makeAsBiguint(awst::makeIntrinsicCall("b~", awst::WType::bytesType(), _loc,
		{padTo32Bytes(ensureBiguint(_args[0], _loc), _loc)}), _loc);
}

std::shared_ptr<awst::Expression> AssemblyBuilder::handleExp(
	std::vector<std::shared_ptr<awst::Expression>> const& _args,
	awst::SourceLocation const& _loc
)
{
	// AVM has no 256-bit exp opcode (exp and expw take uint64 operands). Two constant operands are folded before
	// this (SolcFacts::yulConstantValue, solc's simplification rules).
	auto const* baseC = dynamic_cast<awst::IntegerConstant const*>(_args[0].get());
	auto const* expC = dynamic_cast<awst::IntegerConstant const*>(_args[1].get());
	// A literal power-of-two base with a runtime exponent is one bit: 2^n as
	// setbit(bzero(32), 255 - n), 0 from n = 256 on, where the EVM result has
	// wrapped to 0; exp(256, n) = 2^(8n).
	if (baseC && !expC)
	{
		boost::multiprecision::cpp_int const base(baseC->value);
		if (base == 2 || base == 256)
		{
			// n clamps to 256 before the uint64 * 8: n >= 32 still lands at >= 256.
			auto shift = shiftAmountToUint64(ensureBiguint(_args[1], _loc), _loc);
			if (base == 256)
				shift = awst::makeUInt64BinOp(std::move(shift), awst::UInt64BinaryOperator::Mult,
					awst::makeIntegerConstant(8, _loc), _loc);
			shift = awst::makeEvalOnce(std::move(shift), _loc);
			auto pow = buildPowerOfTwoWord(awst::makeUInt64BinOp(shift, awst::UInt64BinaryOperator::Mod,
				awst::makeIntegerConstant("256", _loc), _loc), _loc);
			return awst::makeConditional(
				awst::makeNumericCompare(shift, awst::NumericComparison::Lt, awst::makeIntegerConstant("256", _loc), _loc),
				std::move(pow), awst::makeIntegerConstant("0", _loc, awst::WType::biguintType()), awst::WType::biguintType(), _loc);
		}
	}
	// Runtime operands: square-and-multiply, wrapping mod 2^256 like the EVM
	// opcode (0**0 = 1). Same helper the Solidity-level unchecked `**` uses.
	return buildBigUIntExp(m_typeMapper, /*_isUnchecked=*/true,
		ensureBiguint(_args[0], _loc), ensureBiguint(_args[1], _loc), _loc);
}

} // namespace puyasol::builder
