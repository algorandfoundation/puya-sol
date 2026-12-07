/// @file MemoryReference.cpp

#include "builder/memory/MemoryReference.h"
#include "builder/context/ContractContext.h"
#include "builder/types/EncodedSize.h"
#include "builder/memory/StorageMemoryCopy.h"
#include "builder/storage/slot/EvmSlotLowering.h"
#include "awst/NameGen.h"
#include "builder/memory/MemoryLayout.h"
#include "builder/types/TypeMapper.h"
#include "builder/types/ConversionPlan.h"
#include "builder/memory/EvmMemoryAccess.h"
#include "builder/memory/EvmMemoryCodec.h"
#include "builder/solc/SolcTypes.h"
#include "awst/WType.h"

#include <libsolidity/ast/AST.h>
#include <libsolidity/ast/TypeProvider.h>

#include <set>

namespace puyasol::builder
{

using namespace solidity::frontend;

namespace
{

/// The size in bytes of the memory object of `_type` at `_from` when all of it is one block without pointers:
/// `bytes` and `string`, an array of values, a struct of values. Null for an object with reference parts.
std::shared_ptr<awst::Expression> flatObjectSize(ContractContext& _ctx, Type const* _type,
	std::shared_ptr<awst::Expression> const& _from, awst::SourceLocation const& _loc)
{
	auto u64 = [&](uint64_t value) { return awst::makeIntegerConstant(value, _loc); };
	auto op = [&](std::shared_ptr<awst::Expression> left, awst::UInt64BinaryOperator code, std::shared_ptr<awst::Expression> right) {
		return awst::makeUInt64BinOp(std::move(left), code, std::move(right), _loc);
	};
	if (auto const* structure = typeAs<StructType>(_type))
	{
		for (auto const* member: structure->memoryMemberTypes())
			if (!member->isValueType()) return nullptr;
		return u64(MemoryLayout::headSize(*_type));
	}
	auto const* array = typeAs<ArrayType>(_type);
	if (!array) return nullptr;
	if (array->isByteArrayOrString())
		// The length word and the bytes, padded to a word.
		return op(u64(32), awst::UInt64BinaryOperator::Add, op(op(
			op(readEvmMemoryWord(_ctx.typeMapper, _from, _loc), awst::UInt64BinaryOperator::Add, u64(31)),
			awst::UInt64BinaryOperator::FloorDiv, u64(32)), awst::UInt64BinaryOperator::Mult, u64(32)));
	if (!array->baseType()->isValueType()) return nullptr;
	if (!array->isDynamicallySized()) return u64(static_cast<uint64_t>(array->length()) * 32);
	return op(u64(32), awst::UInt64BinaryOperator::Add,
		op(readEvmMemoryWord(_ctx.typeMapper, _from, _loc), awst::UInt64BinaryOperator::Mult, u64(32)));
}

} // namespace

std::shared_ptr<awst::Expression> MemoryReference::copyFromStorage(
	ContractContext& ctx, Context& scope, std::shared_ptr<awst::Expression> slot,
	solidity::frontend::Type const* storageType, solidity::frontend::Type const* type,
	awst::SourceLocation const& loc)
{
	if (!slot) return awst::makeIntegerConstant(0, loc); // already reported
	if ((typeAs<ArrayType>(type) || typeAs<StructType>(type)) && storageCopyStreams(ctx.typeMapper, storageType))
		return StorageMemoryCopy::copy(ctx, scope, std::move(slot), storageType, loc);
	auto const* native = ctx.typeMapper.map(type);
	auto value = convertValue(storageType, type, native, ConversionContext::Initialization,
		EvmSlotLowering::materializeRefValue(ctx, scope, std::move(slot), storageType, native, loc),
		loc, &ctx.preEffects());
	auto name = awst::generatedName("__memory_reference_") + std::to_string(awst::NameGen::next("SolIndexAccess.memoryReference"));
	if (!spillEvmMemoryValue(ctx.typeMapper, type, std::move(value), name, loc, ctx.preEffects(),
		OneValue::storageCopy(ctx.typeMapper, storageType)))
		throw SizeError("Cannot preserve returned memory reference");
	return awst::makeVarExpression(name, awst::WType::uint64Type(), loc);
}

std::shared_ptr<awst::Expression> MemoryReference::copyFromMemory(
	ContractContext& ctx, std::shared_ptr<awst::Expression> offset,
	solidity::frontend::Type const* sourceType, solidity::frontend::Type const* type,
	awst::SourceLocation const& loc)
{
	auto name = awst::generatedName("__memory_reference_") + std::to_string(awst::NameGen::next("SolIndexAccess.memoryReference"));
	// The copy is made memory to memory, whatever the object's size, when the object is one block: `bytes` and
	// `string`, an array of values, a struct of values. A narrow value keeps its word; it is cleaned where it is
	// read, as solc cleans it where it encodes it.
	auto const* sourceReference = dynamic_cast<ReferenceType const*>(sourceType);
	auto const* targetReference = dynamic_cast<ReferenceType const*>(type);
	auto const* sourceArray = typeAs<ArrayType>(sourceType);
	auto const* targetArray = typeAs<ArrayType>(type);
	bool const sameLayout = sourceReference && targetReference
		&& ((sourceArray && targetArray && sourceArray->isByteArrayOrString() && targetArray->isByteArrayOrString())
			|| *TypeProvider::withLocation(sourceReference, DataLocation::Memory, false)
				== *TypeProvider::withLocation(targetReference, DataLocation::Memory, false));
	if (sameLayout)
	{
		auto from = ctx.emitSequencedOperand({}, std::move(offset), true, loc);
		if (auto size = flatObjectSize(ctx, sourceType, from, loc))
		{
			size = ctx.emitSequencedOperand({}, std::move(size), true, loc);
			for (auto& statement: EvmMemoryAccess::emitMemoryAlloc(ctx.typeMapper, size, name, loc))
				ctx.preEffects().push_back(std::move(statement));
			auto to = awst::makeVarExpression(name, awst::WType::uint64Type(), loc);
			EvmMemoryAccess::copyMemRangeDirect(ctx.typeMapper, to, std::move(from), std::move(size), loc, ctx.preEffects());
			return to;
		}
		offset = std::move(from);
	}
	auto const* native = ctx.typeMapper.map(type);
	// An object with reference parts that may not fit one AVM value (over 4,096 bytes, or of a size known only at
	// run time) is copied memory to memory, part by part; one that fits is read as one value and written back.
	if (sameLayout && memoryObjectMayExceedOneValue(ctx.typeMapper, type))
	{
		auto copied = copyEvmMemoryValue(ctx.typeMapper, type, std::move(offset), loc);
		if (!copied) return awst::makeIntegerConstant(0, loc); // reported
		return awst::makePinned(ctx.preEffects(), "__memory_reference_copy_", "MemoryReference.copy", std::move(copied), loc);
	}
	auto value = convertValue(sourceType, type, native, ConversionContext::Initialization,
		readArenaValue(ctx, std::move(offset), sourceType, loc), loc, &ctx.preEffects());
	if (!spillEvmMemoryValue(ctx.typeMapper, type, std::move(value), name, loc, ctx.preEffects(), OneValue::readBack()))
		throw SizeError("Cannot copy a memory argument for an ABI-encoded callee");
	return awst::makeVarExpression(name, awst::WType::uint64Type(), loc);
}

std::shared_ptr<awst::Expression> MemoryReference::readArenaValue(
	ContractContext& _ctx, std::shared_ptr<awst::Expression> _off,
	solidity::frontend::Type const* _solType, awst::SourceLocation const& _loc)
{
	auto* mapped = _ctx.typeMapper.map(_solType);
	return builder::materializeEvmMemoryValue(
		_ctx.typeMapper, _solType, mapped, std::move(_off), _loc);
}

} // namespace puyasol::builder
