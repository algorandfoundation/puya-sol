/// @file SolIndexAccessHandlers.cpp — per-shape index-access handlers.
/// toAwst dispatchers remain in SolIndexAccess.cpp.

#include "builder/ast/exprs/SolIndexAccess.h"
#include "builder/solc/SolcFacts.h"
#include "builder/calls/CallOperands.h"
#include "builder/abi/EvmValueCodec.h"
#include "builder/ast/values/SolValueBuilders.h"
#include "builder/types/TypeMapper.h"
#include "builder/types/TypeCoercion.h"
#include "builder/solc/SolcTypes.h"
#include "awst/WType.h"

#include <functional>

#include <libsolidity/ast/AST.h>

namespace puyasol::builder
{
using namespace solidity::frontend;

std::shared_ptr<awst::Expression> SolIndexAccess::handleRegularIndex()
{
	auto base = m_ctx.buildExpr(m_indexAccess.baseExpression());
	// The base is taken before its index runs: a value (a bytesN, also one read from a variable) and a
	// temporary receiver. A reference-typed lvalue stays the place it names.
	auto const& baseSource = SolcFacts::unparenthesized(m_indexAccess.baseExpression());
	if (baseSource.annotation().type->isValueType() || !*baseSource.annotation().isLValue)
		base = m_ctx.emitSequencedOperand({}, std::move(base), true, m_loc);
	std::shared_ptr<awst::Expression> index;
	if (m_indexAccess.indexExpression())
		index = CallOperands::evaluate(m_ctx, *m_indexAccess.indexExpression(), m_loc);

	// Typed arrays; a literal index (its type has no operators) is narrowed first, for a bytesN base as well.
	auto* baseSolType = m_indexAccess.baseExpression().annotation().type;
	auto const* array = typeAs<ArrayType>(baseSolType);
	if (index && (array || hasBuiltinOperators(baseSolType)))
	{
		auto idx = index;
		if (!hasBuiltinOperators(m_indexAccess.indexExpression()->annotation().type)
			&& idx->wtype == awst::WType::biguintType())
			idx = builder::IntCoercion::checkedIndexToUint64(m_ctx.preEffects(), std::move(idx), m_loc);
		if (array)
			if (auto result = indexArray(m_ctx, array, base, std::move(idx), m_loc,
					m_indexAccess.annotation().willBeWrittenTo))
				return result;
	}

	if (index)
		index = IntCoercion::checkedIndexToUint64(m_ctx.preEffects(), std::move(index), m_loc);

	// Bytes reads use extract3; the writable byte view is consumed by
	// ResolvedLValue's replace3 store, not emitted as an array operation.
	if (base->wtype
		&& (base->wtype == awst::WType::bytesType()
			|| base->wtype->kind() == awst::WTypeKind::Bytes)
		&& index)
	{
		index = IntCoercion::checkedIndexToUint64(
			m_ctx.preEffects(), std::move(index), m_loc, awst::makeLen(base, m_loc));
		auto* bytes1Type = m_ctx.typeMapper.createType<awst::BytesWType>(1);
		if (m_indexAccess.annotation().willBeWrittenTo)
			return awst::makeIndexExpression(std::move(base), std::move(index), bytes1Type, m_loc);
		auto one = awst::makeOne(m_loc);
		return awst::makeExtract3(
			std::move(base), std::move(index), std::move(one), m_loc, bytes1Type);
	}

	auto const* elementType = awst::arrayElementType(base->wtype);
	if (!elementType) throw std::logic_error("Index receiver has no array element type");
	auto value = awst::makeIndexExpression(std::move(base), std::move(index), elementType, m_loc);
	if (!m_indexAccess.annotation().willBeWrittenTo)
		return valueFromArc4(m_ctx.typeMapper, m_indexAccess.annotation().type, std::move(value), m_loc);
	return value;
}

std::shared_ptr<awst::Expression> SolIndexAccess::handleSlicedIndex()
{
	auto slice = SolIndexRangeAccess::resolveSlice(m_ctx, m_indexAccess.baseExpression(), m_loc);
	if (!slice) return nullptr;
	auto index = m_ctx.pinIfWriteBacks(m_ctx.lower(*m_indexAccess.indexExpression()), m_loc);
	index = m_ctx.emitSequencedOperand({}, IntCoercion::checkedIndexToUint64(
		m_ctx.preEffects(), std::move(index), m_loc), true, m_loc);
	m_ctx.queuePreExpression(awst::makeAssert(awst::makeNumericCompare(
		index, awst::NumericComparison::Lt, slice->length, m_loc), m_loc,
		"slice index out of bounds"), m_loc);
	auto effective = awst::makeUInt64BinOp(
		slice->offset, awst::UInt64BinaryOperator::Add, index, m_loc);
	auto value = awst::makeIndexExpression(slice->base, std::move(effective),
		awst::arrayElementType(slice->base->wtype), m_loc);
	return valueFromArc4(m_ctx.typeMapper, m_indexAccess.annotation().type, std::move(value), m_loc);
}


} // namespace puyasol::builder
