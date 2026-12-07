/// @file SolLengthAccess.cpp
/// array.length, bytes.length, storage array length.

#include "builder/ast/SolMemberAccess.h"
#include "builder/ast/MemoryOperand.h"
#include "builder/solc/SolcFacts.h"
#include "builder/memory/CalldataReference.h"
#include "builder/memory/EvmMemoryCodec.h"
#include "builder/storage/slot/EvmSlotLowering.h"
#include "builder/storage/slot/SlotHandleAccess.h"
#include "builder/ast/exprs/SolIndexAccess.h"
#include "builder/types/TypeMapper.h"
#include "builder/solc/SolcTypes.h"

#include <libsolidity/ast/AST.h>

#include <cstdint>
#include <limits>
#include <optional>

namespace puyasol::builder
{

using namespace solidity::frontend;

namespace
{

// A fixed array's `.length`, a uint64 constant unless it exceeds 2^64 (erc7201 sizes).
std::shared_ptr<awst::Expression> staticArrayLength(ArrayType const& array, awst::SourceLocation const& loc)
{
	return awst::makeIntegerConstant(array.length().str(), loc,
		array.length() > std::numeric_limits<uint64_t>::max()
			? awst::WType::biguintType() : awst::WType::uint64Type());
}

// Dynamic storage array length = its slot's word.
// Engaged result may hold nullptr (resolve error, already logged);
// nullopt = rung not applicable.
std::optional<std::shared_ptr<awst::Expression>> tryStorageArrayLength(
	ContractContext& ctx, Context& scope, Expression const& baseExpr,
	awst::SourceLocation const& loc)
{
	auto const* arrType = typeAs<ArrayType>(baseExpr.annotation().type);
	if (!arrType || !arrType->dataStoredIn(DataLocation::Storage)
		|| !EvmSlotLowering::isStorageStateRef(baseExpr))
		return std::nullopt;
	// Read once before the enclosing loop of a view/pure function.
	if (auto hoisted = scope.bindings.loopLengths.find(&baseExpr); hoisted != scope.bindings.loopLengths.end())
		return awst::makeVarExpression(hoisted->second, awst::WType::biguintType(), loc);

	EvmSlotLowering low(ctx, scope, loc);
	auto addr = low.resolve(baseExpr);
	if (!addr) return std::shared_ptr<awst::Expression>{};
	// Resolve/evaluate the receiver even when solc provides a constant length.
	if (!arrType->isDynamicallySized())
	{
		ctx.emitSequencedOperand({}, addr->slot, true, loc);
		return staticArrayLength(*arrType, loc);
	}
	if (arrType->isByteArrayOrString())
		return low.bytesLength(*addr);
	return SlotHandleAccess::readSlot(addr->slot, loc);
}

} // anonymous namespace

std::shared_ptr<awst::Expression> SolMemberAccess::lowerLength()
{
	auto const& baseExpr = baseExpression();
	if (auto reference = CalldataReference::resolve(m_ctx, baseExpr, m_loc); reference && reference->length)
		return reference->length;

	if (auto const* codeAccess = SolcFacts::expressionAs<MemberAccess>(&baseExpr);
		codeAccess && codeAccess->memberName() == "code"
		&& typeAs<AddressType>(codeAccess->expression().annotation().type))
		return buildCodeMetadata(m_ctx, m_scope,
			codeAccess->expression(), CodeProperty::Size, m_loc);

	if (auto slice = SolIndexRangeAccess::resolveSlice(m_ctx, baseExpr, m_loc))
		return slice->length;

	if (auto slotLen = tryStorageArrayLength(m_ctx, m_scope, baseExpr, m_loc))
		return *slotLen;

	if (auto const* array = typeAs<ArrayType>(baseExpr.annotation().type);
		array && array->dataStoredIn(DataLocation::Memory))
		if (auto offset = MemoryOperand::holdReference(m_ctx, m_scope, baseExpr, m_loc))
			return array->isDynamicallySized()
				? readEvmMemoryWord(m_ctx.typeMapper, std::move(offset), m_loc)
				: awst::makeIntegerConstant(array->length().str(), m_loc);

	auto base = m_ctx.pinIfWriteBacks(m_ctx.lower(baseExpr), m_loc);
	if (auto const* fixedBytes = typeAs<FixedBytesType>(baseExpr.annotation().type))
	{
		m_ctx.queuePreExpression(std::move(base), m_loc);
		return awst::makeIntegerConstant(fixedBytes->numBytes(), m_loc);
	}

	// bytes.length → len intrinsic
	if (base->wtype == awst::WType::bytesType())
		return awst::makeLen(std::move(base), m_loc);

	// array.length → ArrayLength node
	return awst::makeArrayLength(std::move(base), awst::WType::uint64Type(), m_loc);
}

} // namespace puyasol::builder
