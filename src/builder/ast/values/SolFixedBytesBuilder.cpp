/// @file SolFixedBytesBuilder.cpp
/// Solidity fixed-size bytes type builder (bytes1..bytes32).

#include "builder/ast/values/SolFixedBytesBuilder.h"
#include "builder/ast/values/SolValueBuilders.h"
#include "builder/avm/BigUIntMathHelpers.h"
#include "builder/types/TypeCoercion.h"
#include "builder/types/TypeMapper.h"

#include <libsolidity/ast/TypeProvider.h>

#include <iterator>

namespace puyasol::builder
{

std::shared_ptr<awst::Expression> buildFixedBytesBinaryOp(
	ContractContext& _ctx,
	solidity::frontend::FixedBytesType const* _bytesType,
	std::shared_ptr<awst::Expression> lhs,
	std::shared_ptr<awst::Expression> rhs,
	BuilderBinaryOp _op,
	awst::SourceLocation const& _loc)
{
	// bytesN bit shift: `b << k` / `b >> k` shift the N-byte value by k BITS (k is a uint, not bytes),
	// truncating the result to N bytes. Lower via biguint — (asBiguint(b) shifted) then keep the LOW N
	// bytes — instead of the generic integer path, which coerces bytes->uint64->bytes (puya rejects the
	// uint64->bytes cast, and uint64 can't hold bytes>8 anyway). buildBigUIntShift already saturates a
	// shift >= 256 to 0 (shiftAmountToUint64 clamps a biguint amount so huge >=2^64 amounts saturate
	// too, instead of shifting by amount mod 2^64); makeLeftPadToN does the mod-2^(8N) truncation
	// (drops the high bytes).
	if (_op == BuilderBinaryOp::LShift || _op == BuilderBinaryOp::RShift)
	{
		int n = static_cast<int>(_bytesType->numBytes());
		auto value = awst::makeAsBiguint(std::move(lhs), _loc);
		auto shiftAmt = shiftAmountToUint64(std::move(rhs), _loc);
		auto shifted = buildBigUIntShift(_ctx.typeMapper, std::move(value), std::move(shiftAmt),
			_op == BuilderBinaryOp::LShift, _loc);
		auto trimmed = n == 32 ? awst::makeFittingWord32(std::move(shifted), _loc)
			: awst::makeLowBytes(std::move(shifted), n, _loc);
		// Retag with the SIZED bytes[N] wtype: the expression otherwise carries plain
		// unsized `bytes`, and bytesN(M→N) NARROWING of it (coerceScalar) can't
		// see the source length → it would degenerate to a reinterpret no-op, so
		// `uint32(bytes4(b32 << k))` would btoi all 32 bytes and revert.
		auto* sized = _ctx.typeMapper.createType<awst::BytesWType>(n);
		return awst::makeReinterpretCast(std::move(trimmed), sized, _loc);
	}

	bool isBitwiseOp = (_op == BuilderBinaryOp::BitOr
		|| _op == BuilderBinaryOp::BitXor
		|| _op == BuilderBinaryOp::BitAnd);
	if (!isBitwiseOp)
		return nullptr;

	// Accept other bytes-backed types
	bool otherIsBytes = rhs && rhs->wtype && rhs->wtype->kind() == awst::WTypeKind::Bytes;
	if (!otherIsBytes)
		return nullptr;

	// The AST supplies solc's common type (compound assignments use their
	// destination type). Byte strings widen on the right, unlike AVM b&/b|.
	auto* sized = _ctx.typeMapper.map(_bytesType);
	lhs = TypeCoercion::coerceScalar(std::move(lhs), sized, _loc);
	rhs = TypeCoercion::coerceScalar(std::move(rhs), sized, _loc);

	awst::BytesBinaryOperator bytesOp = awst::BytesBinaryOperator::BitOr;
	switch (_op)
	{
	case BuilderBinaryOp::BitOr: bytesOp = awst::BytesBinaryOperator::BitOr; break;
	case BuilderBinaryOp::BitXor: bytesOp = awst::BytesBinaryOperator::BitXor; break;
	case BuilderBinaryOp::BitAnd: bytesOp = awst::BytesBinaryOperator::BitAnd; break;
	default: break;
	}
	auto e = awst::makeBytesBinOp(std::move(lhs), bytesOp, std::move(rhs), _loc);
	return awst::makeReinterpretCast(std::move(e), sized, _loc);
}

std::shared_ptr<awst::Expression> buildBytesComparison(
	awst::NumericComparison _op,
	std::shared_ptr<awst::Expression> _left,
	std::shared_ptr<awst::Expression> _right,
	awst::SourceLocation const& _loc)
{
	if (_op == awst::NumericComparison::Eq || _op == awst::NumericComparison::Ne)
	{
		if (_left->wtype != _right->wtype)
		{
			_left = awst::makeAsBytesIfNeeded(std::move(_left), _loc);
			_right = awst::makeAsBytesIfNeeded(std::move(_right), _loc);
		}
		return awst::makeBytesComparison(std::move(_left),
			(_op == awst::NumericComparison::Eq) ? awst::EqualityComparison::Eq : awst::EqualityComparison::Ne,
			std::move(_right), _loc);
	}

	// Bytes ordering: AVM b</b>/b<=/b>= intrinsics, indexed by NumericComparison (Eq/Ne returned above).
	constexpr char const* kOrdered[] = {"", "", "b<", "b<=", "b>", "b>="};
	static_assert(std::size(kOrdered) == size_t(awst::NumericComparison::Gte) + 1);
	return awst::makeIntrinsicCall(kOrdered[static_cast<size_t>(_op)], awst::WType::boolType(), _loc, {std::move(_left), std::move(_right)});
}

void padBytesOperandsToCommonWidth(
	ContractContext& _ctx,
	std::shared_ptr<awst::Expression>& _lhs,
	std::shared_ptr<awst::Expression>& _rhs)
{
	auto width = std::max(awst::fixedBytesLength(_lhs->wtype).value_or(0),
		awst::fixedBytesLength(_rhs->wtype).value_or(0));
	if (!width) return;
	auto* type = _ctx.typeMapper.createType<awst::BytesWType>(width);
	for (auto* operand: {&_lhs, &_rhs})
	{
		auto const loc = (*operand)->sourceLocation;
		*operand = TypeCoercion::coerceScalar(std::move(*operand), type, loc);
	}
}

} // namespace puyasol::builder
