#include "builder/memory/EvmAbiMemoryEncode.h"

#include "builder/types/Arc4Defaults.h"
#include "builder/memory/EvmMemoryCodec.h"
#include "builder/abi/EvmValueCodec.h"
#include "builder/avm/BuildArtifacts.h"
#include "builder/solc/SourceAnalysis.h"
#include "builder/memory/MemoryLayout.h"
#include "builder/types/ConversionPlan.h"
#include "builder/types/TypeMapper.h"
#include "builder/memory/EvmMemoryAccess.h"
#include "builder/solc/SolcTypes.h"

#include <libsolidity/ast/AST.h>
#include <algorithm>
#include <stdexcept>

namespace puyasol::builder
{
using namespace solidity::frontend;
namespace
{
using Expr = std::shared_ptr<awst::Expression>;
using Statements = std::vector<std::shared_ptr<awst::Statement>>;
using Operand = MemoryEncodeOperand;

class MemoryEncoder
{
public:
	MemoryEncoder(TypeMapper& mapper, awst::SourceLocation const& loc):
		m_mapper(mapper), m_loc(loc) {}

	Expr sequence(std::vector<Operand> operands, Expr destination, bool packed, Statements& out, Expr* forwarded = nullptr)
	{
		std::vector<Expr> heads, tails;
		auto base = pin(std::move(destination), out);
		uint64_t headSize = 0;
		if (!packed)
			for (auto const& operand: operands)
				headSize += underlyingType(operand.encodingType)->calldataHeadSize();
		auto tail = pin(add(base, u64(headSize)), out);
		uint64_t headOffset = 0;
		for (auto& operand: operands)
		{
			auto const* type = underlyingType(operand.encodingType);
			Expr part;
			if (packed)
				assign(tail, value(std::move(operand), tail, true, out, forwarded ? &part : nullptr), out);
			else if (type->isDynamicallyEncoded())
			{
				auto offset = word(sub(tail, base));
				if (forwarded) offset = pin(std::move(offset), out);
				write(add(base, u64(headOffset)), offset, out);
				assign(tail, value(std::move(operand), tail, false, out, forwarded ? &part : nullptr), out);
				if (forwarded) { heads.push_back(std::move(offset)); tails.push_back(std::move(part)); }
			}
			else
				out.push_back(awst::makeExpressionStatement(
					value(std::move(operand), add(base, u64(headOffset)), false, out, forwarded ? &part : nullptr), m_loc));
			if (forwarded && (packed || !type->isDynamicallyEncoded())) heads.push_back(std::move(part));
			if (!packed) headOffset += type->calldataHeadSize();
		}
		if (forwarded)
		{
			heads.insert(heads.end(), tails.begin(), tails.end());
			if (std::any_of(heads.begin(), heads.end(), [](auto const& part) { return !part; }))
				throw std::logic_error("ABI memory encoder: a forwarded value needs scalar or literal operands");
			*forwarded = awst::makeBytesConstant({}, m_loc);
			for (auto& part: heads) *forwarded = awst::makeConcat(std::move(*forwarded), std::move(part), m_loc);
		}
		return tail;
	}

private:
	Expr u64(uint64_t n) const { return awst::makeIntegerConstant(n, m_loc); }
	Expr op(Expr a, awst::UInt64BinaryOperator operation, Expr b) const
	{
		return awst::makeUInt64BinOp(std::move(a), operation, std::move(b), m_loc);
	}
	Expr add(Expr a, Expr b) const { return op(std::move(a), awst::UInt64BinaryOperator::Add, std::move(b)); }
	Expr sub(Expr a, Expr b) const { return op(std::move(a), awst::UInt64BinaryOperator::Sub, std::move(b)); }
	Expr round(Expr n) const
	{
		return op(add(std::move(n), u64(31)), awst::UInt64BinaryOperator::BitAnd, u64(~uint64_t{31}));
	}
	Expr word(Expr n) const { return awst::makeUInt64Word(std::move(n), m_loc); }
	void assign(Expr variable, Expr value, Statements& out) const
	{
		out.push_back(awst::makeAssignmentStatement(std::move(variable), std::move(value), m_loc));
	}
	Expr pin(Expr value, Statements& out) const
	{
		return awst::makePinned(out, "__abi_memory_", "abi-memory", std::move(value), m_loc);
	}
	void write(Expr destination, Expr bytes, Statements& out) const
	{
		// Selectors and packed arguments make even aligned objects' fields
		// cross page boundaries. Never apply the aligned-object shortcut here.
		EvmMemoryAccess::writeMemWordDirect(m_mapper, std::move(destination), std::move(bytes), m_loc, out, true);
	}

	Expr value(Operand operand, Expr destination, bool packed, Statements& out, Expr* forwarded = nullptr)
	{
		auto const* type = underlyingType(operand.encodingType);
		if (isWordType(type))
		{
			auto native = operand.memory
				? materializeEvmMemoryValue(m_mapper, operand.sourceType, m_mapper.map(operand.sourceType), operand.value, m_loc)
				: valueFromArc4(m_mapper, operand.sourceType, operand.value, m_loc);
			if (*underlyingType(operand.sourceType) != *type)
				native = convertValue(operand.sourceType, type, m_mapper.map(type), ConversionContext::AbiArgument,
					std::move(native), m_loc, &out);
			auto bytes = valueToEvmWord(m_mapper, type, std::move(native), m_loc);
			uint64_t width = packed ? type->fullEncodingType(false, true, true)->calldataEncodedSize(false) : 32;
			if (packed && width < 32 && !type->leftAligned())
				bytes = awst::makeConcat(awst::makeExtract(std::move(bytes), 32 - width, width, m_loc),
					awst::makeBzero(32 - width, m_loc), m_loc);
			if (forwarded)
			{
				bytes = pin(std::move(bytes), out);
				*forwarded = width == 32 ? bytes : awst::makeExtract(bytes, 0, width, m_loc);
			}
			write(destination, std::move(bytes), out);
			return add(destination, u64(width));
		}

		// Each aggregate shape has one loop/helper, regardless of how often it
		// occurs in the source. Memory helpers pass pointers; native helpers pass
		// immutable snapshots to avoid mutable-argument write-back conventions.
		auto const* physical = operand.value->wtype;
		auto const* array = typeAs<ArrayType>(type);
		// Byte copies already use shared memory primitives. Keeping their small
		// wrapper inline preserves constant offsets and the creation budget.
		bool const share = (typeAs<StructType>(type) || (array && !array->isByteArrayOrString()))
			&& (operand.memory || isArc4EncodedType(physical));
		if (!share) return aggregate(std::move(operand), std::move(destination), packed, out, forwarded);
		auto& arts = m_mapper.artifacts();
		std::string key = "abi-memory:" + layoutKey(operand.sourceType) + ":" + layoutKey(type)
			+ (operand.memory ? ":pointer" : ":value") + (packed ? ":packed" : ":canonical");
		auto const* carrier = operand.memory ? awst::WType::uint64Type() : awst::WType::bytesType();
		auto id = outlinedHelper(arts, key,
			[&] { return "__puyasol_abi_memory_" + std::to_string(arts.bufferSubroutines.size()); },
			{{"value", carrier, m_loc}, {"destination", awst::WType::uint64Type(), m_loc}},
			awst::WType::uint64Type(), false, m_loc, [&](awst::Block& body) {
				auto argument = awst::makeVarExpression("value", carrier, m_loc);
				Operand input = operand;
				input.value = operand.memory ? argument : pin(awst::makeReinterpretCast(argument, physical, m_loc), body.body);
				auto end = aggregate(std::move(input), awst::makeVarExpression("destination", awst::WType::uint64Type(), m_loc), packed, body.body);
				body.body.push_back(awst::makeReturnStatement(std::move(end), m_loc));
			});
		return awst::makeSubroutineCall(awst::SubroutineID{id}, awst::WType::uint64Type(), m_loc, {
			{std::nullopt, operand.memory ? operand.value : awst::makeAsBytes(operand.value, m_loc)},
			{std::nullopt, std::move(destination)}});
	}

	Operand child(Operand const& parent, Type const* source, Type const* target, Expr slot)
	{
		if (!source->isValueType()) slot = readEvmMemoryWord(m_mapper, std::move(slot), m_loc);
		return {source, target, std::move(slot), parent.memory, false};
	}

	Expr aggregate(Operand operand, Expr destination, bool packed, Statements& out, Expr* forwarded = nullptr)
	{
		auto const* type = underlyingType(operand.encodingType);
		if (auto const* array = typeAs<ArrayType>(type))
		{
			auto const* source = typeAs<ArrayType>(operand.sourceType);
			if (!source) throw std::logic_error("ABI memory encoder array source mismatch");
			if (array->isByteArrayOrString()) return bytes(std::move(operand), destination, packed, out, forwarded);
			return elements(std::move(operand), *source, *array, destination, packed, out);
		}
		if (auto const* structure = typeAs<StructType>(type))
		{
			auto const* source = typeAs<StructType>(operand.sourceType);
			if (!source || packed) throw std::logic_error("Invalid ABI memory struct encoding");
			std::vector<Operand> fields;
			auto base = pin(operand.value, out);
			for (auto const& member: structure->members(nullptr))
			{
				if (operand.memory)
					fields.push_back(child(operand, source->members(nullptr).memberType(member.name), member.type,
						add(base, u64(MemoryLayout::memberOffset(*source, member.name)))));
				else
				{
					auto const* field = awst::structFieldType(base->wtype, member.name);
					fields.push_back({member.type, member.type, awst::makeFieldExpression(base, member.name,
						field ? field : m_mapper.map(member.type), m_loc)});
				}
			}
			return sequence(std::move(fields), destination, false, out);
		}
		throw std::logic_error("Unsupported ABI memory encoder aggregate");
	}

	Expr bytes(Operand operand, Expr destination, bool packed, Statements& out, Expr* forwarded)
	{
		Expr data = operand.memory ? pin(operand.value, out)
			: pin(awst::makeAsBytes(valueFromArc4(m_mapper, operand.sourceType, operand.value, m_loc), m_loc), out);
		auto length = pin(operand.memory ? readEvmMemoryWord(m_mapper, data, m_loc) : awst::makeLen(data, m_loc), out);
		auto start = pin(packed ? destination : add(destination, u64(32)), out);
		if (!packed) write(destination, word(length), out);
		if (operand.memory)
			EvmMemoryAccess::copyMemRangeDirect(m_mapper, start, add(data, u64(32)), length, m_loc, out);
		else
		{
			if (operand.literal) data = awst::makeConcat(data,
				awst::makeBzero(sub(round(length), length), m_loc), m_loc);
			if (forwarded)
			{
				data = pin(std::move(data), out);
				*forwarded = packed ? awst::makeExtract3(data, u64(0), length, m_loc)
					: awst::makeConcat(word(length), data, m_loc);
			}
			EvmMemoryAccess::writeMemFixedDirect(m_mapper, start, data, m_loc, out);
		}
		// Memory/calldata copies clear a full word after the payload, including
		// empty payloads. Literal stores only clear their final partial word.
		if (!operand.literal) write(add(start, length), awst::makeBzero(32, m_loc), out);
		return add(start, packed ? length : round(length));
	}

	Expr elements(Operand operand, ArrayType const& source, ArrayType const& target, Expr destination, bool packed, Statements& out)
	{
		if (!operand.memory && operand.value->wtype == awst::WType::bytesType())
			operand.value = awst::makeReinterpretCast(operand.value, m_mapper.map(&source), m_loc);
		auto input = pin(operand.value, out);
		auto count = pin(!source.isDynamicallySized() ? u64(static_cast<uint64_t>(source.length()))
			: operand.memory ? readEvmMemoryWord(m_mapper, input, m_loc)
			: awst::makeArrayLength(input, awst::WType::uint64Type(), m_loc), out);
		bool const includeLength = !packed && target.isDynamicallySized();
		if (includeLength) write(destination, word(count), out);
		auto base = pin(includeLength ? add(destination, u64(32)) : destination, out);
		// Full words need neither padding cleanup nor element conversion. Raw
		// writers can forge overlapping arrays/FMP: retain solc's forward loop
		// there, since the shared bulk copier has memmove semantics.
		if (isByteIdenticalEvmWord(source.baseType())
			&& *underlyingType(source.baseType()) == *underlyingType(target.baseType())
			&& (operand.memory ? !m_mapper.program().hasRawOrTemporaryMemoryWrites
				: isArc4EncodedType(input->wtype)))
		{
			auto length = op(count, awst::UInt64BinaryOperator::Mult, u64(32));
			if (operand.memory)
				EvmMemoryAccess::copyMemRangeDirect(m_mapper, base,
					add(input, u64(source.isDynamicallySized() ? MemoryLayout::word : 0)), length, m_loc, out);
			else
				EvmMemoryAccess::writeMemFixedDirect(m_mapper, base,
					awst::makeExtract3(awst::makeAsBytes(input, m_loc), u64(source.isDynamicallySized() ? 2 : 0), length, m_loc), m_loc, out);
			return add(base, std::move(length));
		}
		auto head = pin(base, out);
		auto tail = pin(add(base,
			op(count, awst::UInt64BinaryOperator::Mult, u64(target.baseType()->calldataHeadSize()))), out);
		auto index = pin(u64(0), out);
		auto loop = awst::makeBlock(m_loc);
		auto& body = loop->body;
		Operand item;
		if (operand.memory)
		{
			auto slot = add(input, add(u64(source.isDynamicallySized() ? MemoryLayout::word : 0),
				op(index, awst::UInt64BinaryOperator::Mult, u64(MemoryLayout::stride(source)))));
			item = child(operand, source.baseType(), target.baseType(), std::move(slot));
		}
		else item = {source.baseType(), target.baseType(), awst::makeIndexExpression(input, index, arrayElementType(input->wtype), m_loc)};
		if (target.baseType()->isDynamicallyEncoded())
		{
			write(head, word(sub(tail, base)), body);
			assign(tail, value(std::move(item), tail, false, body), body);
		}
		else body.push_back(awst::makeExpressionStatement(value(std::move(item), head, false, body), m_loc));
		assign(head, add(head, u64(target.baseType()->calldataHeadSize())), body);
		out.push_back(awst::makeCountedWhile(index, count, loop, m_loc));
		return tail;
	}

	TypeMapper& m_mapper;
	awst::SourceLocation const& m_loc;
};
} // namespace

std::shared_ptr<awst::Expression> encodeEvmAbiToMemory(
	TypeMapper& mapper, std::vector<MemoryEncodeOperand> operands, Expr destination,
	bool packed, awst::SourceLocation const& loc, Statements& out, Expr* forwarded)
{
	return MemoryEncoder(mapper, loc).sequence(std::move(operands), std::move(destination), packed, out, forwarded);
}
} // namespace puyasol::builder
