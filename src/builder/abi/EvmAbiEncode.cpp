#include "builder/abi/EvmAbiEncode.h"

#include "awst/NameGen.h"
#include "builder/avm/BuildArtifacts.h"
#include "builder/abi/EvmValueCodec.h"
#include "builder/types/TypeMapper.h"
#include "builder/types/Arc4Defaults.h"
#include "builder/solc/SolcTypes.h"

#include "Logger.h"
#include <stdexcept>
#include <string>
// solc AST nodes used completely (dynamic_cast / member access); the hub
// headers only forward-declare them.
#include <libsolidity/ast/AST.h>

namespace puyasol::builder
{
using namespace solidity::frontend;

namespace
{
using Statements = std::vector<std::shared_ptr<awst::Statement>>;

std::shared_ptr<awst::Expression> concat(
	std::vector<std::shared_ptr<awst::Expression>> parts,
	awst::SourceLocation const& loc)
{
	if (parts.empty())
		return awst::makeBytesConstant({}, loc);
	auto result = std::move(parts.front());
	for (size_t i = 1; i < parts.size(); ++i)
		result = awst::makeConcat(std::move(result), std::move(parts[i]), loc);
	return result;
}

class Encoder
{
public:
	/// `inPlace`: solc's in-place encoding (ABIFunctions' dynamicInplace, the
	/// preimage of an indexed reference-type event topic): every value inline,
	/// no offsets and no length words, `bytes`/`string` contents padded to a
	/// multiple of 32 bytes. A static value encodes as in the canonical form.
	Encoder(TypeMapper& typeMapper, awst::SourceLocation const& loc, bool inPlace = false):
		m_typeMapper(typeMapper), m_loc(loc), m_inPlace(inPlace)
	{
	}

	std::shared_ptr<awst::Expression> sequence(
		std::vector<Type const*> const& types,
		std::vector<std::shared_ptr<awst::Expression>> values,
		Statements& out)
	{
		if (types.size() != values.size()) throw std::logic_error("ABI type/value arity mismatch");
		if (m_inPlace)
		{
			std::vector<std::shared_ptr<awst::Expression>> parts;
			for (size_t i = 0; i < types.size(); ++i)
			{
				if (!values[i]) throw std::logic_error("Missing ABI value");
				parts.push_back(encodeValue(underlyingType(types[i]), std::move(values[i]), out));
			}
			return concat(std::move(parts), m_loc);
		}
		uint64_t headSize = 0;
		for (auto const* type: types)
			headSize += underlyingType(type)->calldataHeadSize();

		std::vector<std::shared_ptr<awst::Expression>> heads;
		std::vector<std::shared_ptr<awst::Expression>> tails;
		std::shared_ptr<awst::Expression> tailOffset = awst::makeIntegerConstant(headSize, m_loc);
		for (size_t i = 0; i < types.size(); ++i)
		{
			auto const* type = underlyingType(types[i]);
			auto value = std::move(values[i]);
			if (!value) throw std::logic_error("Missing ABI value");
			if (!type->isDynamicallyEncoded())
			{
				heads.push_back(encodeValue(type, std::move(value), out));
				continue;
			}
			auto tail = awst::makeEvalOnce(
				encodeValue(type, std::move(value), out), m_loc);
			heads.push_back(awst::makeUInt64Word(tailOffset, m_loc));
			tailOffset = awst::makeUInt64BinOp(std::move(tailOffset), awst::UInt64BinaryOperator::Add, awst::makeLen(tail, m_loc), m_loc);
			tails.push_back(std::move(tail));
		}
		auto head = concat(std::move(heads), m_loc);
		if (tails.empty())
			return head;
		return awst::makeConcat(
			std::move(head), concat(std::move(tails), m_loc), m_loc);
	}

private:
	std::shared_ptr<awst::Expression> encodeValue(
		Type const* type, std::shared_ptr<awst::Expression> value,
		Statements& out)
	{
		if (isWordType(type))
			return valueToEvmWord(
				m_typeMapper, type, std::move(value), m_loc);
		// No dynamic part: the in-place encoding is the canonical one (and
		// shares its outlined helpers).
		if (m_inPlace && !type->isDynamicallyEncoded())
			return Encoder(m_typeMapper, m_loc).sequence({type}, {std::move(value)}, out);
		if (auto const* array = typeAs<ArrayType>(type))
		{
			if (array->isByteArrayOrString())
			{
				auto bytes = awst::makeEvalOnce(valueFromArc4(
					m_typeMapper, type, std::move(value), m_loc), m_loc);
				bytes = awst::makeAsBytesIfNeeded(std::move(bytes), m_loc);
				if (m_inPlace) return awst::makeRightPadTo32Multiple(bytes, m_loc);
				return awst::makeConcat(
					awst::makeUInt64Word(awst::makeLen(bytes, m_loc), m_loc),
					awst::makeRightPadTo32Multiple(bytes, m_loc), m_loc);
			}
			// Byte-identical word arrays already need only a slice/length prefix.
			if (isByteIdenticalEvmWord(underlyingType(array->baseType())))
				return arrayElements(array, std::move(value), out);
			return aggregate(array, std::move(value), out);
		}
		if (auto const* structure = typeAs<StructType>(type))
			return aggregate(structure, std::move(value), out);
		throw std::logic_error("Unsupported ABI encoder leaf");
	}

	std::shared_ptr<awst::Expression> arrayElements(
		ArrayType const* array, std::shared_ptr<awst::Expression> value,
		Statements& out)
	{
		// A calldata slice of a non-byte array arrives reinterpreted to plain
		// `bytes`, but those bytes ARE the ARC-4 array encoding the slice
		// builder just concatenated ([uint16 count][elements]). Relabel it so
		// ArrayLength and IndexExpression have an array to work on — they
		// reject a bare `bytes` operand ("expected ReferenceArray or ARC4Array").
		if (value->wtype == awst::WType::bytesType())
			if (auto const* arrayW = m_typeMapper.map(array);
				arrayW && arrayW != awst::WType::bytesType())
				value = awst::makeReinterpretCast(std::move(value), arrayW, m_loc);

		auto arrayValue = awst::makeEvalOnce(std::move(value), m_loc);
		auto const* elemType = underlyingType(array->baseType());
		auto const* elemW = arrayElementType(arrayValue->wtype);
		auto count = array->isDynamicallySized()
			? std::static_pointer_cast<awst::Expression>(
				awst::makeArrayLength(arrayValue, awst::WType::uint64Type(), m_loc))
			: awst::makeIntegerConstant(static_cast<uint64_t>(array->length()), m_loc);
		count = awst::makeEvalOnce(std::move(count), m_loc);

		// solc's 256-bit integers and bytes32 have no padding to validate or
		// clean. Their ARC4 array body already is the required EVM word sequence.
		if (isByteIdenticalEvmWord(elemType) && isArc4EncodedType(arrayValue->wtype))
		{
			std::shared_ptr<awst::Expression> bytes = awst::makeAsBytes(arrayValue, m_loc);
			if (array->isDynamicallySized())
			{
				bytes = awst::makeExtract3(bytes, awst::makeIntegerConstant(2, m_loc), awst::makeUInt64BinOp(count,
					awst::UInt64BinaryOperator::Mult, awst::makeIntegerConstant(32, m_loc), m_loc), m_loc);
				if (!m_inPlace) bytes = awst::makeConcat(awst::makeUInt64Word(count, m_loc), std::move(bytes), m_loc);
			}
			return bytes;
		}

		int id = awst::NameGen::next("EvmAbiEncode.array");
		std::string suffix = std::to_string(id);
		auto bytesVar = [&](std::string const& stem) {
			return awst::makeVarExpression(
				awst::generatedName("__evmabi_") + stem + "_" + suffix,
				awst::WType::bytesType(), m_loc);
		};
		auto uintVar = [&](std::string const& stem) {
			return awst::makeVarExpression(
				awst::generatedName("__evmabi_") + stem + "_" + suffix,
				awst::WType::uint64Type(), m_loc);
		};
		// Static elements are all head: only dynamic ones need the tails and
		// their offset. In place, every element is inline.
		bool const tails = elemType->isDynamicallyEncoded() && !m_inPlace;
		out.push_back(awst::makeAssignmentStatement(
			bytesVar("heads"), awst::makeBytesConstant({}, m_loc), m_loc));
		if (tails)
			out.push_back(awst::makeAssignmentStatement(
				bytesVar("tails"), awst::makeBytesConstant({}, m_loc), m_loc));
		out.push_back(awst::makeAssignmentStatement(uintVar("n"), count, m_loc));
		out.push_back(awst::makeAssignmentStatement(uintVar("i"), awst::makeIntegerConstant(0, m_loc), m_loc));
		if (tails)
			out.push_back(awst::makeAssignmentStatement(
				uintVar("tailoff"), awst::makeUInt64BinOp(uintVar("n"), awst::UInt64BinaryOperator::Mult,
					awst::makeIntegerConstant(elemType->calldataHeadSize(), m_loc), m_loc), m_loc));

		auto body = awst::makeBlock(m_loc);
		auto element = awst::makeIndexExpression(
			arrayValue, uintVar("i"), elemW, m_loc);
		if (tails)
		{
			auto encoded = awst::makeEvalOnce(
				encodeValue(elemType, std::move(element), body->body), m_loc);
			body->body.push_back(awst::makeAssignmentStatement(
				bytesVar("heads"), awst::makeConcat(bytesVar("heads"),
					awst::makeUInt64Word(uintVar("tailoff"), m_loc), m_loc), m_loc));
			body->body.push_back(awst::makeAssignmentStatement(
				bytesVar("tails"), awst::makeConcat(bytesVar("tails"), encoded, m_loc), m_loc));
			body->body.push_back(awst::makeAssignmentStatement(
				uintVar("tailoff"), awst::makeUInt64BinOp(uintVar("tailoff"), awst::UInt64BinaryOperator::Add,
					awst::makeLen(encoded, m_loc), m_loc), m_loc));
		}
		else
		{
			body->body.push_back(awst::makeAssignmentStatement(
				bytesVar("heads"), awst::makeConcat(bytesVar("heads"),
					encodeValue(elemType, std::move(element), body->body), m_loc), m_loc));
		}
		out.push_back(awst::makeCountedWhile(uintVar("i"), uintVar("n"), std::move(body), m_loc));

		std::shared_ptr<awst::Expression> encoded = bytesVar("heads");
		if (tails) encoded = awst::makeConcat(std::move(encoded), bytesVar("tails"), m_loc);
		if (!array->isDynamicallySized() || m_inPlace)
			return encoded;
		return awst::makeConcat(awst::makeUInt64Word(uintVar("n"), m_loc), std::move(encoded), m_loc);
	}

	std::shared_ptr<awst::Expression> aggregate(
		Type const* type, std::shared_ptr<awst::Expression> value,
		Statements& out)
	{
		auto const* array = typeAs<ArrayType>(type);
		auto build = [&](auto snapshot, Statements& body) {
			return array ? arrayElements(array, std::move(snapshot), body)
				: structFields(typeAs<StructType>(type), std::move(snapshot), body);
		};
		auto const* physical = m_typeMapper.map(type);
		if (!isArc4EncodedType(physical) || !awst::structurallyEquivalent(value->wtype, physical))
			return build(std::move(value), out);

		// The layout identifies the helper: same-shaped structs
		// share it. Pass an immutable ARC4 byte snapshot, not a mutable
		// argument requiring a dummy write-back.
		auto& arts = m_typeMapper.artifacts();
		auto const* bytes = awst::WType::bytesType();
		auto id = outlinedHelper(arts, (m_inPlace ? "abi-encode-inplace:" : "abi-encode:") + layoutKey(type),
			[&] { return "__puyasol_abi_encode_" + std::to_string(arts.bufferSubroutines.size()); },
			{{"value", bytes, m_loc}}, bytes, true, m_loc, [&](awst::Block& body) {
				auto snapshot = awst::makeVarExpression("snapshot", physical, m_loc);
				body.body.push_back(awst::makeAssignmentStatement(snapshot, awst::makeReinterpretCast(
					awst::makeVarExpression("value", bytes, m_loc), physical, m_loc), m_loc));
				auto encoded = build(snapshot, body.body);
				body.body.push_back(awst::makeReturnStatement(std::move(encoded), m_loc));
			});
		return awst::makeSubroutineCall(awst::SubroutineID{id}, awst::WType::bytesType(), m_loc, {
			{std::nullopt, awst::makeAsBytes(std::move(value), m_loc)}});
	}

	std::shared_ptr<awst::Expression> structFields(
		StructType const* structure, std::shared_ptr<awst::Expression> value,
		Statements& out)
	{
		auto base = awst::makeEvalOnce(std::move(value), m_loc);
		std::vector<Type const*> types;
		std::vector<std::shared_ptr<awst::Expression>> values;
		for (auto const& member: structure->members(nullptr))
		{
			types.push_back(member.type);
			auto const* fieldW = awst::structFieldType(base->wtype, member.name);
			if (!fieldW)
				fieldW = m_typeMapper.map(member.type);
			values.push_back(awst::makeFieldExpression(
				base, member.name, fieldW, m_loc));
		}
		return sequence(types, std::move(values), out);
	}

	TypeMapper& m_typeMapper;
	awst::SourceLocation const& m_loc;
	bool m_inPlace;
};
}

std::shared_ptr<awst::Expression> encodeEvmAbi(
	TypeMapper& typeMapper,
	std::vector<Type const*> const& components,
	std::vector<std::shared_ptr<awst::Expression>> values,
	awst::SourceLocation const& loc,
	Statements& out)
{
	if (!canRoundTripEvmAbi(components))
	{
		Logger::instance().error("type is not representable in canonical Solidity ABI encoding", loc);
		return awst::makeBytesConstant({}, loc);
	}
	return Encoder(typeMapper, loc).sequence(components, std::move(values), out);
}

std::shared_ptr<awst::Expression> encodeEvmAbiInPlace(
	TypeMapper& typeMapper,
	Type const* type,
	std::shared_ptr<awst::Expression> value,
	awst::SourceLocation const& loc,
	Statements& out)
{
	if (!canRoundTripEvmAbi({type}))
	{
		Logger::instance().error("type is not representable in canonical Solidity ABI encoding", loc);
		return awst::makeBytesConstant({}, loc);
	}
	return Encoder(typeMapper, loc, true).sequence({type}, {std::move(value)}, out);
}

} // namespace puyasol::builder
