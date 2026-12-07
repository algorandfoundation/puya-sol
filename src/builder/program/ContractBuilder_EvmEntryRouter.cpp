#include "builder/program/ContractBuilder.h"
#include "awst/AWSTSerializer.h"
#include "builder/avm/ReentryOverlay.h"
#include "builder/avm/ExecutionContext.h"
#include "builder/avm/XchainAccounts.h"

#include "builder/router/RouterConditions.h"
#include "builder/router/SelectorRouter.h"

#include "Logger.h"
#include "builder/solc/SourceAnalysis.h"
#include "builder/avm/BuildArtifacts.h"
#include "builder/solc/SolcFacts.h"
#include "builder/abi/EvmAbiDecode.h"
#include "builder/router/LifecycleRoutes.h"
#include "builder/calls/ApplicationCall.h"

#include <algorithm>
#include <libsolutil/CommonData.h>
#include "builder/abi/EvmAbiEncode.h"
#include "builder/memory/EvmMemoryCodec.h"
#include "builder/abi/EvmValueCodec.h"
#include "builder/abi/SelectorSemantics.h"
#include "builder/solc/FunctionNames.h"
#include "builder/types/TypeMapper.h"
#include "builder/solc/SolcTypes.h"
#include "builder/storage/slot/SlotHandleAccess.h"
#include "builder/types/CalldataLocals.h"
#include "builder/types/TypeCoercion.h"
#include "AvmLimits.h"

#include <libsolidity/ast/AST.h>

#include <functional>

namespace puyasol::builder
{
using namespace solidity::frontend;

namespace
{
std::string methodNameFor(
	FunctionType const& function, OverloadedNamesSet const& overloaded)
{
	if (!function.hasDeclaration())
		return {};
	if (auto const* definition =
			dynamic_cast<FunctionDefinition const*>(&function.declaration()))
		return overloadedName(*definition, overloaded.count(definition->name()) > 0);
	if (auto const* variable =
			dynamic_cast<VariableDeclaration const*>(&function.declaration()))
		return variable->name();
	return {};
}

awst::ContractMethod* findMethod(awst::Contract& contract, std::string const& name)
{
	for (auto& method: contract.methods)
		if (method.memberName == name)
			return &method;
	return nullptr;
}

struct EvmRoute
{
	FunctionType const* function = nullptr; ///< null for a lifecycle route
	size_t methodIndex = 0;
	std::vector<uint8_t> selector;
	/// A lifecycle route's declared parameter types (no returns; value accepted).
	std::vector<Type const*> lifecycleParameters{};
	/// Why EVM calldata cannot reach the method (collectEvmRoutes): the arm fails the call with it.
	std::string rejection{};
	std::vector<Type const*> parameterTypes() const
	{
		return function ? SolcFacts::abiTypes(function->parameterTypes()) : lifecycleParameters;
	}
	/// A route without solc's callvalue check: a lifecycle route (a payable constructor's funding), a payable
	/// function, or a library's.
	bool acceptsValue() const
	{
		auto const* definition = function && function->hasDeclaration()
			? dynamic_cast<FunctionDefinition const*>(&function->declaration()) : nullptr;
		return !function || function->isPayable() || (definition && definition->annotation().contract->isLibrary());
	}
	std::vector<Type const*> returnTypes() const
	{
		return function ? SolcFacts::abiTypes(function->returnParameterTypes()) : std::vector<Type const*>{};
	}
};

/// The EVM routes of the lifecycle methods a deferred constructor synthesised
/// (`__postInit`, `__provisionChildProg`): the arm switch
/// dispatches them like any Solidity route, so no ARC-4 router remains.
std::vector<EvmRoute> collectLifecycleRoutes(
	ContractDefinition const& contractDefinition, awst::Contract const& contract)
{
	std::vector<EvmRoute> routes;
	for (size_t i = 0; i < contract.methods.size(); ++i)
	{
		auto const lifecycle = lifecycleRoute(contract.methods[i].memberName);
		if (!lifecycle || !contract.methods[i].arc4MethodConfig) continue;
		EvmRoute route;
		route.methodIndex = i;
		route.lifecycleParameters = lifecycleParameterTypes(*lifecycle, contractDefinition.constructor());
		route.selector = lifecycleSelector(*lifecycle, route.lifecycleParameters);
		routes.push_back(std::move(route));
	}
	return routes;
}

/// Collect one EVM route per external Solidity function. The EVM profile has
/// no other transport: a method no route can serve is an error. The ARC-4
/// profile mounts the routes next to its native router (`quiet`): such a
/// method's route rejects the call, as no other handler may answer its
/// selector, and its ARC-4 route still serves it.
std::vector<EvmRoute> collectEvmRoutes(
	ContractDefinition const& contractDefinition,
	awst::Contract& contract,
	OverloadedNamesSet const& overloadedNames,
	awst::SourceLocation const& loc,
	bool quiet)
{
	std::vector<EvmRoute> routes;
	for (auto const& [_, function]: contractDefinition.interfaceFunctionList(true))
	{
		if (!function)
			continue;
		auto name = methodNameFor(*function, overloadedNames);
		auto* method = findMethod(contract, name);
		EvmRoute route{function, method ? static_cast<size_t>(method - contract.methods.data()) : 0,
			SolcFacts::externalSelector(*function)};
		auto const rejected = [&](std::string const& reason) {
			route.rejection = "no EVM calldata route for " + function->externalSignature() + ": " + reason;
			routes.push_back(std::move(route));
		};
		if (!method)
		{
			if (!quiet)
				Logger::instance().error(
					"cannot build EVM entry route for Solidity function '"
						+ function->externalSignature() + "': generated method '"
						+ name + "' was not found", loc);
			else rejected("its method was not built");
			continue;
		}
		if (!canRoundTripEvmAbi(SolcFacts::abiTypes(function->parameterTypes()))
			|| !canRoundTripEvmAbi(SolcFacts::abiTypes(function->returnParameterTypes())))
		{
			if (!quiet)
				Logger::instance().error(
					"Solidity ABI entry route contains a type unsupported by the "
					"canonical recursive codec: " + function->externalSignature(), loc);
			else rejected("a parameter or result type has no EVM ABI encoding");
			continue;
		}
		// canRoundTripEvmAbi answers the TYPE question. An ARC-4 profile external
		// function pointer names its target's ARC-4 route, which its EVM ABI word
		// (address and Solidity selector) does not carry.
		if (quiet)
		{
			std::function<bool(Type const*)> needsEvmSelectors =
				[&](Type const* type) -> bool {
					if (auto const* fn = typeAs<FunctionType>(type))
						return fn->kind() == FunctionType::Kind::External;
					if (auto const* arr = typeAs<ArrayType>(type))
						return needsEvmSelectors(arr->baseType());
					auto const* st = typeAs<StructType>(type);
					return st && std::ranges::any_of(st->structDefinition().members(),
						[&](auto const& member) { return needsEvmSelectors(member->type()); });
				};
			if (std::ranges::any_of(function->parameterTypes(), needsEvmSelectors)
				|| std::ranges::any_of(function->returnParameterTypes(), needsEvmSelectors))
			{
				rejected("an external function pointer has no EVM ABI form in the ARC-4 profile");
				continue;
			}
		}
		routes.push_back(std::move(route));
	}
	return routes;
}

/// Group key for a route's return tail. Routes share a tail when their results
/// encode alike (layoutKey, the key of the codec's shared helpers) and the
/// tail takes their values: one wire type, or tuples of the same items under
/// other names (buildEvmArmBody). The canonical names lead, ordering the tails.
std::string evmRetTailKey(EvmRoute const& route, awst::Contract const& contract)
{
	std::string key;
	for (auto const* type: route.returnTypes())
		key += type->canonicalName() + ",";
	auto const* wire = contract.methods.at(route.methodIndex).returnType;
	key += "#" + wire->name();
	for (auto const* type: route.returnTypes())
		key += "#" + layoutKey(type);
	auto form = awst::serializeWType(wire);
	form.erase("names");
	return key + "#" + form.dump();
}

/// The encode+log tails (`__evm_ret<i>`): each arm's EVM-encode + carrier-log
/// epilogue, once per key (evmRetTailKey). Puya inlines
/// the tail of a shape that one route returns. The arm keeps its own
/// `return 1` (program exit).
std::map<std::string, std::string> synthesizeEvmReturnTails(
	TypeMapper& typeMapper,
	awst::Contract& contract,
	std::vector<EvmRoute> const& routes,
	awst::SourceLocation const& loc)
{
	struct TailSpec
	{
		std::vector<Type const*> returnTypes;
		awst::WType const* retW = nullptr;
	};
	// The first route of a shape declares its tail.
	std::map<std::string, TailSpec> groups;
	for (auto const& route: routes)
		if (route.rejection.empty())
			groups.try_emplace(evmRetTailKey(route, contract),
				TailSpec{route.returnTypes(), contract.methods.at(route.methodIndex).returnType});

	std::map<std::string, std::string> tailByKey;
	int index = 0;
	for (auto& [key, spec]: groups)
	{
		if (spec.returnTypes.empty())
			continue;
		std::string name = "__evm_ret" + std::to_string(index++);
		// A route names one of the methods, so there is a first one.
		auto sub = awst::ContractMethod(
			contract.methods.front().cref, name, awst::WType::voidType(), {}, loc);
		auto body = sub.body;
		std::vector<std::shared_ptr<awst::Expression>> returnValues;
		sub.args.emplace_back("__v", spec.retW, loc);
		auto v = [&]() {
			return awst::makeVarExpression("__v", spec.retW, loc);
		};
		if (spec.returnTypes.size() == 1)
			returnValues.push_back(v());
		else
		{
			auto const* tuple = wtypeAs<awst::WTuple>(spec.retW);
			solAssert(tuple, "a route with several return values returns a tuple");
			for (size_t i = 0; i < spec.returnTypes.size(); ++i)
				returnValues.push_back(awst::makeTupleItem(
					v(), static_cast<int>(i), tuple->types()[i], loc));
		}
		auto encoded = encodeEvmAbi(
			typeMapper, spec.returnTypes, std::move(returnValues), loc,
			body->body);
		// A library's result goes back to a linked call in this log, which holds at most 1,024 bytes with its
		// 4-byte prefix. A size known only now is checked here; one known to be over is refused at the call.
		if (typeMapper.program().contract().isLibrary()
			&& std::any_of(spec.returnTypes.begin(), spec.returnTypes.end(),
				[](Type const* _type) { return _type->isDynamicallyEncoded(); }))
		{
			encoded = awst::makePinned(body->body, "__evm_ret_data_", "ContractBuilder.evmReturnTail",
				std::move(encoded), loc);
			body->body.push_back(awst::makeAssertStatement(awst::makeNumericCompare(awst::makeLen(encoded, loc),
				awst::NumericComparison::Lte, awst::makeIntegerConstant(uint64_t{avm::maxLogSize - 4}, loc), loc), loc,
				"a library result over 1,020 bytes cannot return from a linked library call: a call logs at most "
				"1,024 bytes"));
		}
		body->body.push_back(awst::makeArc4ReturnLog(std::move(encoded), loc));
		body->body.push_back(awst::makeReturnStatement(nullptr, loc));
		contract.methods.push_back(std::move(sub));
		tailByKey[key] = name;
	}
	return tailByKey;
}

/// One EVM route's arm BODY (non-payable check, calldata decode, dispatch,
/// return encode + log), shared by the EVM entry profile and the ARC-4
/// profile's compatibility alias mount. The transaction-shape/selector guards
/// live in the shared arm SWITCH below.
std::shared_ptr<awst::Block> buildEvmArmBody(
	TypeMapper& typeMapper,
	awst::Contract const& contract,
	EvmRoute const& route,
	std::map<std::string, std::string> const& retTails,
	awst::SourceLocation const& loc,
	bool hoistedGuard)
{
	auto body = awst::makeBlock(loc);
	if (!route.rejection.empty())
	{
		body->body.push_back(awst::makeAssertStatement(awst::makeFalse(loc), loc, route.rejection));
		return body;
	}
	// Library storage references arrive as slots; the callee binds its handle.
	auto const paramTypes = route.parameterTypes();
	auto const returnTypes = route.returnTypes();
	// With the guard hoisted before the switch no arm repeats it.
	if (!hoistedGuard && !route.acceptsValue())
		body->body.push_back(makeNonPayableCall(typeMapper, loc));

	// A method taking the calldata frame (CallBoundaryPlan::entryFrame) gets
	// its calldata parameters as coordinates: solc checks only their offsets
	// and lengths at entry, their contents on access.
	auto const& target = contract.methods.at(route.methodIndex);
	bool const entryFrame = route.function && std::any_of(target.args.begin(), target.args.end(),
		[](auto const& arg) { return arg.name == CalldataLocals::blobName(); });
	std::set<size_t> lazy;
	std::vector<uint64_t> positions;
	uint64_t headSize = 0;
	for (size_t i = 0; i < paramTypes.size(); ++i)
	{
		bool const calldata = entryFrame && paramTypes[i]->dataStoredIn(solidity::frontend::DataLocation::CallData);
		if (calldata) lazy.insert(i);
		positions.push_back(headSize);
		headSize += paramTypes[i]->calldataHeadSize();
	}
	// solc checks at a function's entry that the calldata holds the whole head (abi_decode_tuple), whatever the body
	// reads. Stated here: a head word nothing uses is not read at all.
	if (headSize) body->body.push_back(makeHeadSizeCall(typeMapper, headSize, loc));

	std::vector<std::shared_ptr<awst::Expression>> values;
	if (paramTypes.size() == 1)
		values.push_back(decodeEvmCalldata(typeMapper, paramTypes, typeMapper.map(paramTypes[0]), loc, body->body, lazy));
	else if (!paramTypes.empty())
	{
		std::vector<awst::WType const*> tupleTypes;
		for (auto const* type: paramTypes)
			tupleTypes.push_back(typeMapper.map(type));
		auto const* tuple = typeMapper.createType<awst::WTuple>(std::move(tupleTypes));
		auto once = awst::makeEvalOnce(decodeEvmCalldata(typeMapper, paramTypes, tuple, loc, body->body, lazy), loc);
		for (size_t i = 0; i < paramTypes.size(); ++i)
			values.push_back(awst::makeTupleItem(once, static_cast<int>(i), tuple->types()[i], loc));
	}

	auto call = awst::makeSubroutineCall(
		awst::InstanceMethodTarget{target.memberName}, target.returnType, loc);
	auto const declaredTypes = route.function ? route.function->parameterTypes() : route.lifecycleParameters;
	for (size_t i = 0; i < values.size(); ++i)
	{
		auto value = std::move(values[i]);
		auto const* expected = i < target.args.size() ? target.args[i].wtype : value->wtype;
		if (lazy.contains(i))
			value = TypeCoercion::makeDefaultValue(expected, loc);
		if (value->wtype != expected)
			value = valueToArc4(
				paramTypes[i], std::move(value), expected, loc);
		awst::pushCallArg(call->args, std::move(value));
	}
	if (entryFrame)
	{
		// The frame: msg.data, then each calldata parameter's coordinates (appendCalldataParameters).
		bool const narrow = typeMapper.program().narrowCalldata;
		auto coordinate = [&](std::shared_ptr<awst::Expression> value) -> std::shared_ptr<awst::Expression> {
			return narrow ? value : awst::makeUInt64ToBiguint(std::move(value), loc);
		};
		auto blob = awst::makePinned(body->body, "__cd_entry_", "EvmEntryRouter.frame", evmMessageData(typeMapper, loc), loc);
		awst::pushCallArg(call->args, blob);
		for (auto i: lazy)
		{
			auto [offset, length] = evmCalldataEntry(typeMapper, paramTypes[i], positions[i], loc);
			awst::pushCallArg(call->args, coordinate(std::move(offset)));
			if (length) awst::pushCallArg(call->args, coordinate(std::move(length)));
			awst::pushCallArg(call->args, blob);
		}
	}

	// A function without results answers with an empty return record, as fallback and receive do: a caller takes
	// the last log as return data when it starts with the record's prefix, and the function's last event can. An
	// assembly `return` in the function logs its own record and ends the call (AssemblyBuilder's rawReturn).
	if (returnTypes.empty())
	{
		body->body.push_back(awst::makeExpressionStatement(call, loc));
		if (route.function)
			body->body.push_back(awst::makeArc4ReturnLog(awst::makeBytesConstant({}, loc), loc));
	}
	else
	{
		// The tail is declared with the first route's return type. A route whose tuple differs from it in
		// field names only (a struct getter beside a function returning the same types) passes its items
		// under the tail's type.
		auto const& tail = retTails.at(evmRetTailKey(route, contract));
		std::shared_ptr<awst::Expression> value = call;
		for (auto const& method: contract.methods)
			if (method.memberName == tail && !method.args.empty()
				&& !awst::structurallyEquivalent(method.args.front().wtype, call->wtype))
				value = awst::makeTupleExpression(method.args.front().wtype, loc, awst::tupleItems(call, loc));
		body->body.push_back(awst::makeExpressionStatement(awst::makeSubroutineCall(
			awst::InstanceMethodTarget{tail}, awst::WType::voidType(), loc, {{std::nullopt, std::move(value)}}), loc));
	}
	body->body.push_back(awst::makeReturnStatement(awst::makeTrue(loc), loc));
	return body;
}

/// --reentrant-calls: a delegatable program creates its frame apps through a reserved case of the EVM
/// calldata switch (ReentryOverlay::setupFrames). Its copies run as frames and create none.
bool needsFrameSetup(TypeMapper const& types)
{
	return types.profile().reentrantCalls && types.program().delegatable && !types.program().runtimeOnly();
}

/// One guard and the selector match tables of every EVM arm:
///   EVM profile:   if (NumAppArgs <= 2)               switch (Args[0]) { case sel_i: <arm_i> }
///   ARC-4 profile: if (NoOp && NumAppArgs in 1..2)    switch (Args[0]) { case sel_i: <arm_i> }
/// With the non-payable check hoisted, the routes that accept value get a
/// switch of their own ahead of it, so there may be two switches.
/// puya lowers the constant-case Switch to a pushbytess/match table (the
/// ARC-4 router's own shape). An unmatched selector falls through the switch
/// to `tail` (the EVM profile's fallback, in the same block), or to whatever
/// dispatch follows. `tail` learns whether the non-payable guard already ran.
void emitEvmArmSwitch(
	TypeMapper& typeMapper,
	awst::Contract const& contract,
	std::vector<EvmRoute> const& routes,
	std::map<std::string, std::string> const& retTails,
	std::vector<std::shared_ptr<awst::Statement>>& sink,
	awst::SourceLocation const& loc,
	bool unmatchedAcceptsValue,
	bool evmProfile,
	std::function<void(bool, std::vector<std::shared_ptr<awst::Statement>>&)> const& tail = {},
	bool guardRan = false)
{
	// --reentrant-calls: the reserved case creating the app's frame apps, in the first switch.
	bool frameSetup = needsFrameSetup(typeMapper);
	if (routes.empty() && !tail && !frameSetup)
		return;
	// When no route behind it accepts value, one guard call before their switch
	// replaces the call in every arm. The routes that accept value (lifecycle
	// routes, payable and library functions) then dispatch from a switch of
	// their own ahead of the guard; that split pays from three guarded routes on
	// with only lifecycle routes ahead, from four with functions there (measured).
	// An unmatched selector also passes here on its way to the fallback, so a
	// payable fallback keeps the per-arm guards. Routes list the Solidity functions
	// first, then the lifecycle routes.
	std::vector<EvmRoute const*> all, accepting, guarded;
	for (auto const& route: routes)
	{
		all.push_back(&route);
		(!route.acceptsValue() ? guarded : accepting).push_back(&route);
	}
	bool const functionsAhead = std::any_of(accepting.begin(), accepting.end(),
		[](EvmRoute const* route) { return route->function != nullptr; });
	// `guardRan`: the guard already ran ahead of this switch (the ARC-4 router's hoisted one), so no route here
	// may accept value.
	solAssert(!guardRan || accepting.empty(), "a route accepting value behind the hoisted non-payable guard");
	bool const hoist = guardRan || (!unmatchedAcceptsValue && !guarded.empty()
		&& (accepting.empty() || guarded.size() >= (functionsAhead ? 4u : 3u)));
	auto makeSwitch = [&](std::initializer_list<std::vector<EvmRoute const*> const*> groups) {
		auto switchNode = std::make_shared<awst::Switch>();
		switchNode->sourceLocation = loc;
		switchNode->value = awst::makeAppArg(0, loc);
		for (auto const* group: groups)
			for (auto const* route: *group)
				switchNode->cases.emplace_back(
					awst::makeBytesConstant(route->selector, loc),
					buildEvmArmBody(typeMapper, contract, *route, retTails, loc, hoist));
		if (std::exchange(frameSetup, false))
		{
			for (auto const& route: routes)
				solAssert(route.selector != ExecutionContext::frameSetupSelector,
					"--reentrant-calls: a function's selector is the reserved 0xfffffffe");
			auto body = awst::makeBlock(loc);
			ReentryOverlay::setupFrames(typeMapper, loc, body->body);
			switchNode->cases.emplace_back(awst::makeBytesConstant(ExecutionContext::frameSetupSelector, loc), std::move(body));
		}
		return switchNode;
	};
	auto block = awst::makeBlock(loc);
	// [selector, body] (the xchain claim travels in the note). The EVM profile has asserted
	// NoOp, and a call without arguments either left by the bare route or
	// fails reading the selector; the ARC-4 profile's compat arms must let
	// every other shape through to its own router.
	std::shared_ptr<awst::Expression> condition;
	if (evmProfile)
		condition = awst::makeNumericCompare(awst::makeTxn("NumAppArgs", awst::WType::uint64Type(), loc),
			awst::NumericComparison::Lte, awst::makeIntegerConstant(2, loc), loc);
	else
	{
		std::shared_ptr<awst::Expression> argShape = awst::makeBoolBinOp(
			appArgCountIs(1, loc), awst::BinaryBooleanOperator::Or, appArgCountIs(2, loc), loc);
		condition = awst::makeBoolBinOp(isNoOpCall(loc), awst::BinaryBooleanOperator::And, std::move(argShape), loc);
	}
	if (!hoist)
	{
		if (!routes.empty() || frameSetup)
			block->body.push_back(makeSwitch({&all}));
	}
	else
	{
		if (!accepting.empty())
			block->body.push_back(makeSwitch({&accepting}));
		if (!guardRan) block->body.push_back(makeNonPayableCall(typeMapper, loc));
		block->body.push_back(makeSwitch({&guarded}));
	}
	if (tail)
		tail(hoist, block->body);
	sink.push_back(awst::makeIfElse(
		std::move(condition), std::move(block), nullptr, loc));
}
}

void ContractBuilder::emitEvmEntryDispatch(
	ContractDefinition const& contractDefinition,
	awst::Contract& contract)
{
	auto& approval = contract.approvalProgram;
	if (!approval.body)
		return;
	auto const& loc = approval.sourceLocation;

	// The routes below come from solc's interface function list, the one its JSON ABI is made of. A logic signature
	// is not called through routes.
	if (!m_logicSig)
		m_typeMapper.artifacts().evmAbiContracts[m_typeMapper.analysis().artifactName(contractDefinition)]
			= &contractDefinition;
	// A creation program has the lifecycle routes only.
	bool const creationOnly = m_typeMapper.program().creationOnly();
	auto routes = creationOnly ? std::vector<EvmRoute>{}
		: collectEvmRoutes(contractDefinition, contract, m_overloadedNames, loc, /*quiet=*/false);
	// The lifecycle methods take the same transport (one encoding for deploy
	// tooling). The manifest records their routes.
	for (auto& route: collectLifecycleRoutes(contractDefinition, contract))
	{
		auto const& name = contract.methods.at(route.methodIndex).memberName;
		auto const signature = lifecycleSignature(name, route.lifecycleParameters);
		// As solc refuses two functions with one selector: a function whose selector is the route's.
		for (auto const& other: routes)
			if (other.function && other.function->hasDeclaration() && other.selector == route.selector)
				Logger::instance().error("`" + other.function->externalSignature() + "` has the selector 0x"
					+ solidity::util::toHex(other.selector) + " of puya-sol's construction route `" + signature + "`",
					makeLoc(other.function->declaration().location()));
		m_typeMapper.artifacts().lifecycleRoutes[contract.name][name] = {signature, route.selector, creationOnly};
		routes.push_back(std::move(route));
	}
	auto retTails = synthesizeEvmReturnTails(m_typeMapper, contract, routes, loc);
	// The methods remain ordinary callable subroutines, but are not
	// advertised to or dispatched by puya's ARC4 router.
	for (auto const& route: routes)
		contract.methods.at(route.methodIndex).arc4MethodConfig.reset();

	// Solidity fallback/receive are owned by this adapter as well (they carry
	// no ARC4 config); their forwarding behavior is added below.
	auto const* fallbackDefinition = creationOnly ? nullptr : contractDefinition.fallbackFunction();
	auto const* receiveDefinition = creationOnly ? nullptr : contractDefinition.receiveFunction();
	auto* fallbackMethod = fallbackDefinition
		? findMethod(contract, "__fallback") : nullptr;
	auto* receiveMethod = receiveDefinition
		? findMethod(contract, "__receive") : nullptr;

	// Empty Solidity calldata selects receive(), or fallback() when receive is
	// absent. Emit the carrier log even for a void handler so low-level callers
	// have one deterministic return record to capture.
	if (receiveMethod || fallbackMethod)
	{
		auto const* handler = receiveMethod ? receiveDefinition : fallbackDefinition;
		auto condition = appArgCountIs(0, loc);
		std::vector<std::shared_ptr<awst::Statement>> guard;
		if (!handler->isPayable())
			guard.push_back(makeNonPayableCall(m_typeMapper, loc));
		emitDefaultRoute(m_typeMapper, *handler, std::move(condition), awst::makeBytesConstant({}, loc),
			std::move(guard), awst::makeReturnStatement(awst::makeTrue(loc), loc), loc, approval.body->body);
	}

	// Unmatched non-empty calldata selects fallback(), in the arm switch's block (a call without
	// arguments has left by the bare route above; the xchain owner claim check ran at the program's top).
	// Reconstruct exactly the Solidity byte stream from the AVM carrier split: selector ++ ABI body.
	std::function<void(bool, std::vector<std::shared_ptr<awst::Statement>>&)> fallbackRoute;
	if (fallbackMethod)
		fallbackRoute = [&](bool hoisted, std::vector<std::shared_ptr<awst::Statement>>& out) {
			std::vector<std::shared_ptr<awst::Statement>> guard;
			if (!fallbackDefinition->isPayable() && !hoisted)
				guard.push_back(makeNonPayableCall(m_typeMapper, loc));
			emitDefaultRoute(m_typeMapper, *fallbackDefinition, awst::makeTrue(loc),
				reconstructCalldata(loc, /*_nonEmpty=*/true), std::move(guard),
				awst::makeReturnStatement(awst::makeTrue(loc), loc), loc, out);
		};
	emitEvmArmSwitch(m_typeMapper, contract, routes, retTails, approval.body->body, loc,
		fallbackDefinition && fallbackDefinition->isPayable(), /*evmProfile=*/true, fallbackRoute);

	// No matching Solidity selector.
	approval.body->body.push_back(
		awst::makeReturnStatement(awst::makeFalse(loc), loc));
}


void ContractBuilder::emitEvmCompatRoutes(
	solidity::frontend::ContractDefinition const& contractDefinition,
	awst::Contract& contract,
	bool _guardRan)
{
	auto& approval = contract.approvalProgram;
	auto const& loc = approval.sourceLocation;
	if (!approval.body)
		return;
	if (!m_typeMapper.program().evmCalldataRoutes)
	{
		if (needsFrameSetup(m_typeMapper))
			Logger::instance().error("--reentrant-calls: contract `" + contract.name + "` creates its frame"
				" applications through a route of the EVM calldata router, which the ARC-4 profile has only with"
				" --evm-calldata-routes (or compile with --contract-abi evm)", loc);
		return;
	}

	// ARC-4 profile: the abi.* builtins emit canonical EVM calldata in every
	// profile, so `target.call(abi.encodeWithSignature(...))` reaches an
	// ARC-4-routed callee carrying a keccak selector — which the native router
	// errs on. Mount the same EVM route arms the --contract-abi evm profile
	// uses AS AN ALIAS, ahead of the untouched ARC-4 router: every arm is
	// guarded on the [selector, body] carrier shape the low-level call lowering
	// emits and on a keccak selector, so native ARC-4 traffic falls through to
	// the ARC-4 router. arc4MethodConfigs are NOT reset — ARC-4 stays the primary
	// transport; the alias of a method whose types cannot travel as EVM ABI
	// rejects the call (quiet mode).
	auto routes = collectEvmRoutes(
		contractDefinition, contract, m_overloadedNames, loc, /*quiet=*/true);
	auto retTails = synthesizeEvmReturnTails(m_typeMapper, contract, routes, loc);
	// Unmatched traffic goes on to the ARC-4 router: no hoisted guard if any of
	// its routes accepts value (payable methods, __postInit, __receive) or the
	// fallback does.
	auto const* fallback = contractDefinition.fallbackFunction();
	auto const* receive = contractDefinition.receiveFunction();
	bool downstreamValue = (fallback && fallback->isImplemented() && fallback->isPayable())
		|| (receive && receive->isImplemented())
		|| m_needsPostInit;
	for (auto const& [_, type]: contractDefinition.interfaceFunctionList())
		downstreamValue = downstreamValue || type->isPayable();
	emitEvmArmSwitch(m_typeMapper, contract, routes, retTails, approval.body->body, loc, downstreamValue,
		/*evmProfile=*/false, {}, _guardRan);
}

} // namespace puyasol::builder
