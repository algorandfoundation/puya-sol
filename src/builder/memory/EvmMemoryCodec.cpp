#include "builder/memory/EvmMemoryCodec.h"

#include "AvmLimits.h"
#include "Logger.h"
#include "awst/NameGen.h"
#include "builder/avm/BuildArtifacts.h"
#include "builder/memory/EvmMemoryAccess.h"
#include "builder/abi/EvmValueCodec.h"
#include "builder/abi/EvmAbiDecode.h"
#include "builder/types/TypeMapper.h"
#include "builder/types/TypeCoercion.h"
#include "builder/types/Arc4Defaults.h"
#include "builder/memory/MemoryLayout.h"
#include "builder/solc/SourceAnalysis.h"
#include "builder/solc/SolcTypes.h"
#include <libsolidity/ast/Types.h>
#include <algorithm>
#include <optional>
#include <cstdint>
#include <libsolidity/codegen/CompilerUtils.h>

namespace puyasol::builder
{
using namespace solidity::frontend;

namespace
{
/// The ARC4 struct a memory struct lowers to; null (reported) when it holds a mapping.
awst::ARC4Struct const* memoryStructType(TypeMapper& mapper, StructType const* structure, awst::SourceLocation const& loc)
{
	if (structure->containsNestedMapping())
	{
		Logger::instance().error("EVM memory lowering: a memory struct cannot contain a mapping", loc);
		return nullptr;
	}
	return wtypeAs<awst::ARC4Struct>(mapper.map(structure));
}

/// A call result of Solidity type `type` carried as `carrier` is a memory offset to read: a memory reference
/// that fits one value (or any, at a value boundary).
bool readsMemoryResult(TypeMapper& types, Type const* type, awst::WType const* carrier, bool valueBoundary)
{
	return resultForm(type, carrier) == ResultForm::MemoryOffset
		&& (valueBoundary || !memoryUsesArena(types.map(type)));
}
} // namespace

ResultForm resultForm(Type const* type, awst::WType const* carrier)
{
	if (isCalldataReferenceType(carrier)) return ResultForm::CalldataCoordinates;
	if (type->isValueType()) return ResultForm::Value;
	if (type->dataStoredIn(DataLocation::Memory) && carrier == awst::WType::uint64Type()) return ResultForm::MemoryOffset;
	if (type->dataStoredIn(DataLocation::Storage) && carrier == awst::WType::biguintType()) return ResultForm::StorageSlot;
	return ResultForm::Value;
}

std::shared_ptr<awst::Expression> materializeReferenceItem(
	TypeMapper& types, Type const* type, std::shared_ptr<awst::Expression> item,
	awst::SourceLocation const& loc, std::vector<std::shared_ptr<awst::Statement>>& out, bool valueBoundary)
{
	if (!item) return item;
	if (readsMemoryResult(types, type, item->wtype, valueBoundary))
		return materializeEvmMemoryValue(types, type, types.map(type), std::move(item), loc);
	if (isCalldataReferenceType(item->wtype))
	{
		auto const* coordinate = wtypeAs<awst::WTuple>(item->wtype)->types()[0];
		return readCalldataValue(types, awst::makeTupleItem(item, 2, awst::WType::bytesType(), loc),
			type, awst::makeTupleItem(item, 0, coordinate, loc),
			awst::makeTupleItem(item, 1, coordinate, loc), loc, out);
	}
	return item;
}

std::shared_ptr<awst::Expression> spillValueItem(
	TypeMapper& types, Type const* source, Type const* target, std::shared_ptr<awst::Expression> item,
	std::string const& name, awst::SourceLocation const& loc, std::vector<std::shared_ptr<awst::Statement>>& out)
{
	item = materializeReferenceItem(types, source, std::move(item), loc, out);
	return spillEvmMemoryValue(types, target, std::move(item), name, loc, out, OneValue::held(),
		source->dataStoredIn(DataLocation::CallData));
}

std::shared_ptr<awst::Expression> materializeReferenceResult(
	TypeMapper& types, std::vector<Type const*> const& returns,
	std::shared_ptr<awst::Expression> value, awst::SourceLocation const& loc,
	std::vector<std::shared_ptr<awst::Statement>>& out, bool valueBoundary)
{
	auto const* tuple = returns.size() > 1 ? wtypeAs<awst::WTuple>(value->wtype) : nullptr;
	bool needed = false;
	for (size_t i = 0; i < returns.size(); ++i)
	{
		auto const* carrier = tuple ? tuple->types().at(i) : value->wtype;
		needed |= readsMemoryResult(types, returns[i], carrier, valueBoundary) || isCalldataReferenceType(carrier);
	}
	if (!needed) return value;
	auto saved = awst::Local::fresh("__memory_result_", "EvmMemoryCodec.result", value->wtype).at(loc);
	out.push_back(awst::makeAssignmentStatement(saved, value, loc));
	auto items = tuple ? awst::tupleItems(saved, loc)
		: std::vector<std::shared_ptr<awst::Expression>>{saved};
	std::vector<awst::WType const*> elementTypes;
	for (size_t i = 0; i < items.size(); ++i)
	{
		items[i] = materializeReferenceItem(types, returns[i], std::move(items[i]), loc, out, valueBoundary);
		elementTypes.push_back(items[i]->wtype);
	}
	if (!tuple) return items.front();
	auto result = awst::makeTupleExpression(types.createType<awst::WTuple>(std::move(elementTypes)), loc);
	result->items = std::move(items);
	return result;
}

namespace
{
using Statements = std::vector<std::shared_ptr<awst::Statement>>;

bool isReference(Type const* type)
{
	type = underlyingType(type);
	return typeAs<ArrayType>(type)
		|| typeAs<StructType>(type);
}

std::shared_ptr<awst::Expression> checkedUint64Word(
	TypeMapper& mapper, std::shared_ptr<awst::Expression> offset,
	awst::SourceLocation const& loc, Statements& out)
{
	auto once = awst::makeEvalOnce(std::move(offset), loc);
	return checkedWordToUInt64(awst::makeEvalOnce(EvmMemoryAccess::readMemWordDirect(mapper, once, loc), loc),
		"EVM memory word exceeds uint64", loc, out);
}

} // namespace

/// A length or pointer word as uint64: one shared subroutine per program,
/// every length and pointer read is a call.
std::shared_ptr<awst::Expression> readEvmMemoryWord(TypeMapper& mapper,
	std::shared_ptr<awst::Expression> offset, awst::SourceLocation const& loc)
{
	auto id = outlinedHelper(mapper.artifacts(), "memory-word64", [] { return std::string("__puyasol_memory_word64"); },
		{{"offset", awst::WType::uint64Type(), loc}}, awst::WType::uint64Type(), false, loc, [&](awst::Block& body) {
			auto value = checkedUint64Word(mapper, awst::makeVarExpression("offset", awst::WType::uint64Type(), loc), loc, body.body);
			body.body.push_back(awst::makeReturnStatement(std::move(value), loc));
		}, /*outline=*/false);
	return awst::makeSubroutineCall(awst::SubroutineID{id}, awst::WType::uint64Type(), loc, {
		{std::nullopt, std::move(offset)}});
}

namespace
{

/// These scalar arrays have exactly the ARC4 element bytes in memory. Bools
/// bit-pack, references contain pointers, enums need validation and narrow
/// scalars need cleanup, so those keep the element codec.
bool bulkArray(ArrayType const& array)
{
	return isByteIdenticalEvmWord(underlyingType(array.baseType()));
}

class MemoryReader
{
public:
	MemoryReader(TypeMapper& mapper, awst::SourceLocation const& loc):
		m_mapper(mapper), m_loc(loc)
	{
	}

	std::shared_ptr<awst::Expression> read(Type const* type, std::shared_ptr<awst::Expression> offset)
	{
		type = underlyingType(type);
		auto const* array = typeAs<ArrayType>(type);
		bool const aggregate = typeAs<StructType>(type) || (array && !array->isByteArrayOrString());
		// Share code, never values: every call rereads memory. Recursive shapes
		// register their byte-returning helper before descending into children.
		auto& subs = m_mapper.artifacts().bufferSubroutines;
		auto [entry, fresh] = subs.try_emplace(std::string(aggregate ? "memory-read:" : "memory-load:") + layoutKey(type));
		if (fresh)
		{
			std::string id = std::string(aggregate ? "__puyasol_memory_decode_" : "__puyasol_memory_load_")
				+ std::to_string(subs.size());
			auto sub = awst::makeSubroutine(id, id,
				{{"offset", awst::WType::uint64Type(), m_loc}},
				awst::WType::bytesType(), awst::makeBlock(m_loc), false, m_loc);
			if (aggregate) sub->inlineOpt = false;
			entry->second = sub;
			auto value = readValue(type, awst::makeVarExpression("offset", awst::WType::uint64Type(), m_loc), sub->body->body);
			if (!value) return nullptr;
			if (aggregate || array) value = awst::makeAsBytes(std::move(value), m_loc);
			sub->returnType = value->wtype;
			sub->body->body.push_back(awst::makeReturnStatement(std::move(value), m_loc));
		}
		auto call = awst::makeSubroutineCall(awst::SubroutineID{entry->second->id}, entry->second->returnType, m_loc, {
			{std::nullopt, std::move(offset)}});
		if (aggregate || (array && array->isString()))
			return awst::makeReinterpretCast(std::move(call), m_mapper.map(type), m_loc);
		return call;
	}

private:
	std::shared_ptr<awst::Expression> readValue(
		Type const* type, std::shared_ptr<awst::Expression> offset, Statements& out)
	{
		type = underlyingType(type);
		if (isWordType(type))
			return valueFromEvmWord(
				m_mapper, type, word(std::move(offset)), m_loc, out,
				// A memory read is not a trust boundary: inline assembly may
				// legally have dirtied the high bytes, and the EVM masks them.
				PaddingPolicy::Clean, AddressWord::Account);
		if (auto const* array = typeAs<ArrayType>(type))
		{
			if (array->isByteArrayOrString())
				return bytesValue(array, std::move(offset), out);
			return arrayValue(array, std::move(offset), out);
		}
		if (auto const* structure = typeAs<StructType>(type))
			return structValue(structure, std::move(offset));
		Logger::instance().error(
			"EVM memory lowering: unsupported materialisation type '"
			+ (type ? type->toString(true) : std::string("?")) + "'", m_loc);
		return nullptr;
	}

	std::shared_ptr<awst::Expression> word(
		std::shared_ptr<awst::Expression> offset)
	{
		auto once = awst::makeEvalOnce(std::move(offset), m_loc);
		// valueFromEvmWord may inspect the same word several times (width,
		// sign, address and enum cleanup). Keep the complete scratch read — not
		// just its offset — single-evaluation. Without this boundary one typed
		// field read duplicates the multi-slot loads/straddle tree at every
		// inspection site, causing both repeated runtime work and exponential
		// program-size growth in struct-heavy event and ABI codecs.
		return awst::makeEvalOnce(
			EvmMemoryAccess::readMemWordDirect(m_mapper, once, m_loc), m_loc);
	}

	std::shared_ptr<awst::Expression> child(Type const* type, std::shared_ptr<awst::Expression> slot)
	{
		if (isReference(type))
			return read(type, readEvmMemoryWord(m_mapper, std::move(slot), m_loc));
		return read(type, std::move(slot));
	}

	std::shared_ptr<awst::Expression> bytesValue(
		ArrayType const* array, std::shared_ptr<awst::Expression> offset,
		Statements& out)
	{
		auto base = awst::makeEvalOnce(std::move(offset), m_loc);
		auto count = awst::makeEvalOnce(
			checkedUint64Word(m_mapper, base, m_loc, out), m_loc);
		out.push_back(awst::makeAssertStatement(awst::makeNumericCompare(count, awst::NumericComparison::Lte,
					awst::makeIntegerConstant(avm::maxAvmBytesSize, m_loc), m_loc), m_loc, "EVM memory byte value exceeds AVM stack limit"));
		auto data = EvmMemoryAccess::readMemStackRange(
			m_mapper, awst::makeUInt64BinOp(base, awst::UInt64BinaryOperator::Add, awst::makeIntegerConstant(MemoryLayout::word, m_loc), m_loc), count, m_loc);
		if (array->isString())
			return awst::makeReinterpretCast(
				std::move(data), awst::WType::stringType(), m_loc);
		return data;
	}

	std::shared_ptr<awst::Expression> arrayValue(
		ArrayType const* array, std::shared_ptr<awst::Expression> offset,
		Statements& out)
	{
		auto const* arrayW = m_mapper.map(array);
		auto base = awst::makeEvalOnce(std::move(offset), m_loc);
		bool const dynamic = array->isDynamicallySized();
		auto count = awst::makeEvalOnce(dynamic
			? readEvmMemoryWord(m_mapper, base, m_loc)
			: awst::makeIntegerConstant(static_cast<uint64_t>(array->length()), m_loc), m_loc);
		auto elements = dynamic ? awst::makeEvalOnce(awst::makeUInt64BinOp(base, awst::UInt64BinaryOperator::Add,
			awst::makeIntegerConstant(MemoryLayout::word, m_loc), m_loc), m_loc) : base;
		if (bulkArray(*array))
		{
			out.push_back(awst::makeAssertStatement(awst::makeNumericCompare(count, awst::NumericComparison::Lte,
					awst::makeIntegerConstant((avm::maxAvmBytesSize - (dynamic ? 2 : 0)) / MemoryLayout::stride(*array), m_loc), m_loc), m_loc, "EVM memory array value exceeds AVM stack limit"));
			auto bytes = EvmMemoryAccess::readMemStackRange(m_mapper, elements,
				awst::makeUInt64BinOp(count, awst::UInt64BinaryOperator::Mult, awst::makeIntegerConstant(MemoryLayout::stride(*array), m_loc), m_loc), m_loc);
			if (dynamic) bytes = awst::makeConcat(awst::makeUInt16Bytes(count, m_loc), std::move(bytes), m_loc);
			return awst::makeReinterpretCast(std::move(bytes), arrayW, m_loc);
		}
		if (dynamic)
			out.push_back(awst::makeAssertStatement(awst::makeNumericCompare(count, awst::NumericComparison::Lte,
				awst::makeIntegerConstant(65535, m_loc), m_loc), m_loc, "EVM memory array exceeds ARC4 uint16 length"));
		return buildArc4Array(m_mapper, array, count, elements, MemoryLayout::stride(*array),
			[&](auto, auto position, Statements&) { return child(array->baseType(), std::move(position)); },
			m_loc, out);
	}

	std::shared_ptr<awst::Expression> structValue(StructType const* structure, std::shared_ptr<awst::Expression> offset)
	{
		auto const* structW = memoryStructType(m_mapper, structure, m_loc);
		if (!structW)
			return nullptr;
		auto base = awst::makeEvalOnce(std::move(offset), m_loc);
		auto result = awst::makeNewStruct(structW, m_loc);
		for (auto const& member: structure->members(nullptr))
		{
			awst::WType const* fieldW = awst::structFieldType(structW, member.name);
			auto value = child(member.type, awst::makeUInt64BinOp(base, awst::UInt64BinaryOperator::Add,
				awst::makeIntegerConstant(MemoryLayout::memberOffset(*structure, member.name), m_loc), m_loc));
			if (!value)
				return nullptr;
			result->values[member.name] = valueToArc4(
				member.type, std::move(value), fieldW, m_loc);
		}
		return result;
	}

	TypeMapper& m_mapper;
	awst::SourceLocation const& m_loc;
};

class MemoryWriter
{
public:
	MemoryWriter(TypeMapper& mapper, awst::SourceLocation const& loc, bool abiInput = false):
		m_mapper(mapper), m_loc(loc),
		m_abiInput(abiInput)
	{
	}

	std::shared_ptr<awst::Expression> write(
		Type const* type, std::shared_ptr<awst::Expression> value, Statements& out)
	{
		type = underlyingType(type);
		auto const* array = typeAs<ArrayType>(type);
		auto const* physical = m_mapper.map(type);
		if ((!typeAs<StructType>(type) && (!array || array->isByteArrayOrString()))
			|| !isArc4EncodedType(physical) || !awst::structurallyEquivalent(physical, value->wtype))
			return writeValue(type, std::move(value), out);
		auto& arts = m_mapper.artifacts();
		bool failed = false;
		auto const id = outlinedHelper(arts, "memory-write:" + layoutKey(type) + (m_abiInput ? ":abi" : ""),
			[&] { return "__puyasol_memory_encode_" + std::to_string(arts.bufferSubroutines.size()); },
			{{"value", awst::WType::bytesType(), m_loc}}, awst::WType::uint64Type(), /*_pure=*/false, m_loc,
			[&](awst::Block& body) {
				auto offset = writeValue(type, awst::makeReinterpretCast(
					awst::makeVarExpression("value", awst::WType::bytesType(), m_loc), physical, m_loc), body.body);
				if ((failed = !offset)) return;
				body.body.push_back(awst::makeReturnStatement(std::move(offset), m_loc));
			});
		if (failed) return nullptr;
		return awst::makeSubroutineCall(awst::SubroutineID{id}, awst::WType::uint64Type(), m_loc, {
			{std::nullopt, awst::makeAsBytes(std::move(value), m_loc)}});
	}

	std::shared_ptr<awst::Expression> writeValue(
		Type const* type, std::shared_ptr<awst::Expression> value, Statements& out)
	{
		type = underlyingType(type);
		if (isWordType(type))
		{
			auto base = allocate(awst::makeIntegerConstant(MemoryLayout::headSize(*type), m_loc), out);
			scalarAt(type, std::move(value), base, out);
			return base;
		}
		if (auto const* array = typeAs<ArrayType>(type))
		{
			if (array->isByteArrayOrString())
				return bytesValue(array, std::move(value), out);
			return arrayValue(array, std::move(value), out);
		}
		if (auto const* structure = typeAs<StructType>(type))
			return structValue(structure, std::move(value), out);
		Logger::instance().error(
			"EVM memory lowering: unsupported spill type '"
			+ (type ? type->toString(true) : std::string("?")) + "'", m_loc);
		return nullptr;
	}

	std::shared_ptr<awst::Expression> zero(Type const* type, Statements& out)
	{
		type = underlyingType(type);
		if (type->isValueType()) return awst::makeIntegerConstant(0, m_loc);
		if (auto const* array = typeAs<ArrayType>(type))
		{
			if (array->isDynamicallySized()) return awst::makeIntegerConstant(CompilerUtils::zeroPointer, m_loc);
			return zeroArray(array, awst::makeIntegerConstant(array->length().str(), m_loc), out);
		}
		auto const& structure = dynamic_cast<StructType const&>(*type);
		auto base = allocate(awst::makeIntegerConstant(MemoryLayout::headSize(structure), m_loc), out);
		if (!arenaPristine()) zeroRange(base, awst::makeIntegerConstant(MemoryLayout::headSize(structure), m_loc), out);
		for (auto const& member: structure.members(nullptr))
		{
			if (!isReference(member.type)) continue;
			auto value = zero(member.type, out);
			writeEvmMemoryPointer(m_mapper, awst::makeUInt64BinOp(base, awst::UInt64BinaryOperator::Add, awst::makeIntegerConstant(MemoryLayout::memberOffset(structure, member.name), m_loc), m_loc),
				std::move(value), m_loc, out);
		}
		return base;
	}

	std::shared_ptr<awst::Expression> zeroArray(ArrayType const* array,
		std::shared_ptr<awst::Expression> count, Statements& out)
	{
		auto const staticCount = awst::uint64Literal(count.get());
		count = pin(std::move(count), out, "zerocount");
		if (array->isByteArrayOrString())
		{
			int id = awst::NameGen::next("EvmMemoryCodec.bytes");
			std::string name = awst::generatedName("__evmmem_boff_") + std::to_string(id);
			awst::appendAll(out, EvmMemoryAccess::emitBytesArenaAlloc(m_mapper, count, name, id, m_loc));
			if (!arenaPristine())
			{
				// Legacy solc clears the payload; viaIR also clears its word padding.
				auto extent = m_mapper.profile().viaIRSequencing
					? awst::makeUInt64BinOp(awst::makeUInt64BinOp(count, awst::UInt64BinaryOperator::Add, awst::makeIntegerConstant(31, m_loc), m_loc),
						awst::UInt64BinaryOperator::BitAnd, awst::makeIntegerConstant(~uint64_t{31}, m_loc), m_loc) : count;
				if (staticCount) extent = awst::makeIntegerConstant(m_mapper.profile().viaIRSequencing
					? (*staticCount + 31) & ~uint64_t{31} : *staticCount, m_loc);
				zeroRange(awst::makeUInt64BinOp(awst::makeVarExpression(name, awst::WType::uint64Type(), m_loc), awst::UInt64BinaryOperator::Add, awst::makeIntegerConstant(MemoryLayout::word, m_loc), m_loc),
					std::move(extent), out);
			}
			return awst::makeVarExpression(name, awst::WType::uint64Type(), m_loc);
		}
		uint64_t const head = array->isDynamicallySized() ? MemoryLayout::word : 0;
		auto prefix = awst::makeIntegerConstant(head, m_loc);
		// A literal count gives a literal size, which the allocator folds.
		std::shared_ptr<awst::Expression> size;
		if (staticCount)
			size = awst::makeIntegerConstant(checkedSize<uint64_t>(solidity::bigint(head) + solidity::bigint(*staticCount)
				* MemoryLayout::stride(*array), "memory allocation"), m_loc);
		else size = awst::makeUInt64BinOp(prefix, awst::UInt64BinaryOperator::Add, awst::makeUInt64BinOp(count, awst::UInt64BinaryOperator::Mult,
				awst::makeIntegerConstant(MemoryLayout::stride(*array), m_loc), m_loc), m_loc);
		auto base = allocate(std::move(size), out);
		if (array->isDynamicallySized())
			writeEvmMemoryPointer(m_mapper, base, count, m_loc, out);
		if (!arenaPristine() && !isReference(array->baseType()))
		{
			std::shared_ptr<awst::Expression> extent = awst::makeUInt64BinOp(count, awst::UInt64BinaryOperator::Mult,
				awst::makeIntegerConstant(MemoryLayout::stride(*array), m_loc), m_loc);
			if (staticCount) extent = awst::makeIntegerConstant(
				checkedSize<uint64_t>(solidity::bigint(*staticCount) * MemoryLayout::stride(*array), "memory allocation"), m_loc);
			zeroRange(awst::makeUInt64BinOp(base, awst::UInt64BinaryOperator::Add, prefix, m_loc), std::move(extent), out);
		}
		if (!isReference(array->baseType())) return base;
		auto index = awst::Local::fresh("__mem_zero_", "EvmMemoryCodec.zero", awst::WType::uint64Type()).at(m_loc);
		out.push_back(awst::makeAssignmentStatement(index, awst::makeIntegerConstant(0, m_loc), m_loc));
		auto body = awst::makeBlock(m_loc);
		auto value = zero(array->baseType(), body->body);
		writeEvmMemoryPointer(m_mapper, awst::makeUInt64BinOp(awst::makeUInt64BinOp(base, awst::UInt64BinaryOperator::Add, prefix, m_loc), awst::UInt64BinaryOperator::Add, awst::makeUInt64BinOp(index, awst::UInt64BinaryOperator::Mult,
			awst::makeIntegerConstant(MemoryLayout::stride(*array), m_loc), m_loc), m_loc), std::move(value), m_loc, body->body);
		out.push_back(awst::makeCountedWhile(index, count, std::move(body), m_loc));
		return base;
	}

	bool writeAt(Type const* type, std::shared_ptr<awst::Expression> value,
		std::shared_ptr<awst::Expression> offset, Statements& out)
	{
		type = underlyingType(type);
		if (isWordType(type))
		{
			scalarAt(type, std::move(value), std::move(offset), out);
			return true;
		}
		if (auto const* array = typeAs<ArrayType>(type))
		{
			if (array->isByteArrayOrString())
				return false;
			if (array->isDynamicallySized())
				return dynamicArrayAt(
					array, std::move(value), std::move(offset), out);
			return fixedArrayAt(array, std::move(value), std::move(offset), out);
		}
		if (auto const* structure = typeAs<StructType>(type))
			return structAt(structure, std::move(value), std::move(offset), out);
		return false;
	}

	void scalarAt(Type const* type, std::shared_ptr<awst::Expression> value,
		std::shared_ptr<awst::Expression> offset, Statements& out)
	{
		// One store per (scalar type, value carrier); a call per site.
		auto const* carrier = value->wtype;
		auto& arts = m_mapper.artifacts();
		// Scalar carriers encode their complete physical shape in their name.
		auto const id = outlinedHelper(arts, "memory-store:" + layoutKey(type) + ":" + carrier->name(),
			[&] { return "__puyasol_memory_store_" + std::to_string(arts.bufferSubroutines.size()); },
			{{"offset", awst::WType::uint64Type(), m_loc}, {"value", carrier, m_loc}}, awst::WType::voidType(),
			/*_pure=*/false, m_loc, [&](awst::Block& body) {
				EvmMemoryAccess::writeMemWordDirect(m_mapper, awst::makeVarExpression("offset", awst::WType::uint64Type(), m_loc),
					valueToEvmWord(m_mapper, type, awst::makeVarExpression("value", carrier, m_loc), m_loc, AddressWord::Account),
					m_loc, body.body);
				body.body.push_back(awst::makeReturnStatement(nullptr, m_loc));
			}, /*_outline=*/false);
		auto call = awst::makeSubroutineCall(awst::SubroutineID{id}, awst::WType::voidType(), m_loc, {
			{std::nullopt, std::move(offset)},
			{std::nullopt, std::move(value)}});
		out.push_back(awst::makeExpressionStatement(std::move(call), m_loc));
	}

private:
	/// Clear the actual byte extent, in bounded chunks. A single bzero cannot
	/// represent an allocation larger than one AVM value.
	void zeroRange(std::shared_ptr<awst::Expression> offset,
		std::shared_ptr<awst::Expression> length, Statements& out)
	{
		if (auto size = awst::uint64Literal(length.get()); size && *size <= avm::maxAvmBytesSize)
			{
				if (*size == 32)
					EvmMemoryAccess::writeMemWordDirect(m_mapper, std::move(offset), awst::makeBzero(32, m_loc), m_loc, out);
				else if (*size != 0)
					EvmMemoryAccess::writeMemFixedDirect(m_mapper, std::move(offset), awst::makeBzero(length, m_loc), m_loc, out);
				return;
			}
		std::string const id = "__puyasol_memory_zero";
		outlinedHelper(m_mapper.artifacts(), id, [&] { return id; }, {{"offset", awst::WType::uint64Type(), m_loc},
			{"length", awst::WType::uint64Type(), m_loc}}, awst::WType::voidType(), /*_pure=*/false, m_loc,
			[&](awst::Block& body) {
				auto at = awst::makeVarExpression("offset", awst::WType::uint64Type(), m_loc), left = awst::makeVarExpression("length", awst::WType::uint64Type(), m_loc), chunk = awst::makeVarExpression("chunk", awst::WType::uint64Type(), m_loc);
				auto loop = awst::makeBlock(m_loc);
				loop->body.push_back(awst::makeAssignmentStatement(chunk, awst::makeConditional(
					awst::makeNumericCompare(left, awst::NumericComparison::Lt,
						awst::makeIntegerConstant(avm::maxAvmBytesSize, m_loc), m_loc),
					left, awst::makeIntegerConstant(avm::maxAvmBytesSize, m_loc), awst::WType::uint64Type(), m_loc),
					m_loc));
				EvmMemoryAccess::writeMemFixedDirect(m_mapper, at, awst::makeBzero(chunk, m_loc), m_loc, loop->body);
				loop->body.push_back(awst::makeAssignmentStatement(at, awst::makeUInt64BinOp(at, awst::UInt64BinaryOperator::Add, chunk, m_loc), m_loc));
				loop->body.push_back(awst::makeAssignmentStatement(left,
					awst::makeUInt64BinOp(left, awst::UInt64BinaryOperator::Sub, chunk, m_loc), m_loc));
				body.body.push_back(awst::makeWhileLoop(awst::makeNumericCompare(left,
					awst::NumericComparison::Ne, awst::makeIntegerConstant(0, m_loc), m_loc), std::move(loop), m_loc));
				body.body.push_back(awst::makeReturnStatement(nullptr, m_loc));
			});
		auto call = awst::makeSubroutineCall(awst::SubroutineID{id}, awst::WType::voidType(), m_loc, {
			{std::nullopt, std::move(offset)},
			{std::nullopt, std::move(length)}});
		out.push_back(awst::makeExpressionStatement(std::move(call), m_loc));
	}

	/// Fresh allocations come from memory the preamble zeroed and nothing has
	/// written above the free-memory pointer. Read-only Yul cannot dirty it;
	/// raw writes and forged references conservatively require initialization.
	bool arenaPristine() const
	{
		return !m_mapper.program().hasRawOrTemporaryMemoryWrites && !m_mapper.scratchLayout().tracksMemorySize();
	}

	std::shared_ptr<awst::Expression> allocate(
		std::shared_ptr<awst::Expression> size, Statements& out)
	{
		int id = awst::NameGen::next("EvmMemoryCodec.alloc");
		std::string name = awst::generatedName("__evmmem_off_") + std::to_string(id);
		awst::appendAll(out, EvmMemoryAccess::emitMemoryAlloc(m_mapper, std::move(size), name, m_loc));
		return awst::makeVarExpression(name, awst::WType::uint64Type(), m_loc);
	}

	std::shared_ptr<awst::Expression> pin(
		std::shared_ptr<awst::Expression> value, Statements& out,
		char const* category)
	{
		return awst::makePinned(out, "__evmmem_" + std::string(category) + "_", "EvmMemoryCodec.pin", std::move(value), m_loc);
	}

	std::shared_ptr<awst::Expression> bytesValue(
		ArrayType const* array, std::shared_ptr<awst::Expression> value,
		Statements& out)
	{
		value = valueFromArc4(m_mapper, array, std::move(value), m_loc);
		std::string const id = m_abiInput ? "__puyasol_memory_abi_bytes" : "__puyasol_memory_new_bytes";
		// A single use may inline; repeated initializations share the body.
		outlinedHelper(m_mapper.artifacts(), id, [&] { return id; }, {{"value", awst::WType::bytesType(), m_loc}},
			awst::WType::uint64Type(), /*_pure=*/false, m_loc, [&](awst::Block& body) {
				auto bytes = awst::makeVarExpression("value", awst::WType::bytesType(), m_loc);
				auto offset = awst::makeVarExpression("offset", awst::WType::uint64Type(), m_loc);
				int unique = awst::NameGen::next("EvmMemoryCodec.bytes");
				awst::appendAll(body.body, EvmMemoryAccess::emitBytesArenaAlloc(
					m_mapper, awst::makeLen(bytes, m_loc), "offset", unique, m_loc));
				EvmMemoryAccess::writeMemBytesDirect(m_mapper,
					awst::makeUInt64BinOp(offset, awst::UInt64BinaryOperator::Add, awst::makeIntegerConstant(MemoryLayout::word, m_loc), m_loc), bytes,
					unique, m_loc, body.body);
				// Solc's ABI byte decoder clears a full word after the payload,
				// including an empty payload, past the FMP: assembly that wrote
				// there reads zeros, and msize sees it. The word starts where the
				// payload ends, at any byte: it may lie across two pages.
				if (m_abiInput)
					EvmMemoryAccess::writeMemWordDirect(m_mapper, awst::makeUInt64BinOp(
						awst::makeUInt64BinOp(offset, awst::UInt64BinaryOperator::Add,
							awst::makeIntegerConstant(32, m_loc), m_loc), awst::UInt64BinaryOperator::Add,
						awst::makeLen(bytes, m_loc), m_loc), awst::makeBzero(32, m_loc), m_loc, body.body,
						/*_unaligned=*/true);
				body.body.push_back(awst::makeReturnStatement(offset, m_loc));
			}, /*_outline=*/false);
		auto call = awst::makeSubroutineCall(awst::SubroutineID{id}, awst::WType::uint64Type(), m_loc, {
			{std::nullopt, awst::makeAsBytes(std::move(value), m_loc)}});
		return pin(std::move(call), out, "bytes_offset");
	}

	void writeChild(Type const* type,
		std::shared_ptr<awst::Expression> value,
		std::shared_ptr<awst::Expression> slot,
		Statements& out)
	{
		if (isReference(type))
		{
			auto childOffset = write(type, std::move(value), out);
			if (!childOffset)
				return;
			writeEvmMemoryPointer(m_mapper, std::move(slot), std::move(childOffset), m_loc, out);
			return;
		}
		scalarAt(type, std::move(value), std::move(slot), out);
	}

	std::shared_ptr<awst::Expression> arrayValue(
		ArrayType const* array, std::shared_ptr<awst::Expression> value,
		Statements& out)
	{
		auto arrayValue = pin(std::move(value), out, "array");

		if (!array->isDynamicallySized())
		{
			auto base = allocate(awst::makeIntegerConstant(MemoryLayout::headSize(*array), m_loc), out);
			fixedArrayAt(array, arrayValue, base, out);
			return base;
		}

		auto count = pin(awst::makeArrayLength(
			arrayValue, awst::WType::uint64Type(), m_loc), out, "arraycount");
		auto size = awst::makeUInt64BinOp(awst::makeIntegerConstant(MemoryLayout::word, m_loc), awst::UInt64BinaryOperator::Add, awst::makeUInt64BinOp(
			count, awst::UInt64BinaryOperator::Mult,
			awst::makeIntegerConstant(MemoryLayout::stride(*array), m_loc), m_loc), m_loc);
		auto base = pin(allocate(std::move(size), out), out, "arraybase");
		writeEvmMemoryPointer(m_mapper, base, count, m_loc, out);
		writeArrayElements(array, arrayValue, base, count, out);
		return base;
	}

	void writeArrayElements(ArrayType const* array,
		std::shared_ptr<awst::Expression> arrayValue,
		std::shared_ptr<awst::Expression> base,
		std::shared_ptr<awst::Expression> count,
		Statements& out)
	{
		if (bulkArray(*array)
			&& awst::structurallyEquivalent(m_mapper.map(array), arrayValue->wtype))
		{
			std::shared_ptr<awst::Expression> bytes = awst::makeAsBytes(arrayValue, m_loc);
			if (array->isDynamicallySized())
			{
				bytes = awst::makeExtract3(bytes, awst::makeIntegerConstant(2, m_loc),
					awst::makeUInt64BinOp(count, awst::UInt64BinaryOperator::Mult, awst::makeIntegerConstant(MemoryLayout::stride(*array), m_loc), m_loc), m_loc);
				base = awst::makeUInt64BinOp(base, awst::UInt64BinaryOperator::Add, awst::makeIntegerConstant(MemoryLayout::word, m_loc), m_loc);
			}
			EvmMemoryAccess::writeMemFixedDirect(m_mapper, std::move(base), std::move(bytes), m_loc, out);
			return;
		}
		auto const* elemW = arrayElementType(m_mapper.map(array));
		auto const* elemType = array->baseType();
		int id = awst::NameGen::next("EvmMemoryCodec.writeArray");
		std::string suffix = std::to_string(id);
		auto idxVar = [&]() { return awst::makeVarExpression(
			awst::generatedName("__evmmem_wi_") + suffix, awst::WType::uint64Type(), m_loc); };
		out.push_back(awst::makeAssignmentStatement(idxVar(), awst::makeIntegerConstant(0, m_loc), m_loc));

		auto body = awst::makeBlock(m_loc);
		auto element = awst::makeIndexExpression(
			arrayValue, idxVar(), elemW, m_loc);
		auto slot = awst::makeUInt64BinOp(awst::makeUInt64BinOp(base, awst::UInt64BinaryOperator::Add, awst::makeIntegerConstant(array->isDynamicallySized() ? MemoryLayout::word : 0, m_loc), m_loc), awst::UInt64BinaryOperator::Add,
			awst::makeUInt64BinOp(idxVar(), awst::UInt64BinaryOperator::Mult,
				awst::makeIntegerConstant(MemoryLayout::stride(*array), m_loc), m_loc), m_loc);
		writeChild(elemType, std::move(element), std::move(slot), body->body);
		out.push_back(awst::makeCountedWhile(idxVar(), count, std::move(body), m_loc));
	}

	bool dynamicArrayAt(ArrayType const* array,
		std::shared_ptr<awst::Expression> value,
		std::shared_ptr<awst::Expression> offset, Statements& out)
	{
		auto arrayValue = pin(std::move(value), out, "array");
		auto count = pin(awst::makeArrayLength(
			arrayValue, awst::WType::uint64Type(), m_loc), out, "arraycount");
		auto base = awst::makeEvalOnce(std::move(offset), m_loc);
		auto oldCount = readEvmMemoryWord(m_mapper, base, m_loc);
		out.push_back(awst::makeAssertStatement(awst::makeNumericCompare(count, awst::NumericComparison::Eq,
				std::move(oldCount), m_loc), m_loc, "callee changed a memory array root length"));
		writeArrayElements(array, arrayValue, base, count, out);
		return true;
	}

	std::shared_ptr<awst::Expression> structValue(
		StructType const* structure, std::shared_ptr<awst::Expression> value,
		Statements& out)
	{
		auto const* structW = memoryStructType(m_mapper, structure, m_loc);
		if (!structW)
			return nullptr;
		auto base = pin(allocate(awst::makeIntegerConstant(MemoryLayout::headSize(*structure), m_loc), out),
			out, "structbase");
		structAt(structure, std::move(value), base, out);
		return base;
	}

	bool fixedArrayAt(ArrayType const* array,
		std::shared_ptr<awst::Expression> value,
		std::shared_ptr<awst::Expression> base, Statements& out)
	{
		auto const* arrayW = m_mapper.map(array);
		auto const* elemW = arrayElementType(arrayW);
		auto const* elemType = array->baseType();
		auto arrayValue = pin(std::move(value), out, "fixedarray");
		uint64_t count = static_cast<uint64_t>(array->length());
		if (count > 4 || bulkArray(*array))
		{
			writeArrayElements(array, arrayValue, base, awst::makeIntegerConstant(count, m_loc), out);
			return true;
		}
		for (uint64_t i = 0; i < count; ++i)
		{
			auto element = awst::makeIndexExpression(
				arrayValue, awst::makeIntegerConstant(i, m_loc), elemW, m_loc);
			writeChild(elemType, std::move(element),
				awst::makeUInt64BinOp(base, awst::UInt64BinaryOperator::Add, awst::makeIntegerConstant(i * MemoryLayout::stride(*array), m_loc), m_loc), out);
		}
		return true;
	}

	bool structAt(StructType const* structure,
		std::shared_ptr<awst::Expression> value,
		std::shared_ptr<awst::Expression> base, Statements& out)
	{
		if (structure->containsNestedMapping())
			return false;
		auto const* structW = wtypeAs<awst::ARC4Struct>(
			m_mapper.map(structure));
		if (!structW)
			return false;
		auto structValue = pin(std::move(value), out, "struct");
		// solc relocates reference members (including nested fixed arrays) to
		// the struct's location. Raw declaration types still refer to storage.
		for (auto const& member: structure->members(nullptr))
		{
			awst::WType const* fieldW = awst::structFieldType(structW, member.name);
			auto field = awst::makeFieldExpression(
				structValue, member.name, fieldW, m_loc);
			writeChild(member.type, std::move(field), awst::makeUInt64BinOp(base, awst::UInt64BinaryOperator::Add,
				awst::makeIntegerConstant(MemoryLayout::memberOffset(*structure, member.name), m_loc),
				m_loc), out);
		}
		return true;
	}

	TypeMapper& m_mapper;
	awst::SourceLocation const& m_loc;
	bool m_abiInput;
};

/// A deep copy of a memory object into fresh memory, as an ABI round trip gives (abi.decode(abi.encode(x))): every
/// reference reached gets its own copy, so the copy shares nothing with its source and two copies share nothing with
/// each other. Memory to memory, never one AVM value, so it has no 4,096-byte bound: arrays of words move as ranges,
/// other scalars word by word through their codec (cleaned, as the encoder cleans them), references recursively.
/// One helper per layout.
class MemoryCopier
{
public:
	MemoryCopier(TypeMapper& mapper, awst::SourceLocation const& loc): m_mapper(mapper), m_loc(loc) {}

	/// The copy's offset (uint64) of the object at `offset`; null (reported) for a layout memory cannot hold.
	std::shared_ptr<awst::Expression> copy(Type const* type, std::shared_ptr<awst::Expression> offset)
	{
		type = underlyingType(type);
		auto& arts = m_mapper.artifacts();
		bool failed = false;
		auto const id = outlinedHelper(arts, "memory-clone:" + layoutKey(type),
			[&] { return "__puyasol_memory_clone_" + std::to_string(arts.bufferSubroutines.size()); },
			{{"offset", awst::WType::uint64Type(), m_loc}}, awst::WType::uint64Type(), /*_pure=*/false, m_loc,
			[&](awst::Block& body) {
				auto copied = copyObject(type, u64var("offset"), body.body);
				if ((failed = !copied)) return;
				body.body.push_back(awst::makeReturnStatement(std::move(copied), m_loc));
			});
		if (failed) return nullptr;
		return awst::makeSubroutineCall(awst::SubroutineID{id}, awst::WType::uint64Type(), m_loc, {
			{std::nullopt, std::move(offset)}});
	}

private:
	std::shared_ptr<awst::Expression> u64(uint64_t value) const { return awst::makeIntegerConstant(value, m_loc); }
	std::shared_ptr<awst::VarExpression> u64var(std::string const& name) const
	{
		return awst::makeVarExpression(name, awst::WType::uint64Type(), m_loc);
	}
	std::shared_ptr<awst::Expression> add(std::shared_ptr<awst::Expression> a, std::shared_ptr<awst::Expression> b) const
	{
		return awst::makeUInt64BinOp(std::move(a), awst::UInt64BinaryOperator::Add, std::move(b), m_loc);
	}
	std::shared_ptr<awst::Expression> pin(std::shared_ptr<awst::Expression> value, Statements& out, char const* category) const
	{
		return awst::makePinned(out, "__evmmem_copy_" + std::string(category) + "_", "EvmMemoryCodec.copy", std::move(value), m_loc);
	}
	std::shared_ptr<awst::Expression> allocate(std::shared_ptr<awst::Expression> size, Statements& out) const
	{
		auto name = awst::generatedName("__evmmem_copy_off_") + std::to_string(awst::NameGen::next("EvmMemoryCodec.copyAlloc"));
		awst::appendAll(out, EvmMemoryAccess::emitMemoryAlloc(m_mapper, std::move(size), name, m_loc));
		return u64var(name);
	}

	std::shared_ptr<awst::Expression> copyObject(Type const* type, std::shared_ptr<awst::Expression> source, Statements& out)
	{
		if (auto const* array = typeAs<ArrayType>(type))
			return array->isByteArrayOrString() ? copyBytes(std::move(source), out) : copyArray(*array, std::move(source), out);
		if (auto const* structure = typeAs<StructType>(type); structure && !structure->containsNestedMapping())
		{
			auto target = pin(allocate(u64(MemoryLayout::headSize(*structure)), out), out, "struct");
			for (auto const& member: structure->members(nullptr))
			{
				auto const at = u64(MemoryLayout::memberOffset(*structure, member.name));
				if (!copyChild(member.type, add(source, at), add(target, at), out)) return nullptr;
			}
			return target;
		}
		Logger::instance().error("EVM memory lowering: cannot copy a memory '"
			+ (type ? type->toString(true) : std::string("?")) + "'", m_loc);
		return nullptr;
	}

	/// [length word][data], the data copied as a range and the padding after it cleared, as solc's decoder clears it.
	std::shared_ptr<awst::Expression> copyBytes(std::shared_ptr<awst::Expression> source, Statements& out)
	{
		auto count = pin(readEvmMemoryWord(m_mapper, source, m_loc), out, "bytescount");
		int const id = awst::NameGen::next("EvmMemoryCodec.copyBytes");
		auto const name = awst::generatedName("__evmmem_copy_boff_") + std::to_string(id);
		awst::appendAll(out, EvmMemoryAccess::emitBytesArenaAlloc(m_mapper, count, name, id, m_loc));
		auto data = add(u64var(name), u64(MemoryLayout::word));
		EvmMemoryAccess::copyMemRangeDirect(m_mapper, data, add(source, u64(MemoryLayout::word)), count, m_loc, out);
		if (m_mapper.program().hasRawOrTemporaryMemoryWrites || m_mapper.scratchLayout().tracksMemorySize())
		{
			// Fresh memory is zero unless raw writes dirtied the arena above the free memory pointer.
			auto pad = pin(awst::makeUInt64BinOp(awst::makeUInt64BinOp(u64(MemoryLayout::word), awst::UInt64BinaryOperator::Sub,
				awst::makeUInt64BinOp(count, awst::UInt64BinaryOperator::Mod, u64(MemoryLayout::word), m_loc), m_loc),
				awst::UInt64BinaryOperator::Mod, u64(MemoryLayout::word), m_loc), out, "bytespad");
			auto clear = awst::makeBlock(m_loc);
			EvmMemoryAccess::writeMemFixedDirect(m_mapper, add(data, count), awst::makeBzero(pad, m_loc), m_loc, clear->body);
			out.push_back(awst::makeIfElse(awst::makeNumericCompare(pad, awst::NumericComparison::Ne, u64(0), m_loc),
				std::move(clear), nullptr, m_loc));
		}
		return u64var(name);
	}

	std::shared_ptr<awst::Expression> copyArray(ArrayType const& array, std::shared_ptr<awst::Expression> source, Statements& out)
	{
		bool const dynamic = array.isDynamicallySized();
		uint64_t const head = dynamic ? MemoryLayout::word : 0;
		uint64_t const stride = MemoryLayout::stride(array);
		auto count = dynamic ? pin(readEvmMemoryWord(m_mapper, source, m_loc), out, "count")
			: u64(checkedSize<uint64_t>(array.length(), "memory array length"));
		auto const staticCount = awst::uint64Literal(count.get());
		auto extent = staticCount
			? u64(checkedSize<uint64_t>(solidity::bigint(*staticCount) * stride, "memory allocation"))
			: awst::makeUInt64BinOp(count, awst::UInt64BinaryOperator::Mult, u64(stride), m_loc);
		auto target = pin(allocate(staticCount ? u64(head + checkedSize<uint64_t>(solidity::bigint(*staticCount) * stride,
			"memory allocation")) : add(u64(head), extent), out), out, "array");
		if (dynamic) writeEvmMemoryPointer(m_mapper, target, count, m_loc, out);
		auto from = add(source, u64(head)), to = add(target, u64(head));
		if (bulkArray(array))
		{
			EvmMemoryAccess::copyMemRangeDirect(m_mapper, std::move(to), std::move(from), std::move(extent), m_loc, out);
			return target;
		}
		auto index = awst::Local::fresh("__evmmem_copy_i_", "EvmMemoryCodec.copyIndex", awst::WType::uint64Type()).at(m_loc);
		out.push_back(awst::makeAssignmentStatement(index, u64(0), m_loc));
		auto body = awst::makeBlock(m_loc);
		auto at = pin(awst::makeUInt64BinOp(index, awst::UInt64BinaryOperator::Mult, u64(stride), m_loc), body->body, "at");
		if (!copyChild(array.baseType(), add(from, at), add(to, at), body->body)) return nullptr;
		out.push_back(awst::makeCountedWhile(index, count, std::move(body), m_loc));
		return target;
	}

	/// One element or member word: a reference's own copy, or the scalar read and stored through its codec.
	bool copyChild(Type const* type, std::shared_ptr<awst::Expression> from, std::shared_ptr<awst::Expression> to, Statements& out)
	{
		if (isReference(type))
		{
			auto copied = copy(type, readEvmMemoryWord(m_mapper, std::move(from), m_loc));
			if (!copied) return false;
			writeEvmMemoryPointer(m_mapper, std::move(to), std::move(copied), m_loc, out);
			return true;
		}
		auto value = MemoryReader(m_mapper, m_loc).read(type, std::move(from));
		if (!value) return false;
		MemoryWriter(m_mapper, m_loc).scalarAt(type, std::move(value), std::move(to), out);
		return true;
	}

	TypeMapper& m_mapper;
	awst::SourceLocation const& m_loc;
};
}

std::shared_ptr<awst::Expression> evmMemoryElementOffset(
	TypeMapper& typeMapper,
	ArrayType const& array,
	std::shared_ptr<awst::Expression> base,
	std::shared_ptr<awst::Expression> index,
	awst::SourceLocation const& loc)
{
	uint64_t const stride = MemoryLayout::stride(array);
	unsigned const head = MemoryLayout::word;
	auto const id = outlinedHelper(typeMapper.artifacts(), "memory-element:" + std::to_string(stride) + ":" + std::to_string(head),
		[&] { return "__puyasol_memory_element_" + std::to_string(stride) + "_" + std::to_string(head); },
		{{"base", awst::WType::uint64Type(), loc}, {"index", awst::WType::uint64Type(), loc}},
		awst::WType::uint64Type(), /*_pure=*/false, loc, [&](awst::Block& block) {
			auto& body = block.body;
			auto count = readEvmMemoryWord(typeMapper, awst::makeVarExpression("base", awst::WType::uint64Type(), loc), loc);
			body.push_back(awst::makeAssertStatement(awst::makeNumericCompare(awst::makeVarExpression("index", awst::WType::uint64Type(), loc), awst::NumericComparison::Lt, std::move(count), loc), loc, "array index out of bounds"));
			body.push_back(awst::makeReturnStatement(awst::makeUInt64BinOp(awst::makeUInt64BinOp(awst::makeVarExpression("base", awst::WType::uint64Type(), loc), awst::UInt64BinaryOperator::Add, awst::makeIntegerConstant(head, loc), loc), awst::UInt64BinaryOperator::Add,
				awst::makeUInt64BinOp(awst::makeVarExpression("index", awst::WType::uint64Type(), loc), awst::UInt64BinaryOperator::Mult, awst::makeIntegerConstant(stride, loc), loc), loc), loc));
		}, /*_outline=*/false);
	return awst::makeSubroutineCall(awst::SubroutineID{id}, awst::WType::uint64Type(), loc, {
		{std::nullopt, std::move(base)},
		{std::nullopt, std::move(index)}});
}

void writeEvmMemoryPointer(
	TypeMapper& typeMapper,
	std::shared_ptr<awst::Expression> offset,
	std::shared_ptr<awst::Expression> pointer,
	awst::SourceLocation const& loc,
	Statements& out)
{
	EvmMemoryAccess::writeMemWordDirect(typeMapper, std::move(offset), awst::makeUInt64Word(std::move(pointer), loc), loc, out);
}

std::shared_ptr<awst::Expression> materializeEvmMemoryValue(
	TypeMapper& typeMapper,
	Type const* solType,
	awst::WType const* wtype,
	std::shared_ptr<awst::Expression> offset,
	awst::SourceLocation const& loc)
{
	auto result = MemoryReader(typeMapper, loc).read(solType, std::move(offset));
	if (result && wtype && result->wtype != wtype)
		result = valueToArc4(solType, std::move(result), wtype, loc);
	return result;
}

std::shared_ptr<awst::Expression> spillEvmMemoryValue(
	TypeMapper& typeMapper,
	Type const* solType,
	std::shared_ptr<awst::Expression> value,
	std::string const& offVar,
	awst::SourceLocation const& loc,
	Statements& out, OneValue const&, bool abiInput)
{
	auto offset = MemoryWriter(typeMapper, loc, abiInput).write(solType, std::move(value), out);
	if (!offset)
		return nullptr;
	out.push_back(awst::makeAssignmentStatement(
		awst::makeVarExpression(offVar, awst::WType::uint64Type(), loc),
		std::move(offset), loc));
	return awst::makeVarExpression(offVar, awst::WType::uint64Type(), loc);
}

std::shared_ptr<awst::Expression> copyEvmMemoryValue(
	TypeMapper& typeMapper, Type const* solType, std::shared_ptr<awst::Expression> offset,
	awst::SourceLocation const& loc)
{
	return MemoryCopier(typeMapper, loc).copy(solType, std::move(offset));
}

std::shared_ptr<awst::Expression> copyMemoryResults(
	TypeMapper& types, std::vector<Type const*> const& returns,
	std::shared_ptr<awst::Expression> value, awst::SourceLocation const& loc, Statements& out)
{
	auto const* tuple = returns.size() > 1 ? wtypeAs<awst::WTuple>(value->wtype) : nullptr;
	auto pointer = [&](size_t i) {
		return resultForm(returns[i], tuple ? tuple->types().at(i) : value->wtype) == ResultForm::MemoryOffset;
	};
	// The callee's objects are the results, and nothing but the results reaches them: each memory argument reached
	// the callee as a copy, or as a fresh object that holds no pointer (MemoryOperand::buildMemoryReference). What
	// the decoding on EVM changes is sharing: two results, or two parts of one, that are one object become two.
	// Copying every result but one undoes that sharing; the one left is the first that holds no pointer (nothing in
	// it to share), and a `bytes` or `string` only when no assembly writes memory (its padding is then clean, as
	// decoded).
	bool const dirtyPadding = types.program().hasRawOrTemporaryMemoryWrites || types.scratchLayout().tracksMemorySize();
	auto flat = [&](Type const* type) {
		type = underlyingType(type);
		auto const* array = typeAs<ArrayType>(type);
		if (array && array->isByteArrayOrString()) return !dirtyPadding;
		return (array || typeAs<StructType>(type)) && !MemoryLayout::holdsPointers(*type);
	};
	std::optional<size_t> kept;
	std::vector<size_t> copies;
	for (size_t i = 0; i < returns.size(); ++i)
		if (pointer(i))
		{
			if (!kept && flat(returns[i])) kept = i;
			else copies.push_back(i);
		}
	if (copies.empty()) return value;
	auto saved = awst::Local::fresh("__memory_copy_", "EvmMemoryCodec.copyResult", value->wtype).at(loc);
	out.push_back(awst::makeAssignmentStatement(saved, value, loc));
	auto items = tuple ? awst::tupleItems(saved, loc) : std::vector<std::shared_ptr<awst::Expression>>{saved};
	for (size_t i: copies)
	{
		auto copied = copyEvmMemoryValue(types, returns[i], std::move(items[i]), loc);
		if (!copied) return value; // reported
		items[i] = awst::makePinned(out, "__memory_result_copy_", "EvmMemoryCodec.copyResult", std::move(copied), loc);
	}
	if (!tuple) return items.front();
	auto result = awst::makeTupleExpression(tuple, loc);
	result->items = std::move(items);
	return result;
}

bool writeEvmMemoryValueAt(
	TypeMapper& typeMapper,
	Type const* solType,
	std::shared_ptr<awst::Expression> value,
	std::shared_ptr<awst::Expression> offset,
	awst::SourceLocation const& loc,
	Statements& out)
{
	return MemoryWriter(typeMapper, loc).writeAt(
		solType, std::move(value), std::move(offset), out);
}

std::shared_ptr<awst::Expression> defaultEvmMemoryValue(
	TypeMapper& typeMapper, Type const* solType,
	awst::SourceLocation const& loc, Statements& out)
{
	return MemoryWriter(typeMapper, loc).zero(solType, out);
}

std::shared_ptr<awst::Expression> allocateEvmMemoryArray(
	TypeMapper& typeMapper, ArrayType const* array, std::shared_ptr<awst::Expression> count,
	awst::SourceLocation const& loc, Statements& out)
{
	return MemoryWriter(typeMapper, loc).zeroArray(array, std::move(count), out);
}

std::shared_ptr<awst::Expression> defaultDeclarationValue(
	TypeMapper& types, solidity::frontend::VariableDeclaration const& declaration,
	awst::SourceLocation const& loc, std::vector<std::shared_ptr<awst::Statement>>& out)
{
	if (types.program().memoryRepresentation.usesPointer(declaration))
		return defaultEvmMemoryValue(types, declaration.type(), loc, out);
	// Exact placement: the free-memory pointer moves by solc's allocation of the value-backed local.
	if (declaration.referenceLocation() == solidity::frontend::VariableDeclaration::Location::Memory
		&& types.program().preserveMemoryObjects)
		if (uint64_t const size = MemoryLayout::defaultAllocationSize(*declaration.type()))
			awst::appendAll(out, EvmMemoryAccess::emitMemoryAlloc(types, awst::makeIntegerConstant(size, loc),
				awst::generatedName("__fmp_shadow_") + std::to_string(static_cast<int>(declaration.id())), loc));
	return TypeCoercion::makeDefaultValue(types.map(declaration.type()), loc);
}

} // namespace puyasol::builder
