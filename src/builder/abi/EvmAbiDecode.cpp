#include "builder/abi/EvmAbiDecode.h"

#include "Logger.h"
#include "awst/NameGen.h"
#include "builder/abi/EvmValueCodec.h"
#include "builder/abi/ByteSlice.h"
#include "builder/types/TypeCoercion.h"
#include "builder/types/TypeMapper.h"
#include "builder/avm/BuildArtifacts.h"
#include "builder/solc/SolcTypes.h"

#include <functional>
#include <stdexcept>
// solc AST nodes used completely (dynamic_cast / member access); the hub
// headers only forward-declare them.
#include <libsolidity/ast/AST.h>

namespace puyasol::builder
{
using namespace solidity::frontend;

namespace
{
using Statements = std::vector<std::shared_ptr<awst::Statement>>;

/// `end <= len(blob)`, else the decoder's out-of-bounds revert.
std::shared_ptr<awst::Statement> assertWithin(std::shared_ptr<awst::Expression> end,
	std::shared_ptr<awst::Expression> blob, awst::SourceLocation const& loc)
{
	return awst::makeAssertStatement(awst::makeNumericCompare(std::move(end),
		awst::NumericComparison::Lte, awst::makeLen(std::move(blob), loc), loc), loc, "EVM ABI decode out of bounds");
}

/// The 32-byte word of `blob` at uint64 `position`, asserting it lies in bounds.
std::shared_ptr<awst::Expression> checkedWord(std::shared_ptr<awst::Expression> blob,
	std::shared_ptr<awst::Expression> position, awst::SourceLocation const& loc, Statements& out)
{
	auto pos = awst::makeEvalOnce(std::move(position), loc);
	out.push_back(assertWithin(awst::makeUInt64BinOp(pos, awst::UInt64BinaryOperator::Add,
		awst::makeIntegerConstant(32, loc), loc), blob, loc));
	return awst::makeExtract3(std::move(blob), pos, awst::makeIntegerConstant(32, loc), loc);
}

/// A leaf of the EVM entry over ApplicationArgs[1], the calldata body: `name(__off)`, one method per contract,
/// created on first use. `value` builds what it returns from `__off`.
std::shared_ptr<awst::SubroutineCallExpression> entryLeaf(TypeMapper& types, BuildArtifacts::EntryLeaf leaf,
	std::string const& name, awst::WType const* returnType, std::shared_ptr<awst::Expression> position,
	awst::SourceLocation const& loc,
	std::function<std::shared_ptr<awst::Expression>(std::shared_ptr<awst::Expression>, Statements&)> const& value)
{
	auto const helper = contractHelper(types.artifacts(), "evm-entry:" + name, [&] { return name; },
		{{"__off", awst::WType::uint64Type(), loc}}, returnType, loc, [&](awst::Block& body) {
			auto result = value(awst::makeVarExpression("__off", awst::WType::uint64Type(), loc), body.body);
			body.body.push_back(awst::makeReturnStatement(std::move(result), loc));
		}, leaf);
	return awst::makeSubroutineCall(awst::InstanceMethodTarget{helper.name}, helper.returnType, loc,
		{{std::nullopt, std::move(position)}});
}

/// `__evm_decw(__off)`: the 32-byte word at `__off`. extract3 fails past the calldata's end itself.
std::shared_ptr<awst::Expression> entryWord(TypeMapper& types, std::shared_ptr<awst::Expression> position,
	awst::SourceLocation const& loc)
{
	auto call = entryLeaf(types, BuildArtifacts::EntryLeaf::Word, "__evm_decw", awst::WType::bytesType(),
		std::move(position), loc, [&](auto offset, Statements&) {
			return awst::makeExtract3(awst::makeAppArg(1, loc), std::move(offset),
				awst::makeIntegerConstant(32, loc), loc);
		});
	call->resultWidth = 32; // one calldata word
	return call;
}

/// `__evm_deco(__off)`: an offset or a length, a word that fits 64 bits.
std::shared_ptr<awst::Expression> entryOffset(TypeMapper& types, std::shared_ptr<awst::Expression> position,
	awst::SourceLocation const& loc)
{
	return entryLeaf(types, BuildArtifacts::EntryLeaf::Offset, "__evm_deco", awst::WType::uint64Type(),
		std::move(position), loc, [&](auto offset, Statements& body) {
			return checkedWordToUInt64(awst::makeEvalOnce(entryWord(types, std::move(offset), loc), loc),
				"EVM ABI offset exceeds uint64", loc, body);
		});
}

/// `__evm_arga(__off)`: an address, a word whose padding is clean.
std::shared_ptr<awst::Expression> entryAddress(TypeMapper& types, std::shared_ptr<awst::Expression> position,
	awst::SourceLocation const& loc)
{
	return entryLeaf(types, BuildArtifacts::EntryLeaf::Address, "__evm_arga", awst::WType::accountType(),
		std::move(position), loc, [&](auto offset, Statements& body) {
			return checkedWordToAccount(awst::makeEvalOnce(entryWord(types, std::move(offset), loc), loc), loc, body);
		});
}

/// Where the decoded bytes live.
enum class Source
{
	Blob,    ///< a value blob: every read is bounds-checked
	Router,  ///< ApplicationArgs[1] at the EVM entry: the entry's word, offset and address leaves
	Frame,   ///< a narrow calldata frame reference: entry and tail checks proved its extent
};

class Decoder
{
public:
	Decoder(TypeMapper& typeMapper, std::shared_ptr<awst::Expression> blob,
		awst::SourceLocation const& loc, Source source = Source::Blob):
		m_typeMapper(typeMapper), m_routerBody(source == Source::Router), m_frame(source == Source::Frame),
		m_blob(m_routerBody ? std::move(blob) : awst::makeEvalOnce(std::move(blob), loc)), m_loc(loc)
	{
	}

	std::shared_ptr<awst::Expression> tuple(
		std::vector<Type const*> const& components,
		awst::WType const* target, Statements& out, std::set<size_t> const& skip = {})
	{
		if (components.size() == 1
			&& target->kind() != awst::WTypeKind::WTuple)
			return skip.contains(0) ? TypeCoercion::makeDefaultValue(target, m_loc)
				: head(components[0], awst::makeIntegerConstant(0, m_loc), awst::makeIntegerConstant(0, m_loc), out);

		auto result = awst::makeTupleExpression(target, m_loc);
		result->items = heads(components, nullptr, out, skip);
		return result;
	}

	/// Each component's head at `base` + its head offset; without a base the
	/// offsets stay constants.
	std::vector<std::shared_ptr<awst::Expression>> heads(std::vector<Type const*> const& types,
		std::shared_ptr<awst::Expression> const& base, Statements& out, std::set<size_t> const& skip = {})
	{
		std::vector<std::shared_ptr<awst::Expression>> items;
		// solc checks the complete head once (abi_decode_tuple); its words are then in bounds.
		uint64_t headSize = 0;
		for (auto const* type: types) headSize += type->calldataHeadSize();
		bool const checked = !m_routerBody && !m_frame && headSize > 0;
		if (checked) bounds(base ? base : awst::makeIntegerConstant(0, m_loc), awst::makeIntegerConstant(headSize, m_loc), out);
		uint64_t cursor = 0;
		for (auto const* type: types)
		{
			if (skip.contains(items.size()))
			{
				items.push_back(TypeCoercion::makeDefaultValue(m_typeMapper.map(type), m_loc));
				cursor += type->calldataHeadSize();
				continue;
			}
			std::shared_ptr<awst::Expression> at = awst::makeIntegerConstant(cursor, m_loc);
			if (base) at = awst::makeUInt64BinOp(base, awst::UInt64BinaryOperator::Add, std::move(at), m_loc);
			items.push_back(head(type, base ? base : awst::makeIntegerConstant(0, m_loc), std::move(at), out, checked));
			cursor += type->calldataHeadSize();
		}
		return items;
	}

	std::shared_ptr<awst::Expression> calldataValue(Type const* type,
		std::shared_ptr<awst::Expression> offset, std::shared_ptr<awst::Expression> length, Statements& out)
	{
		if (auto const* array = typeAs<ArrayType>(type); array && array->isDynamicallySized())
		{
			auto count = IntCoercion::checkedAllocationSizeToUint64(out, std::move(length), m_loc);
			if (array->isByteArrayOrString())
			{
				auto bytes = m_frame ? awst::makeExtract3(m_blob, std::move(offset), count, m_loc)
					: readPaddedBytes(m_typeMapper, m_blob, std::move(offset), count, m_loc);
				return array->isString() ? awst::makeReinterpretCast(bytes, awst::WType::stringType(), m_loc) : bytes;
			}
			return calldataArray(array, IntCoercion::checkedIndexToUint64(out, std::move(offset), m_loc), count);
		}
		return decodeValue(type, IntCoercion::checkedIndexToUint64(out, std::move(offset), m_loc), out);
	}

private:
	/// The elements of a calldata array: one generated helper per array type,
	/// like aggregate()'s decoders.
	std::shared_ptr<awst::Expression> calldataArray(ArrayType const* array,
		std::shared_ptr<awst::Expression> start, std::shared_ptr<awst::Expression> count)
	{
		auto const* resultType = m_typeMapper.map(array);
		auto& arts = m_typeMapper.artifacts();
		auto const helperKey = (m_frame ? "abi-decode-frame-elements:" : "abi-decode-elements:") + layoutKey(array);
		auto id = outlinedHelper(arts, helperKey,
			[&] { return "__puyasol_abi_decode_" + std::to_string(arts.bufferSubroutines.size()); },
			{{"__blob", awst::WType::bytesType(), m_loc}, {"__start", awst::WType::uint64Type(), m_loc},
				{"__count", awst::WType::uint64Type(), m_loc}},
			resultType, false, m_loc, [&](awst::Block& body) {
				auto saved = std::exchange(m_blob, awst::makeVarExpression("__blob", awst::WType::bytesType(), m_loc));
				auto value = arrayElements(array, awst::makeVarExpression("__start", awst::WType::uint64Type(), m_loc), body.body,
					awst::makeVarExpression("__count", awst::WType::uint64Type(), m_loc));
				m_blob = std::move(saved);
				body.body.push_back(awst::makeReturnStatement(std::move(value), m_loc));
			}, /*_outline=*/false);
		// An array of the same layout decoded first owns the helper: the same bytes, another element type.
		auto const* helperType = arts.bufferSubroutines.at(helperKey)->returnType;
		return asResultType(awst::makeSubroutineCall(awst::SubroutineID{id}, helperType, m_loc,
			{{"__blob", m_blob}, {"__start", std::move(start)}, {"__count", std::move(count)}}), resultType);
	}

	void bounds(std::shared_ptr<awst::Expression> position,
		std::shared_ptr<awst::Expression> size, Statements& out)
	{
		// A frame read past the end fails its extract3: the same empty revert.
		if (m_frame) return;
		out.push_back(assertWithin(awst::makeUInt64BinOp(std::move(position), awst::UInt64BinaryOperator::Add,
			std::move(size), m_loc), m_blob, m_loc));
	}

	std::shared_ptr<awst::Expression> word(
		std::shared_ptr<awst::Expression> position, Statements& out, bool checked = false)
	{
		if (m_routerBody && !checked) return entryWord(m_typeMapper, std::move(position), m_loc);
		// A frame word past the end fails its extract3: the same empty revert.
		if (!checked && !m_frame) return checkedWord(m_blob, std::move(position), m_loc, out);
		auto pos = awst::makeEvalOnce(std::move(position), m_loc);
		return awst::makeExtract3(m_blob, pos, awst::makeIntegerConstant(32, m_loc), m_loc);
	}

	std::shared_ptr<awst::Expression> smallWord(
		std::shared_ptr<awst::Expression> position, Statements& out,
		char const* what, bool checked = false)
	{
		// The leaf's assert message is generic; `what` only differentiates the inline diagnostics.
		if (m_routerBody) return entryOffset(m_typeMapper, std::move(position), m_loc);
		if (m_frame) return calldataOffsetWord(m_typeMapper, m_blob, std::move(position), m_loc);
		return checkedWordToUInt64(awst::makeEvalOnce(word(std::move(position), out, checked), m_loc),
			std::string("EVM ABI ") + what + " exceeds uint64", m_loc, out);
	}

	std::shared_ptr<awst::Expression> head(
		Type const* type,
		std::shared_ptr<awst::Expression> base,
		std::shared_ptr<awst::Expression> position,
		Statements& out, bool checked = false)
	{
		type = underlyingType(type);
		if (!type->isDynamicallyEncoded())
			return decodeValue(type, std::move(position), out, checked);

		auto offset = awst::makeEvalOnce(
			smallWord(std::move(position), out, "offset", checked), m_loc);
		return decodeValue(type, awst::makeUInt64BinOp(std::move(base), awst::UInt64BinaryOperator::Add, offset, m_loc), out);
	}

	std::shared_ptr<awst::Expression> decodeValue(
		Type const* type,
		std::shared_ptr<awst::Expression> position,
		Statements& out, bool checked = false)
	{
		bool const evmAddress = !checked && (typeAs<AddressType>(type) || typeAs<ContractType>(type))
			&& m_typeMapper.profile().addressWidth() == AddressWidth::Evm160;
		if (m_routerBody && evmAddress) return entryAddress(m_typeMapper, std::move(position), m_loc);
		if (m_frame && evmAddress)
		{
			std::string const id = "__puyasol_cd_address";
			outlinedHelper(m_typeMapper.artifacts(), id, [&] { return id; },
				{{"bytes", awst::WType::bytesType(), m_loc}, {"offset", awst::WType::uint64Type(), m_loc}},
				awst::WType::accountType(), false, m_loc, [&](awst::Block& body) {
					auto value = awst::makeEvalOnce(awst::makeExtract3(awst::makeVarExpression("bytes", awst::WType::bytesType(), m_loc),
						awst::makeVarExpression("offset", awst::WType::uint64Type(), m_loc), awst::makeIntegerConstant(32, m_loc), m_loc), m_loc);
					auto account = checkedWordToAccount(std::move(value), m_loc, body.body);
					body.body.push_back(awst::makeReturnStatement(std::move(account), m_loc));
				}, /*_outline=*/false);
			return awst::makeSubroutineCall(awst::SubroutineID{id}, awst::WType::accountType(), m_loc,
				{{std::nullopt, m_blob}, {std::nullopt, std::move(position)}});
		}
		if (isWordType(type))
			return valueFromEvmWord(
				m_typeMapper, type, word(std::move(position), out, checked), m_loc, out,
				// ABI input IS a trust boundary (solc: validator_revert_t_uintN).
				PaddingPolicy::Validate);
		if (auto const* array = typeAs<ArrayType>(type))
		{
			if (array->isByteArrayOrString())
			{
				auto base = awst::makeEvalOnce(std::move(position), m_loc);
				auto count = awst::makeEvalOnce(smallWord(base, out, "length"), m_loc);
				auto dataStart = awst::makeUInt64BinOp(base, awst::UInt64BinaryOperator::Add, awst::makeIntegerConstant(32, m_loc), m_loc);
				bounds(dataStart, count, out);
				auto bytes = awst::makeExtract3(m_blob, std::move(dataStart), count, m_loc);
				if (array->isString())
					return awst::makeReinterpretCast(
						std::move(bytes), awst::WType::stringType(), m_loc);
				return bytes;
			}
			return aggregate(array, std::move(position));
		}
		if (auto const* structure = typeAs<StructType>(type))
			return aggregate(structure, std::move(position));
		throw std::logic_error("Unsupported ABI decoder leaf");
	}

	std::shared_ptr<awst::Expression> aggregate(
		Type const* type, std::shared_ptr<awst::Expression> start)
	{
		auto const* resultType = m_typeMapper.map(type);
		auto const* array = typeAs<ArrayType>(type);
		auto const* structW = wtypeAs<awst::ARC4Struct>(resultType);
		if (!array && !structW) throw std::logic_error("ABI struct has no ARC4 representation");
		auto build = [&](auto position, Statements& body) {
			return array ? arrayElements(array, std::move(position), body)
				: structFields(typeAs<StructType>(type), structW, std::move(position), body);
		};
		auto& arts = m_typeMapper.artifacts();
		if (!m_routerBody)
		{
			// One decoder per layout: same-shaped structs (names aside, e.g. Aave's
			// Supply/Withdraw/Borrow/Repay intents) share it.
			auto const helperKey = (m_frame ? "abi-decode-frame:" : "abi-decode:") + layoutKey(type);
			auto id = outlinedHelper(arts, helperKey,
				[&] { return "__puyasol_abi_decode_" + std::to_string(arts.bufferSubroutines.size()); },
				{{"__blob", awst::WType::bytesType(), m_loc}, {"__start", awst::WType::uint64Type(), m_loc}},
				resultType, false, m_loc, [&](awst::Block& body) {
					auto saved = std::exchange(m_blob, awst::makeVarExpression("__blob", awst::WType::bytesType(), m_loc));
					auto value = build(awst::makeVarExpression("__start", awst::WType::uint64Type(), m_loc), body.body);
					m_blob = std::move(saved);
					body.body.push_back(awst::makeReturnStatement(std::move(value), m_loc));
				});
			// A struct of the same layout decoded first owns the helper: the
			// encodings are the same bytes, only the struct type differs.
			auto const* helperType = arts.bufferSubroutines.at(helperKey)->returnType;
			return asResultType(awst::makeSubroutineCall(awst::SubroutineID{id}, helperType, m_loc, {
				{"__blob", m_blob},
				{"__start", std::move(start)}}), resultType);
		}
		// As above: the first struct of this layout owns the helper.
		auto const helper = contractHelper(arts, "evm-abi:" + layoutKey(type),
			[] { return awst::NameGen::name("__evm_dec_", "EvmAbiDecode.method"); },
			{{"__start", awst::WType::uint64Type(), m_loc}}, resultType, m_loc, [&](awst::Block& body) {
				auto value = build(awst::makeVarExpression("__start", awst::WType::uint64Type(), m_loc), body.body);
				body.body.push_back(awst::makeReturnStatement(std::move(value), m_loc));
			});
		return asResultType(awst::makeSubroutineCall(awst::InstanceMethodTarget{helper.name},
			helper.returnType, m_loc, {{"__start", std::move(start)}}), resultType);
	}

	/// A shared layout helper's result, recast to this caller's type.
	std::shared_ptr<awst::Expression> asResultType(std::shared_ptr<awst::Expression> call, awst::WType const* resultType)
	{
		if (awst::structurallyEquivalent(call->wtype, resultType)) return call;
		return awst::makeReinterpretCast(awst::makeReinterpretCast(std::move(call),
			awst::WType::bytesType(), m_loc), resultType, m_loc);
	}

	std::shared_ptr<awst::Expression> arrayElements(
		ArrayType const* array, std::shared_ptr<awst::Expression> start, Statements& out,
		std::shared_ptr<awst::Expression> suppliedLength = nullptr)
	{
		auto const* arrayW = m_typeMapper.map(array);
		auto const* elemType = array->baseType();
		bool const dynamic = array->isDynamicallySized();
		auto base = awst::makeEvalOnce(std::move(start), m_loc);
		auto count = awst::makeEvalOnce(suppliedLength ? suppliedLength : dynamic ? smallWord(base, out, "array length")
			: awst::makeIntegerConstant(static_cast<uint64_t>(array->length()), m_loc), m_loc);
		auto elementsBase = awst::makeEvalOnce(dynamic && !suppliedLength ? awst::makeUInt64BinOp(base, awst::UInt64BinaryOperator::Add, awst::makeIntegerConstant(32, m_loc), m_loc) : base, m_loc);
		auto bodySize = awst::makeUInt64BinOp(count, awst::UInt64BinaryOperator::Mult,
			awst::makeIntegerConstant(elemType->calldataHeadSize(), m_loc), m_loc);
		// solc validates the complete head before decoding any elements.
		bounds(elementsBase, bodySize, out);
		// Every element head lies in the body just checked.
		bool const checkedWord = isWordType(elemType) || elemType->isDynamicallyEncoded();
		if (isByteIdenticalEvmWord(elemType))
		{
			auto bytes = awst::makeExtract3(m_blob, elementsBase, std::move(bodySize), m_loc);
			if (dynamic) bytes = awst::makeConcat(awst::makeUInt16Bytes(count, m_loc), std::move(bytes), m_loc);
			return awst::makeReinterpretCast(std::move(bytes), arrayW, m_loc);
		}

		return buildArc4Array(m_typeMapper, array, count, elementsBase, elemType->calldataHeadSize(),
			[&](auto data, auto position, Statements& body) {
				return head(elemType, std::move(data), std::move(position), body, checkedWord);
			}, m_loc, out);
	}

	std::shared_ptr<awst::Expression> structFields(
		StructType const* structure,
		awst::ARC4Struct const* structW,
		std::shared_ptr<awst::Expression> start,
		Statements& out)
	{
		auto const& members = structure->structDefinition().members();
		std::vector<Type const*> types;
		for (auto const& member: members) types.push_back(member->type());
		auto fields = heads(types, awst::makeEvalOnce(std::move(start), m_loc), out);
		auto result = awst::makeNewStruct(structW, m_loc);
		for (size_t i = 0; i < members.size(); ++i)
			result->values[members[i]->name()] = valueToArc4(types[i],
				std::move(fields[i]), awst::structFieldType(structW, members[i]->name()), m_loc);
		return result;
	}

	TypeMapper& m_typeMapper;
	bool const m_routerBody;
	bool const m_frame;
	std::shared_ptr<awst::Expression> m_blob;
	awst::SourceLocation const& m_loc;
};
}

std::shared_ptr<awst::Expression> decodeEvmAbi(
	TypeMapper& typeMapper, std::shared_ptr<awst::Expression> blob,
	std::vector<Type const*> const& components, awst::WType const* target,
	awst::SourceLocation const& loc, Statements& out)
{
	if (!target) throw std::logic_error("ABI decode has no target type");
	if (!canRoundTripEvmAbi(components))
	{
		Logger::instance().error("type is not representable in canonical Solidity ABI decoding", loc);
		return awst::makeBytesConstant({}, loc);
	}
	return Decoder(typeMapper, std::move(blob), loc).tuple(components, target, out);
}

std::shared_ptr<awst::Expression> readCalldataValue(
	TypeMapper& mapper, std::shared_ptr<awst::Expression> blob, Type const* type,
	std::shared_ptr<awst::Expression> offset, std::shared_ptr<awst::Expression> length,
	awst::SourceLocation const& loc, Statements& out)
{
	// uint64 (narrow) coordinates: the entry and tail checks proved the extent.
	auto const source = offset->wtype == awst::WType::uint64Type() ? Source::Frame : Source::Blob;
	return Decoder(mapper, std::move(blob), loc, source).calldataValue(type, std::move(offset), std::move(length), out);
}

std::shared_ptr<awst::Expression> decodeEvmCalldata(
	TypeMapper& typeMapper, std::vector<Type const*> const& components,
	awst::WType const* target, awst::SourceLocation const& loc, Statements& out, std::set<size_t> const& skip)
{
	if (!target || !canRoundTripEvmAbi(components))
		throw std::logic_error("Unsupported EVM router decode");
	return Decoder(typeMapper, awst::makeAppArg(1, loc), loc, Source::Router).tuple(components, target, out, skip);
}

namespace
{
/// One router helper method per contract (created on first use, like the
/// aggregate decoders): `name(__pos, __size)` over ApplicationArgs[1].
std::string entryHelper(TypeMapper& types, std::string const& name, awst::WType const* returnType,
	awst::SourceLocation const& loc, std::function<std::shared_ptr<awst::Expression>(std::shared_ptr<awst::Expression>,
		std::shared_ptr<awst::Expression>, Statements&)> const& build)
{
	return contractHelper(types.artifacts(), "evm-entry:" + name, [&] { return name; },
		{{"__pos", awst::WType::uint64Type(), loc}, {"__size", awst::WType::uint64Type(), loc}}, returnType, loc,
		[&](awst::Block& body) {
			auto value = build(awst::makeVarExpression("__pos", awst::WType::uint64Type(), loc),
				awst::makeVarExpression("__size", awst::WType::uint64Type(), loc), body.body);
			body.body.push_back(awst::makeReturnStatement(std::move(value), loc));
		}).name;
}
}

std::pair<std::shared_ptr<awst::Expression>, std::shared_ptr<awst::Expression>> evmCalldataEntry(
	TypeMapper& types, Type const* type, uint64_t position, awst::SourceLocation const& loc)
{
	auto u64 = [&](uint64_t value) { return awst::makeIntegerConstant(value, loc); };
	// A statically encoded parameter lies in the head: only the head-size check applies.
	if (!type->isDynamicallyEncoded()) return {u64(4 + position), nullptr};
	auto offsetAt = [&](std::shared_ptr<awst::Expression> at) { return entryOffset(types, std::move(at), loc); };
	auto fits = [&](auto end) { return assertWithin(std::move(end), awst::makeAppArg(1, loc), loc); };
	auto const* array = typeAs<ArrayType>(type);
	if (array && array->isDynamicallySized())
	{
		// solc abi_decode_t_array/bytes_calldata: offset and length fit 64 bits,
		// `data + length * stride <= end` (no padding required).
		static awst::WTuple const pair({awst::WType::uint64Type(), awst::WType::uint64Type()});
		auto id = entryHelper(types, "__evm_cdarr", &pair, loc, [&](auto at, auto stride, Statements& body) {
			auto offset = awst::makePinned(body, "__off_", "EvmAbiDecode.entry", offsetAt(std::move(at)), loc);
			auto length = awst::makePinned(body, "__len_", "EvmAbiDecode.entry", offsetAt(offset), loc);
			auto data = awst::makeEvalOnce(
				awst::makeUInt64BinOp(offset, awst::UInt64BinaryOperator::Add, u64(32), loc), loc);
			body.push_back(fits(awst::makeUInt64BinOp(data, awst::UInt64BinaryOperator::Add,
				awst::makeUInt64BinOp(length, awst::UInt64BinaryOperator::Mult, std::move(stride), loc), loc)));
			auto result = awst::makeTupleExpression(&pair, loc);
			result->items = {awst::makeUInt64BinOp(data, awst::UInt64BinaryOperator::Add, u64(4), loc), length};
			return result;
		});
		auto call = awst::makeEvalOnce(awst::makeSubroutineCall(awst::InstanceMethodTarget{id}, &pair, loc,
			{{std::nullopt, u64(position)}, {std::nullopt, u64(array->calldataStride())}}), loc);
		return {awst::makeTupleItem(call, 0, awst::WType::uint64Type(), loc), awst::makeTupleItem(call, 1, awst::WType::uint64Type(), loc)};
	}
	// solc abi_decode for a dynamic struct / T[k] calldata: offset fits 64 bits,
	// its tail head lies within the data.
	auto id = entryHelper(types, "__evm_cdtail", awst::WType::uint64Type(), loc, [&](auto at, auto size, Statements& body) {
		auto offset = awst::makePinned(body, "__off_", "EvmAbiDecode.entry", offsetAt(std::move(at)), loc);
		body.push_back(fits(awst::makeUInt64BinOp(offset, awst::UInt64BinaryOperator::Add, std::move(size), loc)));
		return awst::makeUInt64BinOp(offset, awst::UInt64BinaryOperator::Add, u64(4), loc);
	});
	return {awst::makeSubroutineCall(awst::InstanceMethodTarget{id}, awst::WType::uint64Type(), loc,
		{{std::nullopt, u64(position)}, {std::nullopt, u64(type->calldataEncodedTailSize())}}), nullptr};
}

} // namespace puyasol::builder
