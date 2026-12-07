/// @file SolValueBuilders.cpp
/// The operators of Solidity's value types, by type category, and typed array indexing.

#include "builder/ast/values/SolValueBuilders.h"
#include "builder/types/TypeCoercion.h"
#include "builder/solc/SolcTypes.h"
#include "builder/ast/values/SolFixedBytesBuilder.h"
#include "builder/ast/values/SolIntegerBuilder.h"
#include "builder/types/Arc4Defaults.h"
#include "builder/types/TypeMapper.h"

#include <libsolidity/ast/AST.h>

namespace puyasol::builder
{

using namespace solidity::frontend;

bool hasBuiltinOperators(Type const* _type)
{
	if (!_type) return false;
	switch (_type->category())
	{
	case Type::Category::Integer:
	case Type::Category::Bool:
	case Type::Category::Address:
	case Type::Category::Contract:
	case Type::Category::Function:
	case Type::Category::Enum:
	case Type::Category::FixedBytes:
		return true;
	default:
		return false;
	}
}

std::shared_ptr<awst::Expression> compareValues(ContractContext& _ctx,
	Type const* _leftType, std::shared_ptr<awst::Expression> _left,
	Type const* _rightType, std::shared_ptr<awst::Expression> _right,
	BuilderComparisonOp _op, awst::SourceLocation const& _loc)
{
	if (!hasBuiltinOperators(_leftType) || !hasBuiltinOperators(_rightType)) return nullptr;
	auto const* leftWType = _left ? _left->wtype : nullptr;
	auto const* rightWType = _right ? _right->wtype : nullptr;
	auto bytes = [](awst::WType const* _t) { return _t && _t->kind() == awst::WTypeKind::Bytes; };
	bool const equality = _op == BuilderComparisonOp::Eq || _op == BuilderComparisonOp::Ne;
	switch (_leftType->category())
	{
	case Type::Category::Integer:
		return SolIntegerBuilder(_ctx, static_cast<IntegerType const*>(_leftType)).compare(
			std::move(_left), typeAs<IntegerType>(_rightType), std::move(_right), _op, _loc);
	case Type::Category::Bool:
		if (rightWType != awst::WType::boolType() || !equality) return nullptr;
		return awst::makeNumericCompare(std::move(_left), _op, std::move(_right), _loc);
	case Type::Category::Enum:
	{
		// Enums keep the full numeric word until range validation.
		if (!typeAs<EnumType>(_rightType)) return nullptr;
		auto lhs = TypeCoercion::checkedEnum(std::move(_left), _leftType, _loc, &_ctx.preEffects());
		auto rhs = TypeCoercion::checkedEnum(std::move(_right), _rightType, _loc, &_ctx.preEffects());
		return awst::makeNumericCompare(std::move(lhs), _op, std::move(rhs), _loc);
	}
	case Type::Category::Address:
	case Type::Category::Contract:
		if (rightWType != awst::WType::accountType() && !bytes(rightWType)) return nullptr;
		// The bytes decide, also for a raw AVM account (`Txn.sender()`, an escrow read): an application is
		// its Solidity address only where the program asks for that (`msg.sender`, `address(this)`).
		return buildBytesComparison(_op, std::move(_left), std::move(_right), _loc);
	case Type::Category::Function:
		// Pointer equality: an internal pointer is a uint64 id, an external one is bytes.
		if (!equality) return nullptr;
		if (leftWType == awst::WType::uint64Type() && rightWType == awst::WType::uint64Type())
			return awst::makeNumericCompare(std::move(_left), _op, std::move(_right), _loc);
		if (bytes(leftWType) && bytes(rightWType))
			return buildBytesComparison(_op, std::move(_left), std::move(_right), _loc);
		return nullptr;
	case Type::Category::FixedBytes:
		// solc compares bytesN only with bytesN (an address operand needs a conversion).
		if (!bytes(rightWType)) return nullptr;
		// EVM left-aligned bytesN compare: pad both sides to the common declared
		// width (equality AND the ordered b</b> intrinsics need it).
		padBytesOperandsToCommonWidth(_ctx, _left, _right);
		return buildBytesComparison(_op, std::move(_left), std::move(_right), _loc);
	default:
		return nullptr;
	}
}

std::shared_ptr<awst::Expression> binaryOperation(ContractContext& _ctx,
	Type const* _leftType, std::shared_ptr<awst::Expression> _left,
	Type const* _rightType, std::shared_ptr<awst::Expression> _right,
	BuilderBinaryOp _op, awst::SourceLocation const& _loc)
{
	if (!hasBuiltinOperators(_rightType)) return nullptr;
	if (auto const* integer = typeAs<IntegerType>(_leftType))
		return SolIntegerBuilder(_ctx, integer).binary_op(
			std::move(_left), typeAs<IntegerType>(_rightType), std::move(_right), _op, _loc);
	if (auto const* fixedBytes = typeAs<FixedBytesType>(_leftType))
		return buildFixedBytesBinaryOp(_ctx, fixedBytes, std::move(_left), std::move(_right), _op, _loc);
	return nullptr;
}

Type const* ownTypedRightOperand(ContractContext& _ctx, Type const* _operation, Type const* _type,
	std::shared_ptr<awst::Expression>& _value, awst::SourceLocation const& _loc)
{
	auto const* own = _type->mobileType();
	// An integer operation carries a literal in the literal's integer type; bytesN takes any amount as it is.
	if (_value && typeAs<IntegerType>(_operation) && own != _type)
	{
		IntCoercion::assertImplicitlyConvertible(_type, own, _loc, "binop common-type");
		_value = IntCoercion::coerceToCommonInt(std::move(_value), _type, _ctx.typeMapper.map(own), _loc);
	}
	return own;
}

std::shared_ptr<awst::Expression> unaryOperation(ContractContext& _ctx,
	Type const* _type, std::shared_ptr<awst::Expression> _operand,
	Token _op, awst::SourceLocation const& _loc)
{
	if (auto const* integer = typeAs<IntegerType>(_type))
		return SolIntegerBuilder(_ctx, integer).unary_op(std::move(_operand), _op, _loc);
	if (typeAs<BoolType>(_type) && _op == Token::Not)
		return awst::makeNot(std::move(_operand), _loc);
	return nullptr;
}

/// Typed array indexing — keeps element places separate from read validation.
std::shared_ptr<awst::Expression> indexArray(ContractContext& _ctx, solidity::frontend::ArrayType const* _arrayType,
	std::shared_ptr<awst::Expression> _base, std::shared_ptr<awst::Expression> _index,
	awst::SourceLocation const& _loc, bool _place)
{
	auto* elemType = awst::arrayElementType(_base->wtype);
	if (!elemType)
		return nullptr;
	// Logical bounds are effects of the source access, not of consuming its
	// result. Physical extraction alone is insufficient for nested or discarded reads.
	auto length = _arrayType->isDynamicallySized()
		? awst::makeArrayLength(_base, awst::WType::uint64Type(), _loc)
		: std::shared_ptr<awst::Expression>(awst::makeIntegerConstant(_arrayType->length().str(), _loc));
	auto index = IntCoercion::checkedIndexToUint64(_ctx.preEffects(), std::move(_index), _loc, std::move(length));

	std::shared_ptr<awst::Expression> result = awst::makeIndexExpression(std::move(_base), std::move(index), elemType, _loc);

	auto* expectedType = _ctx.typeMapper.map(_arrayType->baseType());
	// Aggregate elements already have a usable ARC4 representation, including
	// finite recursive projections; decoding to the full type would lose the place.
	if (!awst::structurallyEquivalent(elemType, expectedType)
		&& builder::isArc4EncodedType(elemType) && !builder::isArc4EncodedType(expectedType))
		result = awst::makeARC4Decode(std::move(result), expectedType, _loc);
	// Validation and signed cleanup belong to reads, never to writable places
	// (a sign-extending CommaExpression is not an lvalue).
	if (_place) return result;
	auto value = TypeCoercion::checkedEnum(std::move(result), _arrayType->baseType(), _loc, &_ctx.preEffects());
	return IntCoercion::signExtendSignedElement(std::move(value), _arrayType->baseType(), _loc);
}

} // namespace puyasol::builder
