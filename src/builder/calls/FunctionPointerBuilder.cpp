/// @file FunctionPointerBuilder.cpp
/// Implements function pointer support — dispatch tables for internal,
/// inner app calls for external.

#include "builder/calls/FunctionPointerBuilder.h"
#include "builder/abi/EvmValueCodec.h"
#include "builder/abi/CallBoundary.h"
#include "builder/avm/ExecutionContext.h"
#include "builder/types/CalldataLocals.h"
#include "builder/solc/SourceAnalysis.h"
#include "builder/solc/FunctionNames.h"
#include "builder/memory/CalldataReference.h"
#include "builder/types/ApplicationTarget.h"
#include "builder/calls/ApplicationCall.h"
#include "builder/calls/DelegateCall.h"
#include "awst/NameGen.h"
#include "builder/avm/EvmFeaturePolicy.h"
#include "builder/abi/SelectorSemantics.h"
#include "builder/solc/SolcFacts.h"
#include "builder/calls/CallResolver.h"
#include "builder/types/FunctionPointerKind.h"
#include "builder/types/TypeMapper.h"
#include "builder/types/TypeCoercion.h"
#include "Logger.h"

#include <algorithm>
#include <cctype>
#include "builder/solc/SolcTypes.h"

namespace puyasol::builder
{

using namespace solidity::frontend;

namespace
{

/// Dispatch subroutine name for a given function type signature.
std::string dispatchName(
	FunctionType const* _funcType)
{
	// One dispatch group per DISTINCT signature: solc's Type::identifier()
	// is canonical and injective (t_uint8 vs t_int8 vs t_address vs
	// t_string_memory_ptr ...), so distinct pointer signatures never merge
	// into one group.
	auto typeTag = [](Type const* t) -> std::string {
		std::string id = t->identifier();
		for (auto& c: id)
			if (!std::isalnum(static_cast<unsigned char>(c)) && c != '_')
				c = '_';
		return id;
	};
	std::string name = "__funcptr_dispatch";
	if (_funcType->kind() == FunctionType::Kind::Internal) name += "_internal";
	for (auto const* pt : _funcType->parameterTypes())
		name += "_" + typeTag(pt);
	name += "_ret";
	for (auto const* rt : _funcType->returnParameterTypes())
		name += "_" + typeTag(rt);
	return name;
}


awst::WType const* computeReturnType(ContractContext& ctx, FunctionType const* type)
{
	if (type->returnParameterTypes().empty()) return awst::WType::voidType();
	auto const& returns = type->returnParameterTypes();
	auto const pointers = ctx.typeMapper.program().pointerMemoryPositions(*type, true);
	auto const words = ctx.typeMapper.program().pointerWordPositions(*type, true);
	auto representation = [&](size_t i) {
		auto const* result = returns[i];
		if (type->kind() == FunctionType::Kind::Internal && result->dataStoredIn(DataLocation::CallData))
			return calldataReferenceType(ctx.typeMapper.program().narrowCalldata);
		return pointers.contains(i) ? awst::WType::uint64Type()
			: words.contains(i) ? awst::WType::biguintType() : ctx.typeMapper.mapCarrier(result);
	};
	if (returns.size() == 1) return representation(0);
	std::vector<awst::WType const*> components;
	for (size_t i = 0; i < returns.size(); ++i) components.push_back(representation(i));
	return ctx.typeMapper.createType<awst::WTuple>(std::move(components));
}

/// External pointer layout: appId[8] ++ Solidity selector[4] (--evm-selectors
/// only) ++ ARC4 route selector[4]. A missing receiver is this application.
std::shared_ptr<awst::Expression> packExternalPointer(
	ContractContext& _ctx, awst::WType const* _pointerType, std::shared_ptr<awst::Expression> _receiverAddress,
	FunctionType const* _externalType, std::string const& _arc4Signature, awst::SourceLocation const& _loc)
{
	auto routeSelector = awst::makeMethodConstant(_arc4Signature, awst::WType::bytesType(), _loc);
	std::shared_ptr<awst::Expression> left = awst::makeItob(_receiverAddress
		? ApplicationTarget::pointerId(_ctx.typeMapper.profile(), std::move(_receiverAddress), _loc)
		: ExecutionContext::appId(_ctx.typeMapper.program(), _loc), _loc);
	if (_ctx.typeMapper.profile().evmSelectors)
		left = awst::makeConcat(std::move(left),
			builder::SelectorSemantics::functionSelector(_ctx, *_externalType, _arc4Signature, _loc), _loc);
	return awst::makeIntrinsicCall("concat", _pointerType, _loc, {std::move(left), std::move(routeSelector)});
}

// ── Register a function as a pointer target ──

unsigned registerTarget(
	ContractContext& _ctx,
	FunctionDefinition const* _funcDef,
	FunctionType const* _funcType)
{
	auto& registry = _ctx.functionPointers;
	auto const id = _funcDef->id();
	// A private carrier's base implementation is the target; nameTargets names it.
	if (!_ctx.baseImplementationIds.count(id)
		&& _funcType->kind() == FunctionType::Kind::Internal
		&& CallResolver::needsPrivateCarrier(_ctx, *_funcDef))
		CallResolver::baseImplementationName(_ctx, *_funcDef);
	if (auto found = registry.targets.find(id); found != registry.targets.end())
		return found->second.id;
	auto pointerId = registry.nextId++;
	// nameTargets names the entry.
	registry.targets.emplace(id, FuncPtrEntry{"", pointerId, _funcType, _funcDef});
	return pointerId;
}

/// Whether a dispatch of the signature `_type` reaches the target.
bool sameSignature(FunctionType const& _type, FuncPtrEntry const& _entry)
{
	return _type.hasEqualParameterTypes(*_entry.funcType) && _type.hasEqualReturnTypes(*_entry.funcType);
}

/// A target a dispatch of this program reaches whose function the contract overrides. The function has
/// no method of its own: its body is its base implementation.
bool needsBaseImplementation(ContractContext const& _ctx, FuncPtrEntry const& _entry)
{
	auto const& needed = _ctx.functionPointers.neededDispatches;
	if (std::none_of(needed.begin(), needed.end(),
		[&](auto const& _dispatch) { return sameSignature(*_dispatch.second, _entry); }))
		return false;
	auto const* resolved = SolcFacts::resolveVirtualIn(*_entry.funcDef, _ctx.currentContract);
	return resolved && resolved != _entry.funcDef;
}

} // namespace


void FunctionPointerBuilder::requestOverriddenTargets(ContractContext& _ctx)
{
	for (auto const& [id, entry]: _ctx.functionPointers.targets)
		if (needsBaseImplementation(_ctx, entry))
			CallResolver::baseImplementationName(_ctx, *entry.funcDef);
}

void FunctionPointerBuilder::nameTargets(ContractContext& _ctx)
{
	for (auto& [id, entry] : _ctx.functionPointers.targets)
	{
		if (_ctx.baseImplementationIds.count(id))
		{
			entry.name = CallResolver::baseImplementationName(_ctx, *entry.funcDef);
			continue;
		}
		solAssert(!needsBaseImplementation(_ctx, entry), "pointer target without its base implementation");
		if (auto target = CallResolver::libraryOrFreeTarget(_ctx, *entry.funcDef))
		{
			entry.name = target->memberName;
			continue;
		}
		// This program's method: an entry kept from the deployed program does not keep that program's name.
		auto symbol = functionSymbol(*entry.funcDef);
		entry.name = symbol ? *symbol : CallResolver::resolveMethodName(_ctx, *entry.funcDef);
	}
}

// ── Build a reference to a function (taking its "address") ──

std::shared_ptr<awst::Expression> FunctionPointerBuilder::buildFunctionReference(
	ContractContext& _ctx,
	FunctionDefinition const* _funcDef,
	awst::SourceLocation const& _loc,
	FunctionType const* _callerFuncType,
	std::shared_ptr<awst::Expression> _receiverAddress)
{
	solAssert(_funcDef, "function reference without a definition");

	// `this.f` carries this application's id; `C(addr).f` the receiver's.
	if (isExternalFunctionPointer(_callerFuncType))
		return packExternalPointer(_ctx, _ctx.typeMapper.map(_callerFuncType), std::move(_receiverAddress),
			_callerFuncType, SelectorSemantics::buildMethodSelector(_ctx, _funcDef), _loc);

	// Internal references to the same concrete implementation share an ID.
	return awst::makeIntegerConstant(registerTarget(_ctx, _funcDef, _callerFuncType), _loc);
}

std::shared_ptr<awst::Expression> FunctionPointerBuilder::buildGetterReference(
	ContractContext& _ctx,
	VariableDeclaration const& _var,
	FunctionType const& _getterType,
	awst::SourceLocation const& _loc,
	std::shared_ptr<awst::Expression> _receiverAddress)
{
	return packExternalPointer(_ctx, _ctx.typeMapper.map(&_getterType), std::move(_receiverAddress),
		&_getterType, SelectorSemantics::buildMethodSelector(_ctx, _var.name(), _getterType), _loc);
}

std::shared_ptr<awst::Expression> FunctionPointerBuilder::receiverAddress(
	ContractContext& _ctx, MemberAccess const& _member)
{
	auto const& base = _member.expression();
	if (SolcFacts::isThis(base))
		return nullptr;
	// `C(address(0x1234)).f` — the inner argument carries the address bytes.
	if (auto const* call = SolcFacts::expressionAs<FunctionCall>(&base);
		call && call->annotation().kind.set()
		&& *call->annotation().kind == FunctionCallKind::TypeConversion && call->arguments().size() == 1)
		if (auto address = _ctx.buildExpr(*call->arguments()[0]))
			return address;
	return _ctx.buildExpr(base);
}

awst::WType const* FunctionPointerBuilder::callReturnType(ContractContext& _ctx, FunctionType const* _funcType)
{
	return computeReturnType(_ctx, _funcType);
}

// ── Build a call through a function pointer ──

std::shared_ptr<awst::Expression> FunctionPointerBuilder::buildFunctionPointerCall(
	ContractContext& _ctx,
	std::shared_ptr<awst::Expression> _ptrExpr,
	FunctionType const* _funcType,
	std::vector<std::shared_ptr<awst::Expression>> _args,
	awst::SourceLocation const& _loc,
	std::shared_ptr<awst::Expression> _callValue)
{
	bool isExternal = isExternalFunctionPointer(_funcType);
	bool const evmContractAbi =
		_ctx.typeMapper.profile().contractAbi == ContractAbi::Evm;

	if (isExternal)
	{
		// The pointer expression is sliced repeatedly below: pin it so a
		// side-effecting pointer source evaluates once.
		_ptrExpr = awst::makeEvalOnce(std::move(_ptrExpr), _loc);
		auto& types = _ctx.typeMapper;
		auto& out = _ctx.preEffects();
		auto appId = [&] { return awst::makeBtoi(awst::makeExtract(_ptrExpr, 0, 8, _loc), _loc); };
		auto const routeSelectorOffset = evmContractAbi
			? static_cast<int>(externalFunctionPointerSoliditySelectorOffset)
			: static_cast<int>(externalFunctionPointerRouteSelectorOffset(types.profile()));
		auto args = ApplicationCall::encodeArguments(types, awst::makeExtract(_ptrExpr, routeSelectorOffset, 4, _loc),
			_funcType->parameterTypes(), _args, _loc, out);
		auto const& returns = _funcType->returnParameterTypes();
		auto foreignCall = [&](std::shared_ptr<awst::Expression> arguments, ApplicationCall::Statements& body) {
			return ApplicationCall::submitWithValue(types, awst::makeAsApplication(appId(), _loc),
				std::move(arguments), _callValue, _loc, body, !returns.empty());
		};
		std::shared_ptr<awst::Expression> payload;
		// A copy of this program works on its boxes: it must make copies and publish the program they run.
		if (!(types.program().delegateCalls && types.program().published))
			payload = foreignCall(std::move(args), out);
		else
		{
			// A pointer to this contract runs as a CALL through a copy of its
			// program (a self-call); any other target is an inner app call.
			auto pin = [&](char const* tag, std::shared_ptr<awst::Expression> value) {
				return awst::makePinned(out, tag, "FunctionPointerBuilder.local", std::move(value), _loc);
			};
			args = pin("__fnptr_args_", std::move(args));
			bool const zeroValue = DelegateCall::isZeroValue(_callValue);
			if (_callValue) _callValue = pin("__fnptr_value_", std::move(_callValue));
			auto result = awst::Local::fresh("__fnptr_return_", "FunctionPointerBuilder.local", awst::WType::bytesType()).at(_loc);
			auto route = awst::makeIfElse(awst::makeNumericCompare(appId(), awst::NumericComparison::Eq,
				ExecutionContext::appId(types.program(), _loc), _loc), awst::makeBlock(_loc), awst::makeBlock(_loc), _loc);
			auto& self = route->ifBranch->body;
			auto value = zeroValue ? awst::makeZero(_loc) : IntCoercion::checkedAmountToUint64(self, _callValue, _loc);
			self.push_back(awst::makeAssignmentStatement(result, DelegateCall::submitSelf(types, args,
				DelegateCall::Frame{std::move(value)}, !returns.empty(), _loc, self), _loc));
			auto& foreign = route->elseBranch->body;
			foreign.push_back(awst::makeAssignmentStatement(result, foreignCall(args, foreign), _loc));
			out.push_back(std::move(route));
			payload = result;
		}
		if (returns.empty())
		{
			out.push_back(awst::makeExpressionStatement(std::move(payload), _loc));
			return awst::makeVoidConstant(_loc);
		}
		return decodeExternalCallResult(types, std::move(payload), returns, _loc, out);
	}

	// Internal: dispatch by id.
	std::string dname = dispatchName(_funcType);
	_ctx.functionPointers.neededDispatches[dname] = _funcType;
	auto call = awst::makeSubroutineCall(awst::InstanceMethodTarget{dname}, computeReturnType(_ctx, _funcType), _loc, {
		{std::nullopt, std::move(_ptrExpr)}});
	for (auto const& arg: _args) awst::pushCallArg(call->args, arg);
	return call;
}

// ── Generate dispatch subroutines ──

namespace dispatch_detail
{

/// Group registered targets by dispatch signature. A target in a contract
/// outside this one's hierarchy that is not a library is dropped; signatures
/// demanded by call sites but with no surviving targets keep an EMPTY group
/// (the dispatch subroutine must still exist so references resolve).
std::map<std::string, std::vector<FuncPtrEntry const*>> collectDispatchGroups(
	FunctionPointerRegistry const& _registry, ContractDefinition const& _contract)
{
	std::map<std::string, std::vector<FuncPtrEntry const*>> groups;
	for (auto const& [key, entry] : _registry.targets)
	{
		// Taking a function's address does not require a dispatcher. A dynamic
		// (internal pointer) call records the signature in neededDispatches.
		// Use solc's declaration identity and C3 hierarchy, not parsed cref or
		// short-name equality. Inherited public targets belong to this host too.
		auto const* fdContract = entry.funcDef->annotation().contract;
		auto const& bases = _contract.annotation().linearizedBaseContracts;
		bool const inHierarchy = std::find(bases.begin(), bases.end(), fdContract) != bases.end();
		if (fdContract && !inHierarchy && !fdContract->isLibrary())
			continue;
		for (auto const& [dname, type]: _registry.neededDispatches)
			if (sameSignature(*type, entry))
				groups[dname].push_back(&entry);
	}
	// Ensure needed signatures have entries, even if empty.
	for (auto const& [dname, funcType] : _registry.neededDispatches)
		groups.try_emplace(dname);
	return groups;
}

/// Method skeleton: native return type + (__funcptr_id, params).
awst::ContractMethod buildDispatchSignature(
	ContractContext& _ctx,
	std::string const& _cref,
	std::string const& _dname,
	FunctionType const* _funcType,
	awst::SourceLocation const& _loc)
{
	// Return type: the SAME native mapping the call site uses
	// (computeReturnType — single native type or WTuple for multi).
	// Public targets return WIRE-encoded values — the per-entry body
	// adapts them back to the native return.
	// Args: __funcptr_id first, then function params.
	auto dispatch = awst::ContractMethod(_cref, _dname,
		computeReturnType(_ctx, _funcType),
		{{"__funcptr_id", awst::WType::uint64Type(), _loc}}, _loc);
	auto const pointers = _ctx.typeMapper.program().pointerMemoryPositions(*_funcType, false);
	auto const words = _ctx.typeMapper.program().pointerWordPositions(*_funcType, false);
	for (size_t i = 0; i < _funcType->parameterTypes().size(); ++i)
	{
		// The SAME native mapping the call site coerces to.
		dispatch.args.emplace_back(
			"__arg" + std::to_string(i),
			pointers.contains(i) ? awst::WType::uint64Type()
				: words.contains(i) ? awst::WType::biguintType()
				: _ctx.typeMapper.mapCarrier(_funcType->parameterTypes()[i]), _loc);
	}
	if (_ctx.typeMapper.program().pointerNeedsCalldata(*_funcType))
	{
		auto const* coordinate = CalldataLocals::coordinateType(_ctx.typeMapper.program().narrowCalldata);
		dispatch.args.emplace_back(CalldataLocals::blobName(), awst::WType::bytesType(), _loc);
		for (size_t i = 0; i < _funcType->parameterTypes().size(); ++i)
			if (auto const* type = _funcType->parameterTypes()[i]; type->dataStoredIn(DataLocation::CallData))
			{
				dispatch.args.emplace_back(CalldataLocals::offsetName(std::to_string(i)), coordinate, _loc);
				if (CalldataReference::hasLength(type))
					dispatch.args.emplace_back(CalldataLocals::lengthName(std::to_string(i)), coordinate, _loc);
				dispatch.args.emplace_back(CalldataLocals::dataName(std::to_string(i)), awst::WType::bytesType(), _loc);
			}
	}
	return dispatch;
}

/// Innermost else of the id chain: EVM reverts with Panic(0x51) for an
/// invalid/uninitialized internal function pointer — log that payload before
/// the assert so the revert-data oracle sees identical bytes (same
/// log-then-err convention as require/assert, RevertBlob.h).
std::shared_ptr<awst::Block> buildInvalidPointerBlock(
	awst::SourceLocation const& _loc)
{
	return awst::makeBlock(_loc, {awst::makeLogStatement(awst::makeBytesConstant(panicRevertBlobBytes(0x51), _loc), _loc),
		awst::makeAssertStatement(awst::makeFalse(_loc), _loc, "invalid function pointer")});
}

/// One `__funcptr_id == N` arm: target call with per-param coercion, and the
/// wire→native return adaptation for PUBLIC targets (whose returns are
/// build-time wire-encoded).
std::shared_ptr<awst::Block> buildDispatchEntryArm(
	ContractContext& _ctx,
	FuncPtrEntry const* entry,
	FunctionType const* funcType,
	awst::ContractMethod const& dispatch,
	awst::ContractMethod const* targetMethod,
	awst::SourceLocation const& _loc)
{
	auto ifBlock = awst::makeBlock(_loc);
	{
		awst::SubroutineTarget target = awst::InstanceMethodTarget{entry->name};
		auto call = awst::makeSubroutineCall(
			std::move(target), targetMethod ? targetMethod->returnType : dispatch.returnType, _loc);

		// ABI wrappers move routing config off this internally callable wire body.
		bool const isPublic = targetMethod
			&& entry->funcDef->isPartOfExternalInterface()
			&& entry->name == CallResolver::resolveMethodName(_ctx, *entry->funcDef);
		auto const& plan = _ctx.typeMapper.callBoundaryPlan(*entry->funcDef);
		// The dispatch passes the whole word where a target takes it; a target that takes the value gets its clean
		// value.
		auto const words = _ctx.typeMapper.program().pointerWordPositions(*funcType, false);
		for (size_t i = 0; i < funcType->parameterTypes().size(); ++i)
		{
			awst::CallArg arg;
			arg.value = awst::makeVarExpression("__arg" + std::to_string(i), dispatch.args[i + 1].wtype, _loc);
			auto const* sourceType = funcType->parameterTypes()[i];
			if (_ctx.typeMapper.program().pointerNeedsCalldata(*funcType)
				&& sourceType->dataStoredIn(DataLocation::CallData) && !plan.calldataFrame)
			{
				auto materialized = _ctx.lowerOperand([&] {
					bool const narrow = _ctx.typeMapper.program().narrowCalldata;
					CalldataReference reference{sourceType, CalldataLocals::offset(std::to_string(i), _loc, narrow), nullptr,
						CalldataLocals::data(std::to_string(i), _loc)};
					if (CalldataReference::hasLength(sourceType))
						reference.length = CalldataLocals::length(std::to_string(i), _loc, narrow);
					return reference.read(_ctx, _loc);
				});
				for (auto& effect: materialized.effects.pre) ifBlock->body.push_back(std::move(effect));
				arg.value = std::move(materialized.value);
			}
			auto const& parameter = plan.parameters.at(i);
			if (words.contains(i) && !parameter.word)
				arg.value = convertAssemblyWords(_ctx.typeMapper, {sourceType}, {true}, {}, std::move(arg.value), _loc,
					ifBlock->body);
			if (isPublic) encodeEntryArgument(parameter, arg, _loc);
			else
			{
				arg.name = parameter.name;
				arg.value = TypeCoercion::coerceForAssignment(std::move(arg.value), parameter.type, _loc);
			}
			if (targetMethod)
				arg.name = targetMethod->args.at(i).name;
			call->args.push_back(std::move(arg));
		}
		if (plan.calldataFrame && !isPublic)
			for (size_t i = funcType->parameterTypes().size() + 1; i < dispatch.args.size(); ++i)
				awst::pushCallArg(call->args, awst::makeVarExpression(dispatch.args[i].name, dispatch.args[i].wtype, _loc));

		std::shared_ptr<awst::Expression> result = std::move(call);
		// The dispatch returns the whole word where a target returns it; the word of a target's value is clean.
		auto const resultWords = _ctx.typeMapper.program().pointerWordPositions(*funcType, true);
		if (!resultWords.empty())
		{
			auto const& returnPlan = _ctx.typeMapper.functionReturnPlan(*entry->funcDef);
			if (isPublic) result = decodeCallResult(std::move(result), returnPlan.callerType, _loc);
			std::vector<bool> from, to;
			for (size_t i = 0; i < funcType->returnParameterTypes().size(); ++i)
			{
				from.push_back(!isPublic && i < returnPlan.callerElements.size() && returnPlan.callerElements[i].word);
				to.push_back(resultWords.contains(i));
			}
			result = convertAssemblyWords(_ctx.typeMapper, funcType->returnParameterTypes(), from, to,
				std::move(result), _loc, ifBlock->body);
		}
		if (dispatch.returnType != awst::WType::voidType())
			ifBlock->body.push_back(awst::makeReturnStatement(
				decodeCallResult(std::move(result), dispatch.returnType, _loc), _loc));
		else
		{
			ifBlock->body.push_back(awst::makeExpressionStatement(std::move(result), _loc));
			ifBlock->body.push_back(awst::makeReturnStatement(nullptr, _loc));
		}
	}
	return ifBlock;
}

} // namespace dispatch_detail

std::vector<awst::ContractMethod> FunctionPointerBuilder::generateDispatchMethods(
	ContractContext& _ctx,
	std::string const& _cref,
	awst::SourceLocation const& _loc,
	std::vector<awst::ContractMethod> const& _existingMethods)
{
	using namespace dispatch_detail;
	std::vector<awst::ContractMethod> methods;
	auto const& registry = _ctx.functionPointers;

	if (registry.neededDispatches.empty())
		return methods;

	auto groups = collectDispatchGroups(registry, _ctx.currentContract);

	for (auto const& [dname, entries] : groups)
	{
		auto const* funcType = registry.neededDispatches.at(dname);

		auto dispatch = buildDispatchSignature(_ctx, _cref, dname, funcType, _loc);

		auto body = awst::makeBlock(_loc);

		// One arm per id; the default is Panic(0x51) + assert for an invalid id.
		auto switchNode = std::make_shared<awst::Switch>();
		switchNode->sourceLocation = _loc;
		switchNode->value = awst::makeVarExpression("__funcptr_id", awst::WType::uint64Type(), _loc);
		switchNode->defaultCase = buildInvalidPointerBlock(_loc);

		for (auto const* entry : entries)
		{
			// Ground-truth return type for wire adaptation: the target's
			// translated ContractMethod (public returns are wire-encoded).
			awst::ContractMethod const* targetMethod = nullptr;
			if (auto m = std::find_if(_existingMethods.begin(), _existingMethods.end(),
				[&](auto const& _m) { return _m.memberName == entry->name; }); m != _existingMethods.end())
				targetMethod = &*m;
			switchNode->cases.emplace_back(awst::makeIntegerConstant(entry->id, _loc),
				buildDispatchEntryArm(_ctx, entry, funcType, dispatch, targetMethod, _loc));
		}
		if (switchNode->cases.empty())
			for (auto& stmt: switchNode->defaultCase->body) body->body.push_back(std::move(stmt));
		else
			body->body.push_back(std::move(switchNode));

		dispatch.body = body;
		methods.push_back(std::move(dispatch));
	}

	return methods;
}

} // namespace puyasol::builder
