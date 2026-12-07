/// @file SolIndexAccess.cpp

#include "builder/ast/exprs/SolIndexAccess.h"
#include "builder/ast/MemoryOperand.h"
#include "builder/memory/MemoryReference.h"
#include "builder/ast/calls/SolInternalCall.h"
#include "builder/ast/calls/SolAbiEncode.h"
#include "builder/ast/SolExpression.h"
#include "builder/solc/SolcFacts.h"
#include "builder/memory/CalldataReference.h"
#include "builder/storage/slot/EvmSlotLowering.h"
#include "builder/storage/slot/SlotHandleAccess.h"
#include "builder/types/TypeMapper.h"
#include "builder/types/Arc4Defaults.h"
#include "builder/types/TypeCoercion.h"
#include "builder/types/ConversionPlan.h"
#include "builder/memory/EvmMemoryAccess.h"
#include "builder/memory/EvmMemoryCodec.h"
#include "builder/solc/SolcTypes.h"
#include "awst/WType.h"

#include <libsolidity/ast/AST.h>
#include <libsolidity/ast/TypeProvider.h>

namespace puyasol::builder
{

using namespace solidity::frontend;

SolIndexAccess::SolIndexAccess(ContractContext& _ctx, IndexAccess const& _node)
	: SolExpression(_ctx, _node), m_indexAccess(_node)
{
}

std::shared_ptr<awst::Expression> SolIndexAccess::toAwst()
{
	if (auto reference = CalldataReference::resolve(m_ctx, m_indexAccess, m_loc))
		return reference->read(m_ctx, m_loc);
	// `S[7][]` in expression position is an array type, not an element read.
	if (typeAs<TypeType>(m_indexAccess.annotation().type))
		return awst::makeVoidConstant(m_loc);
	auto const* baseType = m_indexAccess.baseExpression().annotation().type;

	// Reads rooted at a persistent state var resolve to
	// their EVM word address (writes intercept in SolAssignment and never
	// build the index expression).
	if (EvmSlotLowering::isStorageStateRef(m_indexAccess))
	{
		EvmSlotLowering low(m_ctx, m_scope, m_loc);
		// bytes/string element read: the slot word and at most one data word
		// (__evm_bytes_get asserts the index below the length, Panic 0x32).
		if (auto const* bbat = typeAs<ArrayType>(baseType);
			bbat && bbat->isByteArrayOrString()
			&& bbat->dataStoredIn(DataLocation::Storage)
			&& m_indexAccess.indexExpression())
		{
			auto baseAddr = low.resolve(m_indexAccess.baseExpression());
			if (!baseAddr)
				return nullptr;
			baseAddr->solType = baseType;
			low.pinBeforeIndex(*baseAddr);
			auto idx = m_ctx.takeOperand(m_ctx.lower(*m_indexAccess.indexExpression()), m_loc);
			if (!idx)
				return nullptr;
			std::shared_ptr<awst::Expression> one = low.bytesElement(*baseAddr, std::move(idx));
			auto const* resW =
				m_ctx.typeMapper.map(m_indexAccess.annotation().type);
			if (resW && resW != awst::WType::bytesType())
				return awst::makeReinterpretCast(std::move(one), resW, m_loc);
			return one;
		}
		auto addr = low.resolve(m_indexAccess);
		return addr ? low.readAny(*addr, m_indexAccess.annotation().type) : nullptr;
	}

	if (auto result = handleSlicedIndex()) return result;

	// Arena-backed memory aggregate scalar-leaf READ: `a[i]`, `p.field[i][j]`,
	// `p.f.x` where the chain roots at an arena-backed memory aggregate (the memory
	// representation's pointer residence). Writes are handled in SolAssignment;
	// aggregates held as values are not registered and fall through below.
	if (!m_indexAccess.annotation().willBeWrittenTo)
	{
		if (auto off = MemoryOperand::resolveArenaOffset(m_ctx, m_scope, m_indexAccess, m_loc))
		{
			if (auto const* array = typeAs<ArrayType>(baseType); array && array->isByteArrayOrString())
			{
				auto byte = EvmMemoryAccess::readMemByte(m_ctx.typeMapper, std::move(off), m_loc);
				return awst::makeReinterpretCast(std::move(byte),
					m_ctx.typeMapper.map(m_indexAccess.annotation().type), m_loc);
			}
			if (auto val = MemoryReference::readArenaValue(
					m_ctx, std::move(off), m_indexAccess.annotation().type, m_loc))
				return val;
		}
	}

	return handleRegularIndex();
}

// ── IndexRangeAccess ──
SolIndexRangeAccess::SolIndexRangeAccess(
	ContractContext& _ctx, IndexRangeAccess const& _node)
	: SolExpression(_ctx, _node), m_rangeAccess(_node)
{
}

std::optional<SolIndexRangeAccess::Slice> SolIndexRangeAccess::resolveSlice(
	ContractContext& ctx, Expression const& source, awst::SourceLocation const& loc)
{
	std::vector<IndexRangeAccess const*> ranges;
	auto const* root = &MemoryOperand::unconverted(source);
	while (auto const* range = SolcFacts::expressionAs<IndexRangeAccess>(root))
	{
		ranges.push_back(range);
		root = &MemoryOperand::unconverted(range->baseExpression());
	}
	auto const* type = typeAs<ArrayType>(root->annotation().type);
	if (ranges.empty() || !type || type->isByteArrayOrString()) return std::nullopt;

	auto lowered = ctx.lower(*root);
	auto base = ctx.emitSequencedOperand(
		std::move(lowered.effects), std::move(lowered.value), true, loc);
	std::shared_ptr<awst::Expression> offset = awst::makeZero(loc);
	auto length = ctx.emitSequencedOperand({},
		awst::makeArrayLength(base, awst::WType::uint64Type(), loc), true, loc);
	for (auto range = ranges.rbegin(); range != ranges.rend(); ++range)
	{
		auto [start, end] = resolveBounds(ctx, **range, length, loc);
		offset = ctx.emitSequencedOperand({}, awst::makeUInt64BinOp(
			offset, awst::UInt64BinaryOperator::Add, start, loc), true, loc);
		length = ctx.emitSequencedOperand({}, awst::makeUInt64BinOp(
			end, awst::UInt64BinaryOperator::Sub, start, loc), true, loc);
	}
	return Slice{std::move(base), std::move(offset), std::move(length)};
}

SolIndexRangeAccess::Bounds SolIndexRangeAccess::resolveBounds(
	ContractContext& ctx, IndexRangeAccess const& range,
	std::shared_ptr<awst::Expression> length, awst::SourceLocation const& loc)
{
	auto bound = [&](Expression const* expression, std::shared_ptr<awst::Expression> fallback) {
		auto value = expression ? ctx.pinIfWriteBacks(ctx.lower(*expression), loc) : fallback;
		value = IntCoercion::checkedIndexToUint64(ctx.preEffects(), std::move(value), loc);
		return ctx.emitSequencedOperand({}, std::move(value), true, loc);
	};
	auto start = bound(range.startExpression(), awst::makeZero(loc));
	auto end = bound(range.endExpression(), length);
	ctx.queuePreExpression(awst::makeAssert(awst::makeNumericCompare(
		start, awst::NumericComparison::Lte, end, loc), loc, "slice: start > end"), loc);
	ctx.queuePreExpression(awst::makeAssert(awst::makeNumericCompare(
		end, awst::NumericComparison::Lte, length, loc), loc, "slice: end > length"), loc);
	return {std::move(start), std::move(end)};
}

std::shared_ptr<awst::Expression> SolIndexRangeAccess::toAwst()
{
	if (auto reference = CalldataReference::resolve(m_ctx, m_rangeAccess, m_loc))
		return reference->read(m_ctx, m_loc);
	auto base = m_ctx.emitSequencedOperand({},
		m_ctx.pinIfWriteBacks(m_ctx.lower(m_rangeAccess.baseExpression()), m_loc), true, m_loc);
	auto const* element = awst::arrayElementType(base->wtype);
	auto length = element
		? awst::makeArrayLength(base, awst::WType::uint64Type(), m_loc)
		: std::shared_ptr<awst::Expression>(awst::makeLen(base, m_loc));
	auto [start, end] = resolveBounds(m_ctx, m_rangeAccess, length, m_loc);
	auto const* resultType = m_ctx.typeMapper.map(m_rangeAccess.annotation().type);
	if (element)
	{
		auto stride = computeEncodedElementSize(element).fixedBytes<int>();
		if (stride && element != awst::WType::arc4BoolType())
		{
			int header = base->wtype->kind() == awst::WTypeKind::ARC4DynamicArray ? 2 : 0;
			auto offset = [&](auto index) {
				return awst::makeUInt64BinOp(awst::makeUInt64BinOp(index,
					awst::UInt64BinaryOperator::Mult, awst::makeIntegerConstant(*stride, m_loc), m_loc),
					awst::UInt64BinaryOperator::Add, awst::makeIntegerConstant(header, m_loc), m_loc);
			};
			auto bytes = awst::makeIntrinsicCall("substring3", awst::WType::bytesType(), m_loc,
				{awst::makeAsBytes(base, m_loc), offset(start), offset(end)});
			auto count = awst::makeUInt64BinOp(end, awst::UInt64BinaryOperator::Sub, start, m_loc);
			return awst::makeReinterpretCast(awst::makeConcat(
				awst::makeUInt16Bytes(std::move(count), m_loc), bytes, m_loc), resultType, m_loc);
		}
		// ARC4 bool arrays are bit-packed; variable-size elements have offsets.
		// Let the typed array operations handle those encodings instead of slicing bytes.
		auto result = m_ctx.emitSequencedOperand({}, awst::makeNewArray(resultType, m_loc), true, m_loc);
		auto index = awst::makeVarExpression(awst::generatedName("__slice_copy_") + std::to_string(m_rangeAccess.id()),
			awst::WType::uint64Type(), m_loc);
		m_ctx.queuePreEffect(awst::makeAssignmentStatement(index, start, m_loc));
		auto body = awst::makeBlock(m_loc, {awst::makeExpressionStatement(awst::makeArrayPushOne(
			result, awst::makeIndexExpression(base, index, element, m_loc), resultType, m_loc), m_loc)});
		m_ctx.queuePreEffect(awst::makeCountedWhile(index, end, body, m_loc));
		return result;
	}
	return awst::makeIntrinsicCall("substring3", resultType, m_loc, {base, start, end});
}

} // namespace puyasol::builder
