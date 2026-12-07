#include "builder/abi/EvmValueCodec.h"
#include "builder/types/ApplicationTarget.h"

#include "Logger.h"
#include "awst/NameGen.h"
#include "builder/types/Arc4Defaults.h"
#include "builder/types/FunctionPointerKind.h"
#include "builder/types/TypeCoercion.h"
#include "builder/types/TypeMapper.h"
#include "builder/avm/BuildArtifacts.h"
#include "builder/solc/SolcFacts.h"
#include "builder/solc/SolcTypes.h"

#include <libsolidity/ast/AST.h>
#include <libsolidity/ast/Types.h>
#include <libsolutil/Numeric.h>

#include <stdexcept>

namespace puyasol::builder
{
using namespace solidity::frontend;

Type const* underlyingType(Type const* type)
{
	while (auto const* udvt = typeAs<UserDefinedValueType>(type))
		type = &udvt->underlyingType();
	return type;
}

std::string layoutKey(Type const* type, std::set<int64_t> visiting)
{
	type = underlyingType(type);
	if (auto const* array = typeAs<ArrayType>(type); array && array->isByteArrayOrString())
		return "bytes";
	if (auto const* enumeration = typeAs<EnumType>(type))
		return "enum:" + std::to_string(enumeration->numberOfMembers());
	if (typeAs<AddressType>(type) || typeAs<ContractType>(type)) return "address";
	if (auto const* function = typeAs<FunctionType>(type))
		return "function:" + std::to_string(static_cast<int>(function->kind()));
	if (auto const* array = typeAs<ArrayType>(type))
		return "array:" + (array->isDynamicallySized() ? std::string("dynamic") : array->length().str())
			+ "(" + layoutKey(array->baseType(), std::move(visiting)) + ")";
	if (auto const* structure = typeAs<StructType>(type))
	{
		if (!visiting.insert(structure->structDefinition().id()).second) return type->identifier();
		std::string key = "struct(";
		for (auto const& member: structure->members(nullptr)) key += layoutKey(member.type, visiting) + ";";
		return key + ")";
	}
	return type->identifier();
}

namespace
{
/// Internal function pointers are uint64 dispatch IDs; in memory they occupy a
/// word like any other uint64 scalar.
bool isInternalFunctionPointer(FunctionType const* function)
{
	return function && function->kind() == FunctionType::Kind::Internal;
}
}

bool isWordType(Type const* type)
{
	type = underlyingType(type);
	return typeAs<IntegerType>(type)
		|| typeAs<BoolType>(type)
		|| typeAs<AddressType>(type)
		|| typeAs<ContractType>(type)
		|| typeAs<EnumType>(type)
		|| typeAs<FixedBytesType>(type)
		|| isExternalFunctionPointer(typeAs<FunctionType>(type))
		|| isInternalFunctionPointer(typeAs<FunctionType>(type));
}

bool isByteIdenticalEvmWord(Type const* type)
{
	type = underlyingType(type);
	return (typeAs<IntegerType>(type) || typeAs<FixedBytesType>(type))
		&& type->calldataEncodedSize(false) == 32;
}

bool lazyCalldataObservable(Type const* type, bool nested)
{
	type = underlyingType(type);
	if (nested && type->isDynamicallyEncoded()) return true;
	if (auto const* array = typeAs<ArrayType>(type))
		return !array->isByteArrayOrString() && lazyCalldataObservable(array->baseType(), true);
	if (auto const* structure = typeAs<StructType>(type))
	{
		for (auto const& member: structure->structDefinition().members())
			if (lazyCalldataObservable(member->type(), true)) return true;
		return false;
	}
	return isWordType(type) && !isByteIdenticalEvmWord(type);
}

namespace
{
std::shared_ptr<awst::Expression> rawBytes(
	std::shared_ptr<awst::Expression> value,
	awst::SourceLocation const& loc)
{
	if (value->wtype == awst::WType::bytesType())
		return value;
	if (value->wtype == awst::WType::uint64Type())
		return awst::makeItob(std::move(value), loc);
	return awst::makeAsBytes(std::move(value), loc);
}

std::shared_ptr<awst::Expression> boolWord(
	std::shared_ptr<awst::Expression> value,
	awst::SourceLocation const& loc)
{
	auto oneOrZero = awst::makeConditional(
		std::move(value), awst::makeOne(loc), awst::makeZero(loc),
		awst::WType::uint64Type(), loc);
	return awst::makeUInt64Word(std::move(oneOrZero), loc);
}

void assertZeroBytes(
	std::shared_ptr<awst::Expression> bytes,
	int count,
	awst::SourceLocation const& loc,
	std::vector<std::shared_ptr<awst::Statement>>& out,
	std::string message)
{
	if (count <= 0)
		return;
	out.push_back(awst::makeAssertStatement(awst::makeBytesComparison(std::move(bytes),
				awst::EqualityComparison::Eq, awst::makeBzero(count, loc), loc), loc, std::move(message)));
}

void assertIntegerPadding(
	std::shared_ptr<awst::Expression> value,
	SolIntType const& integer,
	awst::SourceLocation const& loc,
	std::vector<std::shared_ptr<awst::Statement>>& out)
{
	int const width = static_cast<int>(integer.bits / 8);
	int const prefixLength = 32 - width;
	if (prefixLength == 0)
		return;
	if (!integer.isSigned)
	{
		out.push_back(awst::makeAssertStatement(awst::makeWordHighZero(std::move(value), prefixLength, loc), loc,
			"invalid EVM ABI unsigned integer padding"));
		return;
	}
	auto prefix = awst::makeExtract(value, 0, prefixLength, loc);
	auto expected = awst::makeSignFill(value, static_cast<uint64_t>(prefixLength),
		static_cast<uint64_t>(prefixLength), loc);
	out.push_back(awst::makeAssertStatement(awst::makeBytesComparison(std::move(prefix),
				awst::EqualityComparison::Eq, std::move(expected), loc), loc, "invalid EVM ABI signed integer padding"));
}

/// The word of an integer constant: its low `bits`, sign-extended when signed.
std::shared_ptr<awst::Expression> constantWord(awst::Expression const& value, unsigned bits, bool isSigned,
	awst::SourceLocation const& loc)
{
	auto const* constant = dynamic_cast<awst::IntegerConstant const*>(&value);
	if (!constant || constant->value.empty() || constant->value.find_first_not_of("0123456789") != std::string::npos)
		return nullptr;
	solidity::bigint word = solidity::bigint(constant->value) & ((solidity::bigint(1) << bits) - 1);
	if (isSigned && bits < 256 && boost::multiprecision::bit_test(word, bits - 1))
		word += (solidity::bigint(1) << 256) - (solidity::bigint(1) << bits);
	return awst::makeBytesConstant(solidity::toBigEndian(solidity::u256(word)), loc);
}

/// Width-agnostic two's-complement sign extension to an EVM word.
std::shared_ptr<awst::Expression> signExtendToWord(
	std::shared_ptr<awst::Expression> bytes,
	awst::SourceLocation const& loc)
{
	auto once = awst::makeEvalOnce(std::move(bytes), loc);
	auto fill = awst::makeSignFill(once, 0, 32, loc);
	auto start = awst::makeUInt64BinOp(
		awst::makeIntegerConstant(uint64_t{32}, loc),
		awst::UInt64BinaryOperator::Sub, awst::makeLen(once, loc), loc);
	return awst::makeReplace3(std::move(fill), std::move(start), once, loc);
}
}

std::shared_ptr<awst::Expression> checkedWordToAccount(std::shared_ptr<awst::Expression> word,
	awst::SourceLocation const& loc, std::vector<std::shared_ptr<awst::Statement>>& out)
{
	out.push_back(awst::makeAssertStatement(awst::makeWordHighZero(word, 12, loc), loc,
		"invalid EVM ABI address padding"));
	return awst::makeAsAccount(std::move(word), loc);
}

std::shared_ptr<awst::Expression> checkedWordToUInt64(std::shared_ptr<awst::Expression> word, std::string message,
	awst::SourceLocation const& loc, std::vector<std::shared_ptr<awst::Statement>>& out)
{
	out.push_back(awst::makeAssertStatement(awst::makeWordFitsUInt64(word, loc), loc, std::move(message)));
	return awst::makeWord32ToUInt64(std::move(word), loc);
}

std::shared_ptr<awst::Expression> valueFromEvmWord(
	TypeMapper& typeMapper,
	Type const* solType,
	std::shared_ptr<awst::Expression> word,
	awst::SourceLocation const& loc,
	std::vector<std::shared_ptr<awst::Statement>>& out,
	PaddingPolicy padding,
	AddressWord addresses)
{
	auto const* type = underlyingType(solType);
	auto const integer = SolIntType::fromSolOrEnum(type);
	bool const validatePadding = padding == PaddingPolicy::Validate;
	// Account words hold a route selector where ABI words have padding.
	if (validatePadding && addresses == AddressWord::Account)
		throw std::logic_error("account-width memory words are cleaned, not validated");
	// solc's cleanup_t_enum is itself a validator; there is no enum mask for memory reads.
	auto const* enumeration = typeAs<EnumType>(type);
	unsigned const enumMembers = enumeration ? enumeration->numberOfMembers() : 0;
	auto const* native = typeMapper.map(solType);

	if (integer && !enumMembers)
	{
		word = awst::makeEvalOnce(std::move(word), loc);
		if (validatePadding)
			assertIntegerPadding(word, *integer, loc, out);
		else
		{
			// solc's cleanup_t_uintN / signextend: keep the declared width and
			// rebuild the word from it, discarding whatever sat above.
			int const width = static_cast<int>(integer->bits / 8);
			if (width < 32)
			{
				auto low = awst::makeExtract(std::move(word), 32 - width, width, loc);
				word = integer->isSigned
					? signExtendToWord(std::move(low), loc)
					: awst::makeLeftPadToN(std::move(low), 32, loc);
			}
		}
		if (integer->bits <= 64)
			return awst::makeWord32ToUInt64(std::move(word), loc);
		return awst::makeAsBiguint(std::move(word), loc);
	}
	if (typeAs<BoolType>(type))
	{
		auto fullWord = awst::makeEvalOnce(std::move(word), loc);
		// solc's cleanup_t_bool is iszero(iszero(v)) -- any non-zero word is
		// true. Only the decoder insists on a canonical 0/1.
		if (validatePadding)
		{
			auto fullValue = awst::makeAsBiguint(fullWord, loc);
			out.push_back(awst::makeAssertStatement(awst::makeNumericCompare(std::move(fullValue),
						awst::NumericComparison::Lte,
						awst::makeIntegerConstant("1", loc,
							awst::WType::biguintType()), loc), loc, "invalid EVM ABI bool"));
		}
		auto value = awst::makeAsBiguint(fullWord, loc);
		return awst::makeNumericCompare(
			value, awst::NumericComparison::Ne,
			awst::makeZero(loc, awst::WType::biguintType()), loc);
	}
	if (auto const* fixed = typeAs<FixedBytesType>(type))
	{
		int const n = static_cast<int>(fixed->numBytes());
		word = awst::makeEvalOnce(std::move(word), loc);
		// The extract below already truncates, which IS solc's cleanup for
		// bytesN. A `bytes memory` element read carries the following array
		// bytes in the same word, so validating here rejects normal programs.
		if (validatePadding)
			assertZeroBytes(awst::makeExtract(word, n, 32 - n, loc),
				32 - n, loc, out, "invalid EVM ABI fixed-bytes padding");
		auto result = awst::makeExtract(std::move(word), 0, n, loc);
		result->wtype = native;
		return result;
	}
	if (typeAs<AddressType>(type)
		|| typeAs<ContractType>(type))
	{
		if (typeMapper.profile().addressWidth() == AddressWidth::Account)
			return awst::makeAsAccount(std::move(word), loc);
		if (validatePadding)
		{
			// One outlined check per program: every validated address word
			// repeats it (struct fields, calldata references, arguments).
			auto id = outlinedHelper(typeMapper.artifacts(), "evm:address_word", [] { return std::string("__evm_addrw"); },
				{{"word", awst::WType::bytesType(), loc}}, awst::WType::accountType(), false, loc, [&](awst::Block& body) {
					auto account = checkedWordToAccount(awst::makeVarExpression("word", awst::WType::bytesType(), loc),
						loc, body.body);
					body.body.push_back(awst::makeReturnStatement(std::move(account), loc));
				});
			return awst::makeSubroutineCall(awst::SubroutineID{id}, awst::WType::accountType(), loc,
				{{std::nullopt, std::move(word)}});
		}
		// solc masks to 160 bits; keep the account 32 bytes wide by
		// re-zeroing the top 12 rather than trusting them.
		auto value = awst::makeConcat(awst::makeBzero(12, loc), awst::makeExtract(word, 12, 20, loc), loc);
		return awst::makeAsAccount(std::move(value), loc);
	}
	if (isInternalFunctionPointer(typeAs<FunctionType>(type)))
	{
		auto fullWord = awst::makeEvalOnce(std::move(word), loc);
		if (validatePadding)
		{
			out.push_back(awst::makeAssertStatement(awst::makeWordFitsUInt64(fullWord, loc), loc,
				"internal function pointer word exceeds uint64"));
			return awst::makeWord32ToUInt64(fullWord, loc);
		}
		// solc's pointer is the word, which only a call checks: Panic(0x51) for a word that names no function. A
		// word past uint64 names none and becomes 2^64-1, which no function has either.
		std::shared_ptr<awst::Expression> none = awst::makeIntegerConstant("18446744073709551615", loc,
			awst::WType::uint64Type());
		std::shared_ptr<awst::Expression> id = awst::makeWord32ToUInt64(fullWord, loc);
		return awst::makeIntrinsicCall("select", awst::WType::uint64Type(), loc, {},
			{std::move(none), std::move(id), awst::makeWordFitsUInt64(fullWord, loc)});
	}
	if (auto const* function = typeAs<FunctionType>(type);
		isExternalFunctionPointer(function))
	{
		// The pointer's route selector: an ABI word has only solc's selector, which is the route only under
		// --evm-selectors (a memory word keeps the route selector beside it), as for encoding.
		if (addresses != AddressWord::Account && !typeMapper.profile().evmSelectors)
			Logger::instance().error(
				"canonical ABI decoding of an opaque external-function pointer requires --evm-selectors", loc);
		auto value = awst::makeEvalOnce(std::move(word), loc);
		if (validatePadding)
			assertZeroBytes(awst::makeExtract(value, 24, 8, loc),
				8, loc, out, "invalid EVM ABI external-function padding");
		// solc's word is address[20] ++ selector[4] ++ padding[8]. Validate
		// the entire address before the native pointer discards any bytes.
		auto appId = awst::makeItob(ApplicationTarget::pointerId(typeMapper.profile(),
			awst::makeLeftPad(awst::makeExtract(value, 0, 20, loc), 12, loc), loc), loc);
		auto selector = awst::makeEvalOnce(
			awst::makeExtract(value, 20, 4, loc), loc);
		auto pointer = awst::makeConcat(
			std::move(appId), selector, loc);
		// A memory word keeps the route selector after the Solidity one.
		if (typeMapper.profile().evmSelectors)
			pointer = awst::makeConcat(std::move(pointer), addresses == AddressWord::Account
				? awst::makeExtract(value, 24, 4, loc) : selector, loc);
		return awst::makeReinterpretCast(std::move(pointer), native, loc);
	}
	if (enumMembers)
	{
		auto fullWord = awst::makeEvalOnce(std::move(word), loc);
		out.push_back(awst::makeAssertStatement(awst::makeWordFitsUInt64(fullWord, loc), loc,
			"invalid EVM ABI enum padding"));
		auto value = awst::makeEvalOnce(
			awst::makeWord32ToUInt64(fullWord, loc), loc);
		out.push_back(awst::makeExpressionStatement(
			awst::makeAssert(awst::makeNumericCompare(value, awst::NumericComparison::Lt,
				awst::makeIntegerConstant(enumMembers, loc, value->wtype), loc), loc, TypeCoercion::enumOutOfRange), loc));
		return TypeCoercion::coerceScalar(std::move(value), native, loc);
	}
	return awst::makeReinterpretCast(std::move(word), native, loc);
}

std::shared_ptr<awst::Expression> valueFromArc4(
	TypeMapper& typeMapper,
	Type const* solType,
	std::shared_ptr<awst::Expression> value,
	awst::SourceLocation const& loc)
{
	auto const* type = underlyingType(solType);
	auto const* native = typeMapper.map(solType);
	if (awst::structurallyEquivalent(value->wtype, native))
	{
		// A decode built by the lvalue path (an ARC4 element read as uint64)
		// still needs the signed carrier's canonical form.
		if (auto const* decode = dynamic_cast<awst::ARC4Decode const*>(value.get());
			decode && native == awst::WType::uint64Type() && wtypeAs<awst::ARC4UIntN>(decode->value->wtype))
			if (auto const* integer = typeAs<IntegerType>(type); integer && integer->isSigned() && integer->numBits() < 64)
				return IntCoercion::signExtendToUint64(std::move(value), integer->numBits(), loc);
		return value;
	}
	// Public ARC4 wrappers widen signed returns to a uint256 carrier, while the
	// function body and canonical EVM codec use the declared native tier. This
	// is a representation conversion (low-word extraction / promotion), not an
	// ARC4 byte decode. Keep it generic for both numeric tiers so every aggregate
	// element follows the same recursive path.
	if (awst::isNumericWType(value->wtype) && awst::isNumericWType(native))
		return TypeCoercion::coerceForAssignment(
			std::move(value), native, loc);
	// ARC4 public signed returns use arc4.uint256 regardless of the declared
	// signed width. Decode that carrier as a biguint first, then lower it to the
	// declared native numeric tier by preserving the low two's-complement bits.
	// This rule is width-generic and is applied at every recursive leaf.
	if (auto const* integer = typeAs<IntegerType>(type);
		integer && integer->isSigned())
		if (auto const* carrier = wtypeAs<awst::ARC4UIntN>(value->wtype);
			carrier && carrier->n() == 256)
		{
			auto decoded = awst::makeARC4Decode(
				std::move(value), awst::WType::biguintType(), loc);
			return TypeCoercion::coerceForAssignment(
				std::move(decoded), native, loc);
		}

	if (auto const* array = typeAs<ArrayType>(type);
		array && array->isByteArrayOrString())
		// Preserve the typed view: a bytes field can be the receiver of a
		// later element write, which must recover its underlying place.
		return awst::makeARC4Decode(std::move(value), native, loc);

	// Arrays and structs are already represented by their ARC4 aggregate type.
	if (typeAs<ArrayType>(type) || typeAs<StructType>(type))
		return value;
	auto decoded = awst::makeARC4Decode(std::move(value), native, loc);
	// ARC4 integers carry only their declared bits. Reads must recover the
	// native signed carrier, including fields/elements wrapped in a UDVT.
	if (auto const* integer = typeAs<IntegerType>(type);
		integer && integer->isSigned())
	{
		if (integer->numBits() < 64)
			return IntCoercion::signExtendToUint64(std::move(decoded), integer->numBits(), loc);
		return IntCoercion::signExtendSignedElement(std::move(decoded), type, loc);
	}
	return decoded;
}

std::shared_ptr<awst::Expression> valueToArc4(
	Type const* solType,
	std::shared_ptr<awst::Expression> value,
	awst::WType const* arc4Type,
	awst::SourceLocation const& loc)
{
	if (!arc4Type || value->wtype == arc4Type)
		return value;
	if (awst::isNumericWType(value->wtype) && awst::isNumericWType(arc4Type))
		return TypeCoercion::coerceScalar(std::move(value), arc4Type, loc);
	auto const* type = underlyingType(solType);
	if (auto const* array = typeAs<ArrayType>(type);
		array && array->isByteArrayOrString())
	{
		return awst::makeArc4DynamicBytes(rawBytes(std::move(value), loc), arc4Type, loc);
	}
	return awst::makeARC4Encode(std::move(value), arc4Type, loc);
}

std::shared_ptr<awst::Expression> valueToEvmWord(
	TypeMapper& typeMapper,
	Type const* solType,
	std::shared_ptr<awst::Expression> value,
	awst::SourceLocation const& loc,
	AddressWord addresses)
{
	auto const* type = underlyingType(solType);
	value = valueFromArc4(typeMapper, solType, std::move(value), loc);
	value = TypeCoercion::checkedEnum(std::move(value), type, loc);

	if (typeAs<BoolType>(type))
		return boolWord(std::move(value), loc);
	if (auto const* fixed = typeAs<FixedBytesType>(type))
		return awst::makeRightPad(rawBytes(std::move(value), loc),
			32 - static_cast<int>(fixed->numBytes()), loc);
	if (typeAs<AddressType>(type)
		|| typeAs<ContractType>(type))
	{
		if (typeMapper.profile().addressWidth() == AddressWidth::Account)
			return rawBytes(std::move(value), loc);
		return awst::makeLeftPadToN(
			awst::makeExtractLastN(rawBytes(std::move(value), loc), 20, loc),
			32, loc);
	}
	if (isInternalFunctionPointer(typeAs<FunctionType>(type)))
		return awst::makeUInt64Word(std::move(value), loc);
	if (auto const* function = typeAs<FunctionType>(type);
		isExternalFunctionPointer(function))
	{
		// A memory word is lossless: address[20] ++ the pointer's selector(s),
		// so the route selector survives after --evm-selectors' Solidity one.
		bool const memory = addresses == AddressWord::Account;
		if (!memory && !typeMapper.profile().evmSelectors)
			Logger::instance().error(
				"canonical ABI encoding of an opaque external-function pointer "
				"requires --evm-selectors", loc);
		int const selectors = memory ? static_cast<int>(externalFunctionPointerWidth(typeMapper.profile())) - 8 : 4;
		auto pointer = awst::makeEvalOnce(rawBytes(std::move(value), loc), loc);
		auto address = awst::makeLeftPadToN(
			awst::makeExtract(pointer, 0, 8, loc), 20, loc);
		auto selector = awst::makeExtract(pointer, 8, selectors, loc);
		return awst::makeConcat(
			awst::makeConcat(std::move(address), std::move(selector), loc),
			awst::makeBzero(12 - selectors, loc), loc);
	}

	if (auto const* integer = typeAs<IntegerType>(type))
		if (auto word = constantWord(*value, integer->numBits(), integer->isSigned(), loc)) return word;
	auto bytes = rawBytes(std::move(value), loc);
	if (auto const* integer = typeAs<IntegerType>(type))
	{
		// Narrower carriers can hold dirty assembly bits: solc's declared
		// width owns ABI cleanup. A 256-bit typed word is at most 32 bytes.
		int width = static_cast<int>(integer->numBits() / 8);
		bytes = width == 32 ? awst::makeFittingWord32(std::move(bytes), loc)
			: awst::makeLeftPadToN(std::move(bytes), width, loc);
		if (integer->isSigned()) return signExtendToWord(std::move(bytes), loc);
	}
	return awst::makeLeftPadToN(std::move(bytes), 32, loc);
}

bool canRoundTripEvmAbi(std::vector<Type const*> const& types)
{
	return std::ranges::all_of(types, SolcFacts::hasAbiForm);
}

std::shared_ptr<awst::Expression> buildArc4Array(TypeMapper& types, ArrayType const* array,
	std::shared_ptr<awst::Expression> count, std::shared_ptr<awst::Expression> base, uint64_t stride,
	ArrayElementReader const& element, awst::SourceLocation const& loc, std::vector<std::shared_ptr<awst::Statement>>& out)
{
	auto const* arrayW = types.map(array);
	auto const* elemW = awst::arrayElementType(arrayW);
	auto const* elemType = array->baseType();
	bool const dynamic = array->isDynamicallySized();
	auto constant = [&](uint64_t value) { return awst::makeIntegerConstant(value, loc); };
	// Measured loop setup outweighs the saving for one/two fixed elements.
	if (!dynamic && array->length() <= 2)
	{
		auto result = awst::makeNewArray(arrayW, loc);
		for (uint64_t i = 0; i < static_cast<uint64_t>(array->length()); ++i)
		{
			auto value = element(base,
				awst::makeUInt64BinOp(base, awst::UInt64BinaryOperator::Add, constant(i * stride), loc), out);
			if (!value) return nullptr;
			result->values.push_back(valueToArc4(elemType, std::move(value), elemW, loc));
		}
		return result;
	}

	// Fixed ARC4 element layouts can be allocated once and filled by index.
	// ARC4's indexed setter owns bool packing. Only dynamic tails need the
	// growing accumulator's rebasing; its fixed-array body omits the count.
	auto const size = computeEncodedElementSize(elemW);
	auto const width = size.fixedBytes();
	bool const preallocate = width.has_value() || size.kind == EncodedSize::Kind::Packed;
	auto const* accumulator = preallocate || dynamic ? arrayW : types.createType<awst::ARC4DynamicArray>(elemW);
	std::shared_ptr<awst::Expression> initial = awst::makeNewArray(accumulator, loc);
	if (preallocate)
	{
		auto bytes = awst::makeBzero(width
			? awst::makeUInt64BinOp(count, awst::UInt64BinaryOperator::Mult, constant(*width), loc)
			: awst::makeUInt64BinOp(awst::makeUInt64BinOp(count, awst::UInt64BinaryOperator::Add, constant(7), loc),
				awst::UInt64BinaryOperator::FloorDiv, constant(8), loc), loc);
		if (dynamic) bytes = awst::makeConcat(awst::makeUInt16Bytes(count, loc), std::move(bytes), loc);
		initial = awst::makeReinterpretCast(std::move(bytes), accumulator, loc);
	}
	auto suffix = std::to_string(awst::NameGen::next("codec.arc4Array"));
	auto arr = awst::makeVarExpression(awst::generatedName("__arc4_arr_") + suffix, accumulator, loc);
	auto index = awst::makeVarExpression(awst::generatedName("__arc4_i_") + suffix, awst::WType::uint64Type(), loc);
	auto n = awst::makeVarExpression(awst::generatedName("__arc4_n_") + suffix, awst::WType::uint64Type(), loc);
	auto data = awst::makeVarExpression(awst::generatedName("__arc4_base_") + suffix, awst::WType::uint64Type(), loc);
	out.push_back(awst::makeAssignmentStatement(arr, std::move(initial), loc));
	out.push_back(awst::makeAssignmentStatement(n, count, loc));
	out.push_back(awst::makeAssignmentStatement(data, base, loc));
	out.push_back(awst::makeAssignmentStatement(index, constant(0), loc));
	auto body = awst::makeBlock(loc);
	auto value = element(data, awst::makeUInt64BinOp(data, awst::UInt64BinaryOperator::Add,
		awst::makeUInt64BinOp(index, awst::UInt64BinaryOperator::Mult, constant(stride), loc), loc), body->body);
	if (!value) return nullptr;
	value = valueToArc4(elemType, std::move(value), elemW, loc);
	if (preallocate)
		body->body.push_back(awst::makeAssignmentStatement(
			awst::makeIndexExpression(arr, index, elemW, loc), std::move(value), loc));
	else
		body->body.push_back(awst::makeExpressionStatement(
			awst::makeArrayPushOne(arr, std::move(value), accumulator, loc), loc));
	out.push_back(awst::makeCountedWhile(index, n, std::move(body), loc));
	if (preallocate || dynamic) return arr;
	auto bytes = awst::makeAsBytes(arr, loc);
	return awst::makeReinterpretCast(awst::makeExtract3(bytes, constant(2),
		awst::makeUInt64BinOp(awst::makeLen(bytes, loc), awst::UInt64BinaryOperator::Sub, constant(2), loc), loc),
		arrayW, loc);
}

std::shared_ptr<awst::Expression> convertAssemblyWords(TypeMapper& typeMapper,
	std::vector<Type const*> const& types, std::vector<bool> const& from, std::vector<bool> const& to,
	std::shared_ptr<awst::Expression> value, awst::SourceLocation const& loc,
	std::vector<std::shared_ptr<awst::Statement>>& out)
{
	auto const word = [](std::vector<bool> const& words, size_t i) { return i < words.size() && words[i]; };
	auto const convert = [&](std::shared_ptr<awst::Expression> item, size_t i) -> std::shared_ptr<awst::Expression> {
		if (word(from, i) == word(to, i)) return item;
		if (word(from, i))
			return valueFromEvmWord(typeMapper, types[i], awst::makeFittingWord32(std::move(item), loc), loc, out,
				PaddingPolicy::Clean);
		return awst::makeAsBiguint(valueToEvmWord(typeMapper, types[i], std::move(item), loc), loc);
	};
	bool changes = false;
	for (size_t i = 0; i < types.size(); ++i) changes |= word(from, i) != word(to, i);
	if (!value || !changes) return value;
	if (types.size() == 1) return convert(std::move(value), 0);
	auto const* tuple = wtypeAs<awst::WTuple>(value->wtype);
	auto items = awst::tupleItems(std::move(value), loc, &out);
	std::vector<awst::WType const*> itemTypes;
	for (size_t i = 0; i < items.size(); ++i)
	{
		items[i] = convert(std::move(items[i]), i);
		itemTypes.push_back(items[i]->wtype);
	}
	return awst::makeTupleExpression(typeMapper.createType<awst::WTuple>(std::move(itemTypes),
		tuple ? tuple->names() : std::nullopt), loc, std::move(items));
}

} // namespace puyasol::builder
