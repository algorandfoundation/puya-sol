/// @file SolExternalCall.cpp
/// External interface/contract calls via inner app transactions.

#include "builder/ast/calls/SolExternalCall.h"
#include "builder/abi/SelectorSemantics.h"
#include "builder/abi/CallBoundary.h"
#include "builder/solc/SolcFacts.h"
#include "builder/storage/slot/EvmSlotLowering.h"
#include "builder/storage/slot/SlotHandleAccess.h"
#include "builder/types/ConversionPlan.h"
#include "builder/ast/calls/InnerCallHandlers.h"
#include "builder/types/ApplicationTarget.h"
#include "builder/calls/ApplicationCall.h"
#include "builder/calls/DelegateCall.h"
#include "builder/avm/ExecutionContext.h"
#include "builder/types/TypeMapper.h"
#include "builder/solc/SourceAnalysis.h"
#include "builder/solc/SolcTypes.h"
#include "builder/avm/BuildArtifacts.h"
#include "builder/calls/CallOperands.h"
#include "AvmLimits.h"
#include "Logger.h"

#include <libsolidity/ast/AST.h>
#include <libsolidity/ast/ASTUtils.h>
#include <libsolidity/ast/TypeProvider.h>

#include <algorithm>
#include <optional>

namespace puyasol::builder
{

using namespace solidity::frontend;

FunctionDefinition const* SolExternalCall::linkedLibrary(TargetProfile const& profile, FunctionCall const& call)
{
	if (profile.linkedLibraryCalls.empty()) return nullptr;
	auto const* member = SolcFacts::expressionAs<MemberAccess>(&SolcFacts::functionExpression(call.expression()));
	auto const* function = member ? dynamic_cast<FunctionDefinition const*>(member->annotation().referencedDeclaration) : nullptr;
	return function && SolcFacts::runsInLinkedLibrary(*function, profile.linkedLibraryCalls) ? function : nullptr;
}

namespace
{
/// The bytes an ARC-4 value of this wire type always takes, when every value takes the same (consecutive bools of
/// a tuple share bytes, as do the bools of an array); none for a dynamic type.
std::optional<uint64_t> staticArc4Bytes(awst::WType const* _type)
{
	if (_type == awst::WType::arc4BoolType()) return 1;
	if (auto const* uint = dynamic_cast<awst::ARC4UIntN const*>(_type)) return uint->n() / 8;
	if (auto const* fixed = dynamic_cast<awst::ARC4UFixedNxM const*>(_type)) return fixed->n() / 8;
	if (auto const* array = dynamic_cast<awst::ARC4StaticArray const*>(_type))
	{
		auto const count = static_cast<uint64_t>(array->arraySize());
		if (array->elementType() == awst::WType::arc4BoolType()) return (count + 7) / 8;
		auto element = staticArc4Bytes(array->elementType());
		return element ? std::optional(*element * count) : std::nullopt;
	}
	std::vector<awst::WType const*> members;
	if (auto const* tuple = dynamic_cast<awst::ARC4Tuple const*>(_type)) members = tuple->types();
	else if (auto const* structure = dynamic_cast<awst::ARC4Struct const*>(_type))
		for (auto const& [_, member]: structure->fields()) members.push_back(member);
	else return std::nullopt;
	uint64_t total = 0, bools = 0;
	for (auto const* member: members)
	{
		if (member == awst::WType::arc4BoolType()) { ++bools; continue; }
		total += (bools + 7) / 8;
		bools = 0;
		auto size = staticArc4Bytes(member);
		if (!size) return std::nullopt;
		total += *size;
	}
	return total + (bools + 7) / 8;
}

/// The bytes the encoding of `_types` always takes, when it is static: solc's ABI under the EVM profile, the ARC-4
/// tuple under the ARC-4 profile.
std::optional<uint64_t> staticEncodedBytes(TypeMapper& _types, std::vector<solidity::frontend::Type const*> const& _components)
{
	if (_types.profile().contractAbi == ContractAbi::Evm)
	{
		uint64_t total = 0;
		for (auto const* type: _components)
		{
			if (type->isDynamicallyEncoded()) return std::nullopt;
			total += type->calldataEncodedSize(true);
		}
		return total;
	}
	std::vector<awst::WType const*> wires;
	for (auto const* type: _components)
	{
		CallParameterPlan parameter;
		parameter.type = _types.map(type);
		setAbiWireType(parameter, _types, type);
		wires.push_back(_types.mapToARC4Type(parameter.wireType));
	}
	if (wires.size() == 1) return staticArc4Bytes(wires.front());
	return staticArc4Bytes(_types.createType<awst::ARC4Tuple>(std::move(wires)));
}
}

/// solc's library call: a DELEGATECALL to the linked library's app with the
/// library ABI (storage references as their slots), run as a delegate copy
/// of its published program against this contract's storage and context.
std::shared_ptr<awst::Expression> SolExternalCall::linkedLibraryCall(FunctionDefinition const& function)
{
	auto const& library = *function.annotation().contract;
	auto const& parameters = function.parameters();
	auto const* callee = typeAs<FunctionType>(m_call.expression().annotation().type);
	bool const bound = callee && callee->hasBoundFirstArgument();
	auto values = CallOperands::buildParameters(m_ctx, m_call, m_loc, [&](Expression const& source, size_t i) {
		auto const& parameter = *parameters.at(i);
		if (parameter.referenceLocation() == VariableDeclaration::Location::Storage)
		{
			// Its EVM slot, as solc's library ABI passes it.
			EvmSlotLowering low(m_ctx, m_scope, m_loc);
			auto address = low.resolve(SolcFacts::unparenthesized(source));
			if (!address) return std::shared_ptr<awst::Expression>(awst::makeBiguintConstant("0", m_loc)); // resolve() erred
			return address->slot;
		}
		auto const* type = m_ctx.typeMapper.map(parameter.type());
		auto value = EvmSlotLowering::materializeRefValue(m_ctx, m_ctx.buildExpr(source),
			source.annotation().type, type, m_loc);
		value = convertValue(source.annotation().type, parameter.type(), type,
			ConversionContext::AbiArgument, std::move(value), m_loc);
		// solc converts the value the function is called on at the member access: a storage value is copied
		// there, before any argument ran. The arguments are read when the call is encoded.
		if (bound && i == 0 && source.annotation().type->dataStoredIn(DataLocation::Storage))
			value = m_ctx.emitSequencedOperand({}, std::move(value), true, m_loc);
		return value;
	});
	std::vector<Type const*> abiTypes;
	for (auto const& parameter: parameters)
		abiTypes.push_back(parameter->referenceLocation() == VariableDeclaration::Location::Storage
			? TypeProvider::uint256() : parameter->type());
	// The call carries its arguments in application arguments of at most 4,096 bytes each (one body under the EVM
	// profile, one value per argument under ARC-4), and its results in the copy's log, at most 1,024 bytes with the
	// 4-byte return prefix: a size known here to be over a limit can never succeed.
	auto const tooLarge = [&](char const* _what, uint64_t _bytes, uint64_t _limit) {
		Logger::instance().error(std::string("a linked library call to `") + library.name() + "." + function.name()
			+ "` cannot carry " + _what + " of " + std::to_string(_bytes) + " bytes: at most " + std::to_string(_limit)
			+ " fit; run the library in place (leave out --link-library " + library.name() + ") or pass less", m_loc);
	};
	if (m_ctx.typeMapper.profile().contractAbi == ContractAbi::Evm)
	{
		if (auto const bytes = staticEncodedBytes(m_ctx.typeMapper, abiTypes);
			bytes && 4 + *bytes > avm::maxAvmBytesSize)
			tooLarge("arguments", 4 + *bytes, avm::maxAvmBytesSize);
	}
	else
		for (auto const* type: abiTypes)
			if (auto const bytes = staticEncodedBytes(m_ctx.typeMapper, {type}); bytes && *bytes > avm::maxAvmBytesSize)
				tooLarge("an argument", *bytes, avm::maxAvmBytesSize);
	{
		std::vector<Type const*> results;
		for (auto const& parameter: function.returnParameters())
			results.push_back(parameter->referenceLocation() == VariableDeclaration::Location::Storage
				? TypeProvider::uint256() : parameter->type());
		if (auto const bytes = staticEncodedBytes(m_ctx.typeMapper, results);
			!results.empty() && bytes && 4 + *bytes > avm::maxLogSize)
			tooLarge("results", 4 + *bytes, avm::maxLogSize);
	}
	// The library app's own route: solc's 4 bytes, or the ARC-4 method (its
	// storage references are uint256 slots there too).
	std::shared_ptr<awst::Expression> selector = m_ctx.typeMapper.profile().contractAbi == ContractAbi::Evm
		? std::shared_ptr<awst::Expression>(awst::makeBytesConstant(SolcFacts::externalSelector(function.externalSignature()), m_loc))
		: awst::makeMethodConstant(SelectorSemantics::buildMethodSelector(m_ctx, &function),
			awst::WType::bytesType(), m_loc);
	auto argsTuple = ApplicationCall::encodeArguments(m_ctx.typeMapper, std::move(selector), abiTypes,
		std::move(values), m_loc, m_ctx.preEffects());
	auto target = ExecutionContext::libraryId(m_ctx.typeMapper, library.name(), m_loc);
	auto payload = DelegateCall::submit(m_ctx.typeMapper, std::move(target), std::move(argsTuple), m_loc,
		m_ctx.preEffects());
	// A storage reference comes back as its uint256 slot too (the library route encodes it so): the call's
	// built value is then the slot handle EvmSlotLowering binds for a storage-typed root.
	std::vector<Type const*> returnTypes;
	for (auto const& parameter: function.returnParameters())
		returnTypes.push_back(parameter->referenceLocation() == VariableDeclaration::Location::Storage
			? TypeProvider::uint256() : parameter->type());
	return decodeExternalCallResult(m_ctx.typeMapper, std::move(payload), returnTypes, m_loc, m_ctx.preEffects());
}

std::shared_ptr<awst::Expression> SolExternalCall::toAwst()
{
	if (auto const* library = linkedLibrary(m_ctx.typeMapper.profile(), m_call))
		return linkedLibraryCall(*library);
	// CallResolver routes every non-member callee, and every library function,
	// to SolInternalCall: an external call names a contract member.
	auto const* memberAccess = SolcFacts::expressionAs<MemberAccess>(&funcExpression());
	solAssert(memberAccess, "external call without a member callee");
	auto const* functionType = typeAs<FunctionType>(memberAccess->annotation().type);
	solAssert(functionType, "external call without a solc function type");

	// A precompile has no ABI methods; the call would go to application N
	// (`I(address(4))`, or a constant holding it).
	if (auto precompile = detectPrecompileAddress(memberAccess->expression(), /*_throughContracts=*/true))
		Logger::instance().error("typed call to precompile address " + std::to_string(*precompile)
			+ " is not supported on AVM: precompiles have no ABI methods; use a low-level call", m_loc);
	auto receiver = m_ctx.lowerOperand([&] {
		return ApplicationTarget::resolve(m_ctx.typeMapper,
			m_ctx.buildExpr(memberAccess->expression()), m_loc);
	});
	auto baseTranslated = m_ctx.emitSequencedOperand(
		std::move(receiver.effects), std::move(receiver.value), true, m_loc);
	// {value: V} on a TYPED external call: prepend a PaymentTxn in the same
	// inner group (the callee's msg.value reads the preceding payment) — the
	// same convention as the low-level .call{value:} shapes. This ALSO
	// evaluates a {gas: expr} option for its side effects (the amount itself
	// has no AVM analogue).
	auto callValue = extractCallValue();

	// The selected contract profile owns the transport; Solidity `abi.*`
	// expression semantics remain canonical independently.
	auto selector = SelectorSemantics::routeSelector(m_ctx,
		*memberAccess->annotation().referencedDeclaration, *functionType, m_loc);

	auto const& paramSolTypes = functionType->parameterTypes();
	auto values = CallOperands::buildAbiArguments(m_ctx, m_scope, m_call, m_loc,
		[&](std::shared_ptr<awst::Expression> value, Expression const& source, size_t i) {
			auto const* param = paramSolTypes.at(i);
			value = EvmSlotLowering::materializeRefValue(m_ctx, std::move(value),
				source.annotation().type, m_ctx.typeMapper.map(param), m_loc);
			return convertValue(source.annotation().type, param, m_ctx.typeMapper.map(param),
				ConversionContext::AbiArgument, std::move(value), m_loc);
		});
	auto argsTuple = ApplicationCall::encodeArguments(m_ctx.typeMapper, std::move(selector),
		paramSolTypes, std::move(values), m_loc, m_ctx.preEffects());
	// Convert receiver to app ID
	auto appId = ApplicationTarget::requireApplication(std::move(baseTranslated), m_loc);

	auto const* resultType = m_ctx.typeMapper.map(m_call.annotation().type);
	std::shared_ptr<awst::Expression> payload;
	if (SolcFacts::isThis(memberAccess->expression()))
	{
		// Self-call: the storage contract's own program (not the code app's,
		// inside a delegated run) runs in a copy as a CALL from this
		// contract; a value to self moves nothing (but must not exceed the
		// balance: submitSelf). Self-calling programs are
		// always delegatable (CompilationSession::beginProgram).
		auto value = !DelegateCall::isZeroValue(callValue) ? std::move(callValue) : awst::makeZero(m_loc);
		// The copy is handed only the authorities the callee can use; a getter
		// uses none.
		DelegateCall::Frame frame{std::move(value), 0};
		if (auto const* function = dynamic_cast<FunctionDefinition const*>(
				memberAccess->annotation().referencedDeclaration))
		{
			// Through an interface the host does not inherit (a fallback
			// dispatcher, a diamond) the callee is unknown: hand over everything.
			auto const needs = m_ctx.typeMapper.analysis().selfCallSiteNeeds(*function, m_ctx.currentContract);
			frame.needs = (needs.escrow ? ExecutionContext::NeedsEscrow : 0u)
				| (needs.creator ? ExecutionContext::NeedsCreator : 0u);
		}
		payload = DelegateCall::submitSelf(m_ctx.typeMapper, std::move(argsTuple), std::move(frame),
			resultType != awst::WType::voidType(), m_loc, m_ctx.preEffects());
	}
	else
		// The {value:} payment pays the called app's escrow, derived from the same
		// app id; app_params_get needs the app available, as the call itself does.
		payload = ApplicationCall::submitWithValue(m_ctx.typeMapper,
			awst::makeAsApplication(std::move(appId), m_loc), std::move(argsTuple),
			std::move(callValue), m_loc, m_ctx.preEffects(), resultType != awst::WType::voidType());
	return decodeExternalCallResult(m_ctx.typeMapper, std::move(payload),
		functionType->returnParameterTypes(), m_loc, m_ctx.preEffects());
}

} // namespace puyasol::builder
