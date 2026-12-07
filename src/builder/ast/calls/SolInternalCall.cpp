/// @file SolInternalCall.cpp
/// Internal function call resolution and SubroutineCallExpression building.

#include "builder/ast/calls/SolInternalCall.h"
#include "builder/types/CalldataLocals.h"
#include "builder/ast/MemoryOperand.h"
#include "builder/ast/ResolvedOperand.h"
#include "builder/memory/MemoryReference.h"
#include "builder/ast/ResolvedLValue.h"
#include "builder/memory/CalldataReference.h"
#include "builder/ast/exprs/SolIndexAccess.h"
#include "builder/solc/SourceAnalysis.h"
#include "builder/solc/SolcFacts.h"
#include "builder/storage/slot/EvmSlotLowering.h"
#include "builder/avm/BuildArtifacts.h"
#include "builder/types/ReturnWirePlan.h"
#include "builder/calls/AsaIntrinsics.h"
#include "builder/ast/calls/InnerCallHandlers.h"
#include "builder/calls/Arc4Stdlib.h"
#include "builder/calls/CallResolver.h"
#include "builder/solc/CallPlan.h"
#include "builder/calls/FunctionPointerBuilder.h"
#include "builder/types/FunctionPointerKind.h"
#include "builder/types/TypeMapper.h"
#include "builder/types/Arc4Defaults.h"
#include "builder/memory/EvmMemoryCodec.h"
#include "builder/abi/EvmAbiEncode.h"
#include "builder/abi/CallBoundary.h"
#include "builder/abi/EvmValueCodec.h"
#include "builder/abi/SelectorSemantics.h"
#include "builder/calls/ApplicationCall.h"
#include "builder/types/TypeCoercion.h"
#include "builder/types/ConversionPlan.h"
#include "builder/yul/AssemblyBuilder.h"
#include "builder/solc/SolcTypes.h"
#include "Logger.h"

#include <algorithm>
#include <functional>
#include <map>
#include <set>
#include <vector>

#include <libsolidity/ast/AST.h>

namespace puyasol::builder
{

using namespace solidity::frontend;

void SolInternalCall::buildSequencedArgs(
	std::vector<awst::CallArg>& args,
	FunctionDefinition const* _funcDef,
	awst::SubroutineTarget const* target)
{
	auto const* plan = _funcDef ? &m_ctx.typeMapper.callBoundaryPlan(*_funcDef) : nullptr;
	auto const* functionType = typeAs<FunctionType>(funcExpression().annotation().type);
	auto const* methodTarget = target ? std::get_if<awst::InstanceMethodTarget>(target) : nullptr;
	bool const abiTarget = _funcDef && _funcDef->isPartOfExternalInterface() && methodTarget
		&& methodTarget->memberName == CallResolver::resolveMethodName(m_ctx, *_funcDef);
	// The calls solc ABI-encodes although they are lowered as a call in this program.
	bool const encodedCall = abiTarget || isExternalFunctionPointer(functionType);
	// An EVM ABI entry takes a frame (CallBoundaryPlan::entryFrame): built, as for
	// a library call, from the arguments' encoding, never the caller's msg.data.
	bool const entryFrame = abiTarget && plan->entryFrame;
	bool const frame = plan ? (plan->calldataFrame && !abiTarget) || entryFrame
		: functionType && m_ctx.typeMapper.program().pointerNeedsCalldata(*functionType);
	bool const libraryFrame = frame && (entryFrame || (functionType && functionType->kind() == FunctionType::Kind::DelegateCall));
	std::map<size_t, CalldataReference> references;
	std::vector<awst::WType const*> paramTypes;
	if (plan)
		for (auto const& parameter: plan->parameters)
			paramTypes.push_back(abiTarget && parameter.abiNativeType ? parameter.abiNativeType : parameter.type);
	else if (functionType)
		for (auto const* type: functionType->parameterTypes())
			paramTypes.push_back(m_ctx.typeMapper.mapCarrier(type));
	static std::set<size_t> const noParameters;
	// A pointer call has no plan: its storage parameters still travel as slot handles.
	std::set<size_t> pointerSlotParams;
	if (!plan && functionType)
		for (size_t i = 0; i < functionType->parameterTypes().size(); ++i)
			if (functionType->parameterTypes()[i]->dataStoredIn(DataLocation::Storage))
				pointerSlotParams.insert(i);
	auto const& evmSlotRefParamIndices = plan ? plan->slotParams : pointerSlotParams;
	auto const arenaOffsetParamIndices = abiTarget ? noParameters : plan ? plan->blobParams
		: functionType ? m_ctx.typeMapper.program().pointerMemoryPositions(*functionType, false) : noParameters;
	for (auto pi: arenaOffsetParamIndices) paramTypes.at(pi) = awst::WType::uint64Type();
	// The parameters that take the whole Yul word (CallParameterPlan::word, an indirect call's word positions).
	std::set<size_t> wordParamIndices;
	if (plan && !abiTarget)
	{
		for (size_t pi = 0; pi < plan->parameters.size(); ++pi)
			if (plan->parameters[pi].word) wordParamIndices.insert(pi);
	}
	else if (!plan && functionType)
		wordParamIndices = m_ctx.typeMapper.program().pointerWordPositions(*functionType, false);
	for (auto pi: wordParamIndices) paramTypes.at(pi) = awst::WType::biguintType();
	auto parameterTypeAt = [&](size_t paramIdx) -> Type const* {
		return _funcDef && paramIdx < _funcDef->parameters().size()
			? _funcDef->parameters()[paramIdx]->type()
			: functionType && paramIdx < functionType->parameterTypes().size()
				? functionType->parameterTypes()[paramIdx] : nullptr;
	};
	// Solidity gives the callee its own memory object for calldata or storage
	// arguments and across an ABI boundary (external pointers, public library
	// calls). Puya writes a mutable parameter back into a variable
	// operand, which would leak the callee's mutation to the caller.
	bool const abiBoundary = functionType && functionType->kind() != FunctionType::Kind::Internal;
	// Where solc converts an argument (a storage argument is copied to its memory parameter there): legacy as
	// each argument is evaluated (ExpressionCompiler: accept, then convertType, per argument); IR in endVisit,
	// after every argument ran, except the value a bound function is called on, which IR converts at the member
	// access, before the arguments. Legacy converts that value at the member access too; it visits the member
	// access after the arguments of an internal function and before those of a public library function
	// (CallOperands::buildParameters).
	bool const boundCall = functionType && functionType->hasBoundFirstArgument();
	auto convertedWhereEvaluated = [&](size_t paramIdx) {
		return !m_ctx.viaIRSequencing() || (boundCall && paramIdx == 0);
	};
	auto ownCopy = [&](std::shared_ptr<awst::Expression> value, Expression const& source,
		Type const* parameterType) {
		if (parameterType && parameterType->dataStoredIn(DataLocation::Memory)
			&& (abiBoundary || !source.annotation().type->dataStoredIn(DataLocation::Memory))
			&& dynamic_cast<awst::VarExpression const*>(value.get()) && !value->wtype->immutable())
			return std::shared_ptr<awst::Expression>(awst::makeCopy(std::move(value), m_loc));
		return value;
	};
	auto finishArgument = [&](std::shared_ptr<awst::Expression> value, Expression const& source,
		size_t paramIdx) -> std::shared_ptr<awst::Expression> {
		auto const* parameterType = parameterTypeAt(paramIdx);
		if (value && paramIdx < paramTypes.size())
		{
			auto const* sourceType = source.annotation().type;
			value = EvmSlotLowering::materializeRefValue(m_ctx, m_scope,
				std::move(value), sourceType, paramTypes[paramIdx], m_loc);
			if (convertedWhereEvaluated(paramIdx) && sourceType && !sourceType->isValueType()
				&& sourceType->dataStoredIn(DataLocation::Storage) && parameterType
				&& parameterType->dataStoredIn(DataLocation::Memory))
				value = m_ctx.emitSequencedOperand({}, std::move(value), true, m_loc);
		}
		solAssert(parameterType && paramIdx < paramTypes.size(), "internal call: an argument without a parameter");
		return ownCopy(convertValue(source.annotation().type, parameterType, paramTypes[paramIdx],
			isExternalFunctionPointer(functionType) ? ConversionContext::AbiArgument
				: ConversionContext::Argument, std::move(value), m_loc, &m_ctx.preEffects()),
			source, parameterType);
	};
	std::map<size_t, Expression const*> captured;
	auto bindArgument = [&](Expression const& expression, size_t paramIdx) -> std::shared_ptr<awst::Expression> {
		auto const& source = SolcFacts::unparenthesized(expression);
		auto const* parameterType = parameterTypeAt(paramIdx);
		// solc moves an internal call's argument into the parameter as it is, except the value a bound function
		// is called on under legacy, which it cleans. Across an ABI (a public library function) it is encoded.
		if (wordParamIndices.contains(paramIdx))
			return m_ctx.assemblyWord(parameterType, source, m_loc,
				functionType && functionType->kind() == FunctionType::Kind::Internal
					&& !(boundCall && paramIdx == 0 && !m_ctx.viaIRSequencing()));
		if (evmSlotRefParamIndices.count(paramIdx))
		{
			EvmSlotLowering low(m_ctx, m_scope, m_loc);
			auto address = low.resolve(source);
			return address ? address->slot : nullptr;
		}
		// A callee solc reaches through the ABI (this contract's own entry, a public library function, an
		// external function pointer) is encoded once every argument ran: a reference is captured and read
		// then. IR copies a storage argument to a memory parameter then too. Not the storage value a public
		// library function is called on: it is already the memory copy taken at the member access.
		bool const storageSource = source.annotation().type->dataStoredIn(DataLocation::Storage);
		bool const irStorageCopy = !convertedWhereEvaluated(paramIdx) && storageSource
			&& parameterType && parameterType->dataStoredIn(DataLocation::Memory);
		bool const convertedReceiver = boundCall && paramIdx == 0 && storageSource;
		if (((encodedCall && !convertedReceiver) || irStorageCopy)
			&& CallOperands::capturesReference(m_call, expression, arenaOffsetParamIndices.count(paramIdx) > 0))
		{
			if (storageSource)
			{
				captured.emplace(paramIdx, &source);
				return ResolvedOperand(m_ctx, m_scope, source, m_loc).slot(true);
			}
			if (auto reference = ResolvedOperand(m_ctx, m_scope, source, m_loc).captured())
			{
				captured.emplace(paramIdx, &source);
				return reference;
			}
		}
		if (arenaOffsetParamIndices.count(paramIdx))
			return ResolvedOperand(m_ctx, m_scope, source, m_loc).address(parameterType,
				functionType && functionType->kind() == FunctionType::Kind::DelegateCall).offset;
		std::shared_ptr<awst::Expression> value;
		if (frame && !libraryFrame && parameterType && parameterType->dataStoredIn(DataLocation::CallData))
		{
			auto reference = ResolvedOperand(m_ctx, m_scope, source, m_loc).coordinates();
			if (!reference) throw SizeError("cannot transport this calldata reference across an internal call");
			reference->offset = m_ctx.emitSequencedOperand({}, reference->offset, true, m_loc);
			if (reference->length) reference->length = m_ctx.emitSequencedOperand({}, reference->length, true, m_loc);
			if (reference->data) reference->data = m_ctx.emitSequencedOperand({}, reference->data, true, m_loc);
			// The callee consumes coordinates, not a speculative copy of the
			// referent. In particular, forwarding a forged pointer must not
			// perform bounds checks when the callee only observes its length.
			value = TypeCoercion::makeDefaultValue(paramTypes.at(paramIdx), m_loc);
			references.emplace(paramIdx, std::move(*reference));
		}
		else value = m_ctx.buildExpr(source);
		return finishArgument(std::move(value), source, paramIdx);
	};
	auto values = CallOperands::buildParameters(m_ctx, m_call, m_loc, bindArgument);
	// Every argument ran: read each captured reference now, as the encoding does.
	for (auto const& [paramIdx, source]: captured)
	{
		auto const* sourceType = source->annotation().type;
		bool const storage = sourceType->dataStoredIn(DataLocation::Storage);
		auto& value = values[paramIdx];
		if (arenaOffsetParamIndices.count(paramIdx))
			// The callee holds the parameter in memory: it receives a copy made now.
			value = storage
				? MemoryReference::copyFromStorage(m_ctx, m_scope, std::move(value), sourceType, parameterTypeAt(paramIdx), m_loc)
				: MemoryReference::copyFromMemory(m_ctx, std::move(value), sourceType, parameterTypeAt(paramIdx), m_loc);
		else
			value = finishArgument(storage ? std::move(value)
				: MemoryReference::readArenaValue(m_ctx, std::move(value), sourceType, m_loc), *source, paramIdx);
	}
	std::shared_ptr<awst::Expression> libraryCalldataFrame;
	if (libraryFrame)
	{
		// Delegatecall encodes a new immutable input. Coordinates returned by
		// the library refer to this frame, never the caller's transaction input.
		std::vector<std::pair<std::string, awst::WType const*>> parameters;
		std::map<std::string, Type const*> solTypes;
		for (size_t i = 0; i < values.size(); ++i)
		{
			auto const* type = plan->parameters[i].declaration->type();
			auto value = values[i];
			if (arenaOffsetParamIndices.contains(i)) value = materializeEvmMemoryValue(
				m_ctx.typeMapper, type, m_ctx.typeMapper.map(type), value, m_loc);
			auto const name = awst::makePinned(m_ctx.preEffects(), "__library_arg_", "SolInternalCall.calldata",
				value, m_loc)->name;
			parameters.emplace_back(name, value->wtype);
			solTypes.emplace(name, type);
			bool const narrow = m_ctx.typeMapper.program().narrowCalldata;
			if (type->dataStoredIn(DataLocation::CallData)) references.emplace(i, CalldataReference{type,
				CalldataLocals::offset(name, m_loc, narrow),
				CalldataReference::hasLength(type)
					? CalldataLocals::length(name, m_loc, narrow) : nullptr});
		}
		auto blob = CalldataLocals::blob(m_loc);
		auto saved = m_scope.function && m_scope.function->hasCalldataFrame
			? m_ctx.emitSequencedOperand({}, blob, true, m_loc) : nullptr;
		AssemblyBuilder::prepareCalldata(m_ctx.typeMapper, parameters, solTypes, {}, m_ctx.preEffects(), m_loc, false);
		libraryCalldataFrame = m_ctx.emitSequencedOperand({}, awst::makeReplace3(blob,
			awst::makeZero(m_loc), SelectorSemantics::functionSelector(m_ctx, *functionType,
				SelectorSemantics::buildMethodSelector(m_ctx, _funcDef), m_loc), m_loc), true, m_loc);
		if (saved) m_ctx.preEffects().push_back(awst::makeAssignmentStatement(blob, saved, m_loc));
	}
	// One calldata value in two argument positions (`f(t, t)`): Puya refuses the same mutable variable twice in
	// a call whose callee can hand it back. Calldata is read-only, so the repeated argument is a copy. A memory
	// object in two positions is held by reference (MemoryRepresentation) and is not a mutable variable here.
	auto const sources = SolcFacts::callArguments(m_call);
	std::set<std::string> passed;
	for (size_t i = 0; i < values.size() && i < sources.size(); ++i)
	{
		auto const* variable = dynamic_cast<awst::VarExpression const*>(values[i].get());
		if (!variable || !variable->wtype || variable->wtype->immutable()) continue;
		if (!passed.insert(variable->name).second
			&& sources[i]->annotation().type->dataStoredIn(DataLocation::CallData))
			values[i] = awst::makeCopy(std::move(values[i]), m_loc);
	}
	for (auto& value: values)
		args.push_back({std::nullopt, std::move(value)});
	if (frame)
	{
		if (!libraryFrame && (!m_scope.function || !m_scope.function->hasCalldataFrame))
			throw SizeError("internal calldata consumer has no input frame");
		awst::pushCallArg(args, libraryFrame ? libraryCalldataFrame
			: CalldataLocals::blob(m_loc));
		for (auto const& [pi, reference]: references)
		{
			awst::pushCallArg(args, reference.offset);
			if (CalldataReference::hasLength(reference.type)) awst::pushCallArg(args, reference.length);
			awst::pushCallArg(args, libraryFrame ? libraryCalldataFrame : reference.data);
		}
	}
}

std::shared_ptr<awst::Expression> SolInternalCall::buildSubroutineCall(
	awst::SubroutineTarget _target, FunctionDefinition const* _funcDef)
{
	// Every internal target (the method of a free or library function, a
	// private carrier, a super/base copy) returns callerType, the carriers the
	// consumers of this expression expect; only an ABI entry returns its wire.
	auto const* returnType = m_ctx.typeMapper.functionReturnPlan(*_funcDef).callerType;
	// External fn-ptr params use the profile-selected dual-purpose byte layout;
	// dispatch handles them.

	// The resolver supplied one exact body and target. Its signature and
	// mutation summary must stay paired; never re-resolve only the metadata.
	auto const* functionType = typeAs<FunctionType>(m_call.expression().annotation().type);
	auto const& plan = m_ctx.typeMapper.callBoundaryPlan(*_funcDef);
	// The public ABI remains unchanged; direct Solidity calls use a private
	// implementation carrier when reference results must travel back.
	if (_funcDef->isPartOfExternalInterface()
		&& CallResolver::needsPrivateCarrier(m_ctx, *_funcDef)
		&& functionType && functionType->kind() == FunctionType::Kind::Internal
		&& std::holds_alternative<awst::InstanceMethodTarget>(_target))
		_target = awst::InstanceMethodTarget{CallResolver::baseImplementationName(m_ctx, *_funcDef)};
	auto const* target = std::get_if<awst::InstanceMethodTarget>(&_target);
	bool const abiEntry = _funcDef->isPartOfExternalInterface() && target
		&& target->memberName == CallResolver::resolveMethodName(m_ctx, *_funcDef);
	auto const* emittedReturn = abiEntry
		? m_ctx.typeMapper.functionReturnPlan(*_funcDef).wireType
		: returnType;
	auto call = awst::makeSubroutineCall(std::move(_target), emittedReturn, m_loc);
	buildSequencedArgs(call->args, _funcDef, &call->target);
	if (abiEntry)
		for (size_t pi = 0; pi < plan.parameters.size(); ++pi)
			encodeEntryArgument(plan.parameters[pi], call->args[pi], m_loc);
	return decodeCallResult(std::move(call), returnType, m_loc);
}

std::optional<ResolvedCall> SolInternalCall::stablePointerCall(Expression const& callee, FunctionType const& type)
{
	auto const* identifier = SolcFacts::expressionAs<Identifier>(&callee);
	if (type.kind() != FunctionType::Kind::Internal || !identifier || !SolcFacts::callOptions(m_call.expression()).empty())
		return std::nullopt;
	auto const* declaration = identifier->annotation().referencedDeclaration;
	if (!declaration) return std::nullopt;
	auto const& stable = m_ctx.typeMapper.analysis().stableFunctionPointers;
	auto const found = stable.find(declaration->id());
	if (found == stable.end()) return std::nullopt;
	return CallResolver::resolveFunction(m_ctx, SolcFacts::functionExpression(*found->second));
}

/// What answers the call.
struct SolInternalCall::Callee
{
	enum class Kind
	{
		Function, ///< a subroutine: of the declaration the call names, or of the function a stable pointer holds
		Pointer, ///< a function pointer read at run time
		AtCall, ///< nothing of its own: CallResolver::loweredAtCall
		Unresolved,
	};
	Kind kind = Kind::Unresolved;
	std::optional<ResolvedCall> function; ///< Function
	FunctionType const* pointerType = nullptr; ///< Pointer
	FunctionDefinition const* declaration = nullptr; ///< AtCall
	Expression const* expression = nullptr;
};

SolInternalCall::Callee SolInternalCall::callee()
{
	auto const plan = planCall(m_call);
	Callee out;
	out.expression = plan.callee;
	if (plan.isFunctionPointer && plan.functionType)
	{
		out.function = stablePointerCall(*plan.callee, *plan.functionType);
		out.kind = out.function ? Callee::Kind::Function : Callee::Kind::Pointer;
		out.pointerType = out.function ? nullptr : plan.functionType;
		return out;
	}
	if (plan.declaration && CallResolver::loweredAtCall(m_ctx.typeMapper.analysis(), *plan.declaration))
	{
		out.kind = Callee::Kind::AtCall;
		out.declaration = plan.declaration;
		return out;
	}
	if (!SolcFacts::expressionAs<Identifier>(plan.callee) && !SolcFacts::expressionAs<MemberAccess>(plan.callee))
		return out;
	out.function = CallResolver::resolveFunction(m_ctx, *plan.callee);
	if (out.function) out.kind = Callee::Kind::Function;
	return out;
}

awst::WType const* SolInternalCall::resultCarrier()
{
	auto const answer = callee();
	if (answer.kind == Callee::Kind::Function)
		return m_ctx.typeMapper.functionReturnPlan(*answer.function->funcDef).callerType;
	return answer.kind == Callee::Kind::Pointer && !isExternalFunctionPointer(answer.pointerType)
		? FunctionPointerBuilder::callReturnType(m_ctx, answer.pointerType) : nullptr;
}

std::shared_ptr<awst::Expression> SolInternalCall::buildFunctionPointerCall(
	Expression const& callee, FunctionType const& type)
{
	// Identifier/member/index readers own storage and ARC4 field decoding.
	// Capture effects before emitting either operand group: legacy solc
	// evaluates internal-call arguments before its callee; IR and external
	// calls evaluate the callee first.
	auto pointer = m_ctx.lower(callee);
	auto const* wanted = m_ctx.typeMapper.map(&type);
	if (pointer.value && !awst::structurallyEquivalent(pointer.value->wtype, wanted))
		pointer.value = decodeCallResult(std::move(pointer.value), wanted, m_loc);
	bool const calleeFirst = m_ctx.viaIRSequencing() || isExternalFunctionPointer(&type);
	auto emitPointer = [&]() {
		pointer.value = m_ctx.emitSequencedOperand(std::move(pointer.effects),
			std::move(pointer.value), true, m_loc);
	};
	if (calleeFirst) emitPointer();
	auto callValue = extractCallValue();
	std::vector<awst::CallArg> arguments;
	// Even a plain pointer read can observe a change made by an argument's
	// value expression (not just its queued effects). Finish args first on legacy.
	buildSequencedArgs(arguments, nullptr);
	if (!calleeFirst) emitPointer();
	std::vector<std::shared_ptr<awst::Expression>> values;
	for (auto& argument: arguments)
		values.push_back(std::move(argument.value));
	return FunctionPointerBuilder::buildFunctionPointerCall(
		m_ctx, std::move(pointer.value), &type, std::move(values), m_loc, std::move(callValue));
}

std::shared_ptr<awst::Expression> SolInternalCall::toAwst()
{
	return finishResult(cleanWords(lowerCall()), false);
}

std::shared_ptr<awst::Expression> SolInternalCall::toWordsAwst(bool references)
{
	return finishResult(lowerCall(), references);
}

std::shared_ptr<awst::Expression> SolInternalCall::finishResult(
	std::shared_ptr<awst::Expression> result, bool references)
{
	auto const* type = typeAs<FunctionType>(m_call.expression().annotation().type);
	if (result && type && !references)
		result = materializeReferenceResult(m_ctx.typeMapper, type->returnParameterTypes(), std::move(result), m_loc,
			m_ctx.preEffects());
	// The offsets left are the results too large for one value.
	return libraryReturnData(ownLibraryResults(std::move(result)));
}

std::vector<bool> SolInternalCall::wordResults(ContractContext& ctx, FunctionCall const& call)
{
	return SolInternalCall(ctx, call).resultWords();
}

std::vector<bool> SolInternalCall::resultWords()
{
	auto const* type = typeAs<FunctionType>(m_call.expression().annotation().type);
	std::vector<bool> words(type ? type->returnParameterTypes().size() : 0, false);
	auto const answer = callee();
	if (answer.kind == Callee::Kind::Function)
	{
		auto const& elements = m_ctx.typeMapper.functionReturnPlan(*answer.function->funcDef).callerElements;
		for (size_t i = 0; i < words.size() && i < elements.size(); ++i) words[i] = elements[i].word;
	}
	else if (answer.kind == Callee::Kind::Pointer && !isExternalFunctionPointer(answer.pointerType))
		for (auto i: m_ctx.typeMapper.program().pointerWordPositions(*answer.pointerType, true))
			if (i < words.size()) words[i] = true;
	return words;
}

std::shared_ptr<awst::Expression> SolInternalCall::cleanWords(std::shared_ptr<awst::Expression> result)
{
	auto const* type = typeAs<FunctionType>(m_call.expression().annotation().type);
	if (!result || !type) return result;
	auto const words = resultWords();
	if (std::find(words.begin(), words.end(), true) == words.end()) return result;
	return convertAssemblyWords(m_ctx.typeMapper, type->returnParameterTypes(), words, {}, std::move(result), m_loc,
		m_ctx.preEffects());
}

std::shared_ptr<awst::Expression> SolInternalCall::libraryReturnData(std::shared_ptr<awst::Expression> _result)
{
	// On EVM a public library function runs in a frame of its own: it starts with no return data, and its caller
	// then holds the ABI encoding of its results. Kept only in programs whose assembly reads return data.
	auto const* type = typeAs<FunctionType>(m_call.expression().annotation().type);
	auto& types = m_ctx.typeMapper;
	if (!_result || !type || type->kind() != FunctionType::Kind::DelegateCall || !runsLibraryInPlace(m_call, types)
		|| !ApplicationCall::returnDataRead(types))
		return _result;
	auto& out = m_ctx.preEffects();
	auto const& returns = type->returnParameterTypes();
	// The arguments ran: the library's frame starts here.
	ApplicationCall::setReturnData(types, awst::makeBytesConstant({}, m_loc), m_loc, out);
	if (returns.empty())
	{
		out.push_back(awst::makeExpressionStatement(std::move(_result), m_loc));
		// The frame returns no bytes, whatever a call inside it left.
		ApplicationCall::setReturnData(types, awst::makeBytesConstant({}, m_loc), m_loc, out);
		return awst::makeVoidConstant(m_loc);
	}
	auto result = awst::makePinned(out, "__lib_result_", "SolInternalCall.libraryReturnData", std::move(_result), m_loc);
	// The results as values: a memory result is read from the arena, as a result too large for one value is not.
	auto read = materializeReferenceResult(types, returns, result, m_loc, out);
	auto values = returns.size() == 1 ? std::vector<std::shared_ptr<awst::Expression>>{read} : awst::tupleItems(read, m_loc);
	for (size_t i = 0; i < returns.size(); ++i)
		if (!returns[i]->isValueType() && values[i]->wtype == awst::WType::uint64Type())
		{
			Logger::instance().error("a result of `" + (type->hasDeclaration() ? type->declaration().name()
				: std::string("the library function")) + "` is too large for one AVM "
				"value, so this call cannot leave it as return data for the assembly that reads it; link the library "
				"(--delegatable --delegate-calls --link-library)", m_loc);
			return result;
		}
	ApplicationCall::setReturnData(types, encodeEvmAbi(types, returns, std::move(values), m_loc, out), m_loc, out);
	return result;
}

std::shared_ptr<awst::Expression> SolInternalCall::toReferenceAwst()
{
	return finishResult(cleanWords(lowerCall()), true);
}

bool SolInternalCall::runsLibraryInPlace(FunctionCall const& call, TypeMapper& types)
{
	return SolcFacts::runsLibraryInPlace(call, types.profile().linkedLibraryCalls);
}

std::shared_ptr<awst::Expression> SolInternalCall::ownLibraryResults(std::shared_ptr<awst::Expression> result)
{
	// On EVM the callee of a DELEGATECALL has memory of its own, and the caller decodes each memory result into a
	// fresh object. Here the callee ran in the caller's memory, so each result offset becomes a deep copy, sharing
	// nothing with the callee's objects nor with another result (`return (a, a)` gives two arrays).
	auto const* type = typeAs<FunctionType>(m_call.expression().annotation().type);
	if (!result || !type || !runsLibraryInPlace(m_call, m_ctx.typeMapper)) return result;
	return copyMemoryResults(m_ctx.typeMapper, type->returnParameterTypes(), std::move(result), m_loc, m_ctx.preEffects());
}

bool SolInternalCall::hasReferenceReturns(FunctionCall const& call, TypeMapper& types)
{
	auto const* type = typeAs<FunctionType>(call.expression().annotation().type);
	if (!type) return false;
	bool const internal = type->kind() == FunctionType::Kind::Internal;
	// An in-place library call returns objects of the caller's own (ownLibraryResults): values, except a result
	// that may not fit one value and that the function holds by reference, which is the offset of that object, as
	// solc's caller holds a pointer to the return data it decoded.
	bool const libraryInPlace = !internal && runsLibraryInPlace(call, types);
	if (!internal && !libraryInPlace) return false;
	auto const results = type->returnParameterTypes();
	for (size_t i = 0; i < results.size(); ++i)
	{
		auto const* result = results[i];
		if (result->isValueType()) continue;
		if (internal && (result->dataStoredIn(DataLocation::Memory) || result->dataStoredIn(DataLocation::CallData)))
			return true;
		if (libraryInPlace && libraryResultIsOffset(types, call, i)) return true;
	}
	return false;
}

std::shared_ptr<awst::Expression> SolInternalCall::lowerCall()
{
	auto answer = callee();
	switch (answer.kind)
	{
	case Callee::Kind::Function:
		return buildSubroutineCall(std::move(answer.function->target), answer.function->funcDef);
	case Callee::Kind::Pointer:
		return buildFunctionPointerCall(*answer.expression, *answer.pointerType);
	case Callee::Kind::AtCall:
		// Intrinsics consume source expressions and must precede argument lowering. solc's
		// declaration decides, however the call names it.
		if (auto result = Arc4Stdlib::tryHandleCall(m_ctx, *answer.declaration, m_call, m_loc)) return *result;
		if (auto result = AsaIntrinsics::tryHandleCall(m_ctx, *answer.declaration, m_call, m_loc)) return *result;
		break;
	case Callee::Kind::Unresolved:
		break;
	}
	if (auto const* identifier = SolcFacts::expressionAs<Identifier>(answer.expression))
		throw std::logic_error("internal call: no function resolved for '" + identifier->name() + "'");
	if (auto const* member = SolcFacts::expressionAs<MemberAccess>(answer.expression))
		throw std::logic_error("internal call: no function resolved for member '" + member->memberName() + "'");
	throw std::logic_error("internal call: the callee is not a function pointer, an identifier or a member access");
}

} // namespace puyasol::builder
