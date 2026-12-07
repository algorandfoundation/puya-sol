/// @file Arc4Stdlib.cpp
/// ARC4 codec facade from libs/AVM.sol, implemented without solc extensions.

#include "builder/calls/Arc4Stdlib.h"
#include "builder/solc/SolcFacts.h"

#include "builder/calls/CallOperands.h"
#include "builder/storage/slot/EvmSlotLowering.h"
#include "builder/types/ConversionPlan.h"
#include "builder/types/TypeMapper.h"
#include "builder/solc/SolcTypes.h"
#include "Logger.h"

#include <libsolidity/ast/AST.h>
#include <libsolidity/ast/ASTUtils.h>
#include <libsolidity/ast/Types.h>

#include <stdexcept>
#include <string>

namespace puyasol::builder
{

using namespace solidity::frontend;

namespace
{

std::shared_ptr<awst::Expression> arc4EncodeAtWireTypes(
	ContractContext& _ctx,
	std::vector<std::shared_ptr<awst::Expression>> _values,
	std::vector<awst::WType const*> _wireTypes,
	awst::SourceLocation const& _loc)
{
	if (_values.size() != _wireTypes.size())
		throw std::logic_error("ARC4 encoding value/type arity mismatch");
	for (size_t i = 0; i < _values.size(); ++i)
		if (!_values[i] || !_wireTypes[i])
			throw std::logic_error("Missing ARC4 encoding value/type");
	if (_values.empty())
		return awst::makeBytesConstant({}, _loc);

	if (_values.size() == 1)
	{
		auto value = std::move(_values.front());
		if (awst::structurallyEquivalent(value->wtype, _wireTypes.front()))
			return awst::makeAsBytes(std::move(value), _loc);
		return awst::makeAsBytes(
			awst::makeARC4Encode(std::move(value), _wireTypes.front(), _loc), _loc);
	}

	// Puya's tuple codec sees only UIntEncoding(N), not the signed alias. A
	// negative intN is held as a wider two's-complement native integer and would
	// therefore look like an overflow when encoded recursively. Pre-encode signed
	// members so makeARC4Encode can trim them to their declared wire width.
	for (size_t i = 0; i < _values.size(); ++i)
		if (auto const* integer =
				wtypeAs<awst::ARC4UIntN>(_wireTypes[i]);
			integer && integer->isSigned()
			&& !awst::structurallyEquivalent(_values[i]->wtype, _wireTypes[i]))
			_values[i] = awst::makeARC4Encode(
				std::move(_values[i]), _wireTypes[i], _loc);

	std::vector<awst::WType const*> nativeTypes;
	nativeTypes.reserve(_values.size());
	for (auto const& value: _values)
		nativeTypes.push_back(value->wtype);
	auto const* nativeTuple = _ctx.typeMapper.createType<awst::WTuple>(
		std::move(nativeTypes));
	auto tuple = awst::makeTupleExpression(nativeTuple, _loc, std::move(_values));
	auto const* wireTuple = _ctx.typeMapper.createType<awst::ARC4Tuple>(
		std::move(_wireTypes));
	return awst::makeAsBytes(
		awst::makeARC4Encode(std::move(tuple), wireTuple, _loc), _loc);
}

std::shared_ptr<awst::Expression> arc4EncodeSolidityArgs(
	ContractContext& _ctx,
	std::vector<solidity::frontend::ASTPointer<solidity::frontend::Expression const>> const& _args,
	awst::SourceLocation const& _loc)
{
	std::vector<std::shared_ptr<awst::Expression>> values;
	std::vector<awst::WType const*> wireTypes;
	values.reserve(_args.size());
	wireTypes.reserve(_args.size());
	for (auto const& argument: _args)
	{
		auto const* sourceType = argument->annotation().type;
		auto const* concreteType = sourceType;
		if (concreteType)
			if (auto const* mobile = concreteType->mobileType())
				concreteType = mobile;
		auto const* nativeType = _ctx.typeMapper.map(concreteType);
		auto const* wireType = _ctx.typeMapper.mapSolTypeToARC4(concreteType);
		if (!nativeType || !wireType)
		{
			Logger::instance().error(
				"type is not representable in ARC4 encoding", _loc);
			return awst::makeBytesConstant({}, _loc);
		}

		auto value = EvmSlotLowering::materializeRefValue(_ctx,
			CallOperands::evaluate(_ctx, *argument, _loc), sourceType, nativeType, _loc);
		if (value->wtype != nativeType)
			value = convertValue(sourceType, concreteType, nativeType, ConversionContext::AbiArgument,
				std::move(value), _loc);
		values.push_back(std::move(value));
		wireTypes.push_back(wireType);
	}

	return arc4EncodeAtWireTypes(
		_ctx, std::move(values), std::move(wireTypes), _loc);
}

std::shared_ptr<awst::Expression> decodeArc4(
	ContractContext& _ctx,
	solidity::frontend::FunctionCall const& _callNode,
	solidity::frontend::Expression const& _dataNode,
	awst::SourceLocation const& _loc)
{
	auto const* targetType = _ctx.typeMapper.map(_callNode.annotation().type);
	if (!targetType)
		throw std::logic_error("Invalid solc ARC4 decode annotation");
	auto data = EvmSlotLowering::materializeRefValue(_ctx,
		CallOperands::evaluate(_ctx, _dataNode, _loc), _dataNode.annotation().type, awst::WType::bytesType(), _loc);
	data = awst::makeAsBytesIfNeeded(std::move(data), _loc);

	auto const* tupleType = typeAs<solidity::frontend::TupleType>(
		_callNode.annotation().type);
	awst::WType const* wireType = nullptr;
	if (tupleType)
	{
		std::vector<awst::WType const*> components;
		for (auto const* component: tupleType->components())
			if (!components.emplace_back(_ctx.typeMapper.mapSolTypeToARC4(component))) break;
		if (components.empty() || components.back())
			wireType = _ctx.typeMapper.createType<awst::ARC4Tuple>(std::move(components));
	}
	else
		wireType = _ctx.typeMapper.mapSolTypeToARC4(
			_callNode.annotation().type);
	if (!wireType)
	{
		Logger::instance().error(
			"type is not representable in ARC4 decoding", _loc);
		return awst::makeBytesConstant({}, _loc);
	}
	auto wire = awst::makeARC4FromBytes(
		std::move(data), wireType, _loc, /*validate=*/true);
	if (awst::structurallyEquivalent(wireType, targetType))
		return wire;
	return awst::makeARC4Decode(std::move(wire), targetType, _loc);
}

FunctionCall const* asAbiEncodeEnvelope(Expression const& _expression)
{
	auto const* expression = &SolcFacts::unparenthesized(_expression);
	auto const* call = SolcFacts::expressionAs<FunctionCall>(expression);
	if (!call)
		return nullptr;
	auto const* functionType = typeAs<FunctionType>(
		call->expression().annotation().type);
	if (!functionType || functionType->kind() != FunctionType::Kind::ABIEncode)
		return nullptr;
	return call;
}

FunctionCall const* asArc4DecodeEnvelope(Expression const& _expression)
{
	auto const* expression = &SolcFacts::unparenthesized(_expression);
	auto const* call = SolcFacts::expressionAs<FunctionCall>(expression);
	if (!call)
		return nullptr;
	// The resolved declaration, not the spelling at the call site: named imports,
	// renamed imports and module aliases, never a user library named ARC4.
	auto const* memberAccess = SolcFacts::expressionAs<MemberAccess>(&SolcFacts::functionExpression(call->expression()));
	auto const* function = memberAccess
		? dynamic_cast<FunctionDefinition const*>(memberAccess->annotation().referencedDeclaration) : nullptr;
	if (!function || function->name() != "decode" || !Arc4Stdlib::isFacadeFunction(*function))
		return nullptr;
	return call;
}

std::shared_ptr<awst::Expression> invalidEnvelope(
	std::string _message,
	awst::SourceLocation const& _loc)
{
	Logger::instance().error(std::move(_message), _loc);
	return awst::makeBytesConstant({}, _loc);
}

} // namespace

bool Arc4Stdlib::isFacadeFunction(FunctionDefinition const& _function, bool _anyUnit)
{
	auto const* owner = _function.annotation().contract;
	if (!owner || !owner->isLibrary() || owner->name() != "ARC4"
		|| (!_anyUnit && _function.sourceUnitName() != "libs/AVM.sol")
		|| (_function.name() != "encode" && _function.name() != "decode")
		|| _function.visibility() != Visibility::Internal
		|| _function.stateMutability() != StateMutability::Pure
		|| _function.parameters().size() != 1
		|| _function.returnParameters().size() != 1)
		return false;
	auto isBytes = [](VariableDeclaration const& _parameter) {
		auto const* array = typeAs<ArrayType>(_parameter.type());
		return array && array->isByteArray();
	};
	return isBytes(*_function.parameters().front())
		&& isBytes(*_function.returnParameters().front());
}

std::optional<std::shared_ptr<awst::Expression>> Arc4Stdlib::tryHandleCall(
	ContractContext& _ctx,
	FunctionDefinition const& _function,
	FunctionCall const& _call,
	awst::SourceLocation const& _loc)
{
	if (!Arc4Stdlib::isFacadeFunction(_function))
		return std::nullopt;
	if (_function.name() == "encode")
	{
		if (_call.arguments().size() != 1)
			return invalidEnvelope(
				"ARC4.encode expects exactly one abi.encode(...) type envelope", _loc);
		auto const* envelope = asAbiEncodeEnvelope(*_call.arguments().front());
		if (!envelope)
			return invalidEnvelope(
				"ARC4.encode must be written as ARC4.encode(abi.encode(...))", _loc);
		return arc4EncodeSolidityArgs(
			_ctx, envelope->arguments(), _loc);
	}
	return invalidEnvelope("ARC4.decode must be used as the input to abi.decode, for example "
		"abi.decode(ARC4.decode(data), (uint64, address))", _loc);
}

std::optional<std::shared_ptr<awst::Expression>> Arc4Stdlib::tryHandleDecodeEnvelope(
	ContractContext& _ctx,
	FunctionCall const& _abiDecodeCall,
	awst::SourceLocation const& _loc)
{
	if (_abiDecodeCall.arguments().empty())
		return std::nullopt;
	auto const* envelope = asArc4DecodeEnvelope(
		*_abiDecodeCall.arguments().front());
	if (!envelope)
		return std::nullopt;
	if (envelope->arguments().size() != 1)
		return invalidEnvelope(
			"ARC4.decode expects exactly one bytes argument", _loc);
	return decodeArc4(
		_ctx, _abiDecodeCall, *envelope->arguments().front(), _loc);
}

std::shared_ptr<awst::Expression> Arc4Stdlib::arc4EncodeValues(
	ContractContext& _ctx,
	std::vector<std::shared_ptr<awst::Expression>> _vals,
	awst::SourceLocation const& _loc)
{
	std::vector<awst::WType const*> arc4Types;
	arc4Types.reserve(_vals.size());
	for (auto const& val : _vals)
		arc4Types.push_back(_ctx.typeMapper.mapToARC4Type(val->wtype));
	return arc4EncodeAtWireTypes(
		_ctx, std::move(_vals), std::move(arc4Types), _loc);
}

} // namespace puyasol::builder
