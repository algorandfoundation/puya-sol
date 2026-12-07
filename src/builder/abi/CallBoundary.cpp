#include "builder/abi/CallBoundary.h"
#include "builder/types/TypeMapper.h"
#include "builder/solc/SourceAnalysis.h"
#include <libsolidity/ast/AST.h>
#include "builder/types/Arc4Defaults.h"
#include "builder/types/SolIntType.h"
#include "builder/types/TypeCoercion.h"
#include "builder/abi/EvmAbiDecode.h"
#include "builder/abi/EvmValueCodec.h"
#include "builder/abi/AbiValidation.h"
#include "awst/NameGen.h"
#include "builder/solc/SolcTypes.h"
#include "Logger.h"
#include <stdexcept>

namespace puyasol::builder
{

CallBoundaryPlan const& TypeMapper::callBoundaryPlan(solidity::frontend::FunctionDefinition const& function)
{
	using namespace solidity::frontend;
	// The plan depends on the declaration and this program's facts only.
	auto const key = function.id();
	if (auto it = m_callPlans.find(key); it != m_callPlans.end()) return it->second;
	CallBoundaryPlan plan;
	plan.calldataFrame = program().callablesWithCalldata.contains(function.id());
	plan.narrowCalldata = program().narrowCalldata;
	plan.entryFrame = plan.calldataFrame && profile().contractAbi == ContractAbi::Evm
		&& function.isPartOfExternalInterface() && !function.isFallback() && !function.isReceive();
	bool const assembly = analysis().callablesWithInlineAssembly.contains(function.id());
	for (size_t pi = 0; pi < function.parameters().size(); ++pi)
	{
		auto const& declaration = *function.parameters()[pi];
		CallParameterPlan parameter;
		parameter.declaration = &declaration;
		parameter.name = declaration.name().empty() ? awst::generatedName("param") + std::to_string(pi) : declaration.name();
		parameter.passing = declaration.referenceLocation() == VariableDeclaration::Location::Storage
			? RefParamPassing::SlotHandle
			: program().memoryRepresentation.usesPointer(declaration) ? RefParamPassing::BlobOffset : RefParamPassing::Value;
		// A word inline assembly wrote crosses the call as it is (ProgramPlan::wordBoundaries).
		parameter.word = parameter.passing == RefParamPassing::Value
			&& program().wordBoundaries.contains(declaration.id());
		parameter.type = parameter.passing == RefParamPassing::BlobOffset ? awst::WType::uint64Type()
			: parameter.word ? awst::WType::biguintType() : mapCarrier(declaration);
		parameter.wireType = parameter.type;
		switch (parameter.passing)
		{
		case RefParamPassing::SlotHandle: plan.slotParams.insert(pi); break;
		case RefParamPassing::BlobOffset: plan.blobParams.insert(pi); break;
		case RefParamPassing::Value: break;
		}

		// ABI entries and function-pointer adapters share this recipe, including
		// the declared underlying width of a user-defined value type.
		if (function.isPartOfExternalInterface())
			setAbiWireType(parameter, *this, declaration.type(), assembly);
		plan.parameters.push_back(std::move(parameter));
	}
	return m_callPlans.emplace(key, std::move(plan)).first->second;
}

AccessorPlan planAccessor(TypeMapper& types, solidity::frontend::FunctionType const& type)
{
	AccessorPlan plan;
	auto const& solTypes = type.parameterTypes();
	auto const names = type.parameterNames();
	for (size_t i = 0; i < solTypes.size(); ++i)
	{
		CallParameterPlan parameter;
		parameter.name = i < names.size() && !names[i].empty() ? names[i] : "key" + std::to_string(i);
		parameter.type = parameter.wireType = types.map(solTypes[i]);
		setAbiWireType(parameter, types, solTypes[i]);
		plan.parameters.push_back(std::move(parameter));
	}
	for (auto const* solType: type.returnParameterTypes())
		plan.returns.push_back(planReturnElement(types, solType, abiReturnNativeType(types, solType)));
	return plan;
}

void setAbiWireType(
	CallParameterPlan& parameter, TypeMapper& types, solidity::frontend::Type const* solType, bool assembly)
{
	bool const mapped = parameter.passing == RefParamPassing::BlobOffset || parameter.word;
	parameter.abiNativeType = mapped ? types.map(solType) : parameter.type;
	parameter.wireType = parameter.abiNativeType;
	parameter.signedDecodeBits = 0;
	// A storage reference crosses the ABI as its EVM slot number.
	if (parameter.passing == RefParamPassing::SlotHandle)
	{
		parameter.wireType = types.createType<awst::ARC4UIntN>(256);
		return;
	}
	if (typeAs<solidity::frontend::EnumType>(solType))
	{
		parameter.wireType = awst::WType::uint64Type();
		return;
	}
	// The ABI entry validates the raw ARC4 byte before decoding (0x00/0x80).
	if (parameter.abiNativeType == awst::WType::boolType())
	{
		parameter.wireType = awst::WType::arc4BoolType();
		return;
	}
	if (parameter.abiNativeType == awst::WType::biguintType())
	{
		auto integer = SolIntType::fromSol(solType);
		unsigned bits = integer ? integer->bits : 256;
		parameter.wireType = types.createType<awst::ARC4UIntN>(static_cast<int>(bits));
		if (integer && integer->isSigned && bits > 64 && bits < 256)
			parameter.signedDecodeBits = bits;
	}
	else if (!assembly && parameter.abiNativeType)
	{
		auto kind = parameter.abiNativeType->kind();
		if (kind == awst::WTypeKind::ARC4StaticArray
			|| kind == awst::WTypeKind::ARC4DynamicArray || kind == awst::WTypeKind::WTuple
			|| (kind == awst::WTypeKind::Bytes
				&& typeAs<solidity::frontend::FunctionType>(solType)))
			parameter.wireType = types.mapToARC4Type(parameter.abiNativeType);
	}
}

std::shared_ptr<awst::Expression> decodeArgument(
	CallParameterPlan const& parameter, std::shared_ptr<awst::Expression> value, awst::SourceLocation const& loc)
{
	auto const* native = parameter.abiNativeType ? parameter.abiNativeType : parameter.type;
	if (native == parameter.wireType) return value;
	if (parameter.wireType == awst::WType::uint64Type())
		return TypeCoercion::coerceScalar(std::move(value), native, loc);
	value = awst::makeARC4Decode(std::move(value), native, loc);
	if (parameter.signedDecodeBits)
		value = IntCoercion::signExtendToUint256(std::move(value), parameter.signedDecodeBits, loc);
	return value;
}

std::shared_ptr<awst::Expression> encodeArgument(
	CallParameterPlan const& parameter, std::shared_ptr<awst::Expression> value, awst::SourceLocation const& loc)
{
	auto const* wireType = parameter.wireType;
	if (!value || wireType == parameter.type || awst::structurallyEquivalent(value->wtype, wireType)) return value;
	if (wireType == awst::WType::uint64Type())
		return TypeCoercion::coerceScalar(std::move(value), wireType, loc);
	// Signed wide carriers are canonical 256-bit TC; the input wire carries
	// only the declared N bits. The callee sign-extends after decoding.
	if (parameter.signedDecodeBits)
		value = IntCoercion::maskUnsignedToWidth(std::move(value), parameter.signedDecodeBits, loc);
	return awst::makeARC4Encode(std::move(value), wireType, loc);
}

void encodeEntryArgument(CallParameterPlan const& parameter, awst::CallArg& arg, awst::SourceLocation const& loc)
{
	arg.value = encodeArgument(parameter, std::move(arg.value), loc);
	arg.name = parameter.wireName();
}

std::shared_ptr<awst::Expression> decodeCallResult(
	std::shared_ptr<awst::Expression> value, awst::WType const* native, awst::SourceLocation const& loc)
{
	if (!value || awst::structurallyEquivalent(value->wtype, native)) return value;
	if (wtypeAs<awst::WTuple>(value->wtype))
		if (auto const* tuple = wtypeAs<awst::WTuple>(native))
		{
			auto items = awst::tupleItems(std::move(value), loc);
			auto result = awst::makeTupleExpression(native, loc);
			for (size_t i = 0; i < tuple->types().size(); ++i)
				result->items.push_back(decodeCallResult(
					std::move(items.at(i)), tuple->types()[i], loc));
			return result;
		}
	if (wtypeAs<awst::ARC4UIntN>(value->wtype))
		return TypeCoercion::coerceScalar(awst::makeARC4Decode(std::move(value), awst::WType::biguintType(), loc), native, loc);
	return TypeCoercion::coerceForAssignment(std::move(value), native, loc);
}

namespace
{

/// The ARC4 wire type of an external return record and the type it decodes to.
std::pair<awst::WType const*, awst::WType const*> arc4ReturnWire(
	TypeMapper& types, std::vector<solidity::frontend::Type const*> const& returns)
{
	std::vector<awst::WType const*> wireElements, decodedElements;
	for (auto const* type: returns)
	{
		auto element = planReturnElement(types, type, abiReturnNativeType(types, type));
		wireElements.push_back(types.mapToARC4Type(element.wireType));
		// Signed narrow returns travel as uint256; decode to biguint before
		// the shared native adaptation narrows their two's-complement carrier.
		decodedElements.push_back(element.nativeType);
	}
	auto const* wireType = returns.size() == 1 ? wireElements.front()
		: types.createType<awst::ARC4Tuple>(std::move(wireElements));
	auto const* decodedType = returns.size() == 1 ? decodedElements.front()
		: types.createType<awst::WTuple>(std::move(decodedElements));
	if (!isArc4EncodedType(wireType))
		throw std::logic_error("external return without an ARC4 wire type");
	return {wireType, decodedType};
}

} // namespace

std::shared_ptr<awst::Expression> externalCallResultValid(
	TypeMapper& types, std::shared_ptr<awst::Expression> bytes,
	std::vector<solidity::frontend::Type const*> const& returns, awst::SourceLocation const& loc)
{
	return arc4EncodingValid(types, returns, arc4ReturnWire(types, returns).first, std::move(bytes), loc);
}

std::shared_ptr<awst::Expression> decodeExternalCallResult(
	TypeMapper& types, std::shared_ptr<awst::Expression> bytes,
	std::vector<solidity::frontend::Type const*> const& returns,
	awst::WType const* native, awst::SourceLocation const& loc,
	std::vector<std::shared_ptr<awst::Statement>>& out, bool validated)
{
	if (types.profile().contractAbi == ContractAbi::Evm)
	{
		if (!canRoundTripEvmAbi(returns))
		{
			Logger::instance().error("external return type is not representable in canonical Solidity ABI", loc);
			return awst::makeVoidConstant(loc);
		}
		return decodeEvmAbi(types, std::move(bytes), returns, native, loc, out);
	}
	if (returns.empty()) return awst::makeVoidConstant(loc);
	auto const [wireType, decodedType] = arc4ReturnWire(types, returns);
	// Canonical ARC4: exact size and tail offsets. A callee that never
	// returned (a fallback took the selector) leaves no return record: as on
	// EVM, too little return data reverts. Then the leaf values,
	// whether or not the caller reads the result (solc decodes it anyway).
	// `validated`: externalCallResultValid already held.
	auto wire = awst::Local::fresh("__abi_return_", "CallBoundaryPlan.abiReturn", wireType).at(loc);
	out.push_back(awst::makeAssignmentStatement(wire, awst::makeARC4FromBytes(std::move(bytes), wireType, loc, !validated), loc));
	if (!validated && returns.size() == 1) appendArc4Validation(types, returns.front(), wire, loc, out);
	else if (!validated) appendArc4Validation(types, returns, wire, loc, out);
	std::shared_ptr<awst::Expression> value = wire;
	if (!awst::structurallyEquivalent(wireType, decodedType))
		value = awst::makeARC4Decode(std::move(value), decodedType, loc);
	return decodeCallResult(std::move(value), native, loc);
}

std::shared_ptr<awst::Expression> decodeExternalCallResult(
	TypeMapper& types, std::shared_ptr<awst::Expression> bytes,
	std::vector<solidity::frontend::Type const*> const& returns,
	awst::SourceLocation const& loc, std::vector<std::shared_ptr<awst::Statement>>& out, bool validated)
{
	if (returns.empty()) return awst::makeVoidConstant(loc);
	std::vector<awst::WType const*> natives;
	for (auto const* type: returns) natives.push_back(types.map(type));
	auto const* native = natives.size() == 1 ? natives.front() : types.createType<awst::WTuple>(natives);
	return decodeExternalCallResult(types, std::move(bytes), returns, native, loc, out, validated);
}

} // namespace puyasol::builder
