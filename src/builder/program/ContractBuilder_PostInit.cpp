/// @file ContractBuilder_PostInit.cpp
/// Synthesises the deferred-constructor lifecycle method `__postInit` and the
/// router gate that admits only it while the constructor is pending.
///
/// Deployment framing surrounds the same constructor schedule as inline creation.

#include "builder/abi/SelectorSemantics.h"
#include "builder/program/ContractBuilder.h"
#include "builder/types/ApplicationTarget.h"
#include "builder/avm/ExecutionContext.h"
#include "builder/solc/StateVarWalker.h"
#include "builder/router/LifecycleRoutes.h"
#include "builder/router/RouterConditions.h"
#include "builder/types/TypeCoercion.h"
#include "builder/types/TypeMapper.h"
#include "builder/solc/SourceAnalysis.h"
#include "builder/storage/slot/EvmSlotLowering.h"
#include "builder/router/ConstructorWirePlan.h"

#include "awst/NameGen.h"
#include "Logger.h"

#include <libsolidity/ast/AST.h>
#include <libsolidity/ast/Types.h>

namespace puyasol::builder
{

namespace
{

constexpr char const* ctorPendingKey = "__ctor_pending";
/// --delegatable: the account the constructor runs for (its msg.sender),
/// designated by the creator at creation. The creator itself is rekeyed to
/// the app afterwards and can never send again.
constexpr char const* deployerKey = "__deployer";

/// End the pending state: once, and only by the app creator (--delegatable: the
/// designated deployer). The router admits
/// nothing but the construction routes before this, so anyone else acting
/// before the constructor (e.g. to capture an ownership initializer) reverts.
void finishConstruction(std::vector<std::shared_ptr<awst::Statement>>& _out, awst::SourceLocation const& _loc,
	bool _delegatable)
{
	auto readPending = awst::makeIntrinsicCall("app_global_get", awst::WType::uint64Type(), _loc,
		{awst::makeUtf8BytesConstant(ctorPendingKey, _loc)});
	_out.push_back(awst::makeAssertStatement(std::move(readPending), _loc, "constructor already finished"));

	if (_delegatable)
		_out.push_back(awst::makeAssertStatement(awst::makeBytesComparison(
			awst::makeTxn("Sender", awst::WType::bytesType(), _loc), awst::EqualityComparison::Eq,
			awst::makeIntrinsicCall("app_global_get", awst::WType::bytesType(), _loc, {},
				{awst::makeUtf8BytesConstant(deployerKey, _loc)}), _loc),
			_loc, "only the designated deployer can finish the constructor"));
	else
		_out.push_back(ApplicationTarget::requireCreator("only the app creator can finish the constructor", _loc));

	_out.push_back(awst::makeExpressionStatement(awst::makeAppGlobalPut(
		awst::makeUtf8BytesConstant(ctorPendingKey, _loc), awst::makeZero(_loc), _loc), _loc));
}

} // namespace

void ContractBuilder::emitConstructionGate(
	solidity::frontend::ContractDefinition const& _contract, awst::Contract& _contractNode)
{
	auto& approval = _contractNode.approvalProgram;
	auto const& loc = approval.sourceLocation;
	bool deferred = false;
	bool const evm = m_typeMapper.profile().contractAbi == ContractAbi::Evm;
	// Every other route, bare calls included, would run on unconstructed state.
	auto routes = std::make_shared<awst::Switch>();
	routes->sourceLocation = loc;
	routes->value = awst::makeAppArg(0, loc);
	routes->defaultCase = awst::makeBlock(loc, {awst::makeAssertStatement(awst::makeBoolConstant(false, loc), loc,
		"constructor has not run")});
	for (auto const& method: _contractNode.methods)
	{
		auto const route = lifecycleRoute(method.memberName);
		if (!method.arc4MethodConfig || !route)
			continue;
		deferred |= route == LifecycleRoute::PostInit;
		std::shared_ptr<awst::Expression> selector;
		if (evm)
			selector = awst::makeBytesConstant(lifecycleSelector(*route,
				lifecycleParameterTypes(*route, _contract.constructor())), loc);
		else
		{
			std::vector<awst::WType const*> params;
			for (auto const& arg: method.args)
				params.push_back(arg.wtype);
			selector = awst::makeMethodConstant(buildArc4Selector(method.memberName, params, {}),
				awst::WType::bytesType(), loc);
		}
		routes->cases.emplace_back(std::move(selector), awst::makeBlock(loc));
	}
	if (!deferred || !approval.body)
		return;
	auto pending = awst::makeNumericCompare(awst::makeIntrinsicCall("app_global_get", awst::WType::uint64Type(), loc,
		{awst::makeUtf8BytesConstant(ctorPendingKey, loc)}), awst::NumericComparison::Ne, awst::makeZero(loc), loc);
	auto gate = awst::makeBlock(loc, {awst::makeAssertStatement(hasAppArgs(loc), loc, "constructor has not run"), routes});
	approval.body->body.push_back(awst::makeIfElse(std::move(pending), std::move(gate), nullptr, loc));
}

void ContractBuilder::buildPostInitMethod(
	solidity::frontend::ContractDefinition const& _contract,
	awst::ContractMethod& method,
	std::shared_ptr<awst::Block> const& createBlock)
{
	// Recomputed rather than threaded through: it is just this lookup.
	auto const* constructor = _contract.constructor();
	// Defer all init to __postInit; create call only sets the pending flag.
	createBlock->body.push_back(awst::makeExpressionStatement(awst::makeAppGlobalPut(
		awst::makeUtf8BytesConstant(ctorPendingKey, method.sourceLocation),
		awst::makeOne(method.sourceLocation), method.sourceLocation), method.sourceLocation));
	if (m_typeMapper.program().delegatable)
	{
		// The creation's Accounts[1] names the deployer; by default the creator.
		auto const& loc = method.sourceLocation;
		auto designated = awst::makeConditional(
			awst::makeNumericCompare(awst::makeTxn("NumAccounts", awst::WType::uint64Type(), loc),
				awst::NumericComparison::Gt, awst::makeZero(loc), loc),
			awst::makeIntrinsicCall("txna", awst::WType::bytesType(), loc, {std::string("Accounts"), 1}),
			awst::makeTxn("Sender", awst::WType::bytesType(), loc), awst::WType::bytesType(), loc);
		createBlock->body.push_back(awst::makeExpressionStatement(awst::makeAppGlobalPut(
			awst::makeUtf8BytesConstant(deployerKey, loc), std::move(designated), loc), loc));
	}

	// Build __postInit method with deferred constructor body
	auto postInit = awst::ContractMethod(m_contractId, lifecycleName(LifecycleRoute::PostInit),
		awst::WType::voidType(), {}, method.sourceLocation);

	ConstructorWirePlan wire(m_typeMapper, constructor);
	// EVM profile: the arm switch decodes the EVM body to the native types;
	// ARC-4: the wire arguments arrive as the router hands them, decoded below.
	bool const evm = m_typeMapper.profile().contractAbi == ContractAbi::Evm;
	std::vector<std::pair<std::string, awst::WType const*>> paramContext;
	for (auto const& parameter: wire.parameters)
	{
		if (evm) postInit.args.emplace_back(parameter.name, parameter.type, method.sourceLocation);
		else postInit.args.emplace_back(parameter.wireName(), parameter.wireType, method.sourceLocation);
		paramContext.emplace_back(parameter.name, parameter.type);
	}
	setFunctionContext(paramContext, postInit.returnType);

	// In a creation program the call that ends construction installs the runtime program.
	auto const route = [&](std::string const& _name) {
		auto config = awst::makeAbiMethodConfig(_name, method.sourceLocation);
		if (m_typeMapper.program().creationOnly())
			config.allowedCompletionTypes = {static_cast<int>(awst::OnCompletionAction::UpdateApplication)};
		return config;
	};
	postInit.arc4MethodConfig = route(postInit.memberName);
	// What a deployer reads in the ARC-56 (ContractBuilder::finishConstruction is the rule).
	postInit.documentation.description = std::string("Runs the constructor with its arguments. Call it once, from the ")
		+ (m_typeMapper.program().delegatable ? "deployer designated at creation" : "creator")
		+ ", after the application is created; every other call is rejected until it has run."
		+ (constructor && constructor->isPayable()
			? " A payment to the application right before this call in its group is msg.value." : "")
		+ (m_typeMapper.program().creationOnly()
			? " Send it as an UpdateApplication call that carries the runtime program." : "");

	auto postInitBody = postInit.body;
	// __postInit re-supplies the constructor args and runs the ctor body.
	finishConstruction(postInitBody->body, method.sourceLocation, m_typeMapper.program().delegatable);
	if ((m_typeMapper.analysis().contractSelfCalls(_contract.id())
			&& m_typeMapper.analysis().constructorSelfCalls(_contract.id()))
		|| m_typeMapper.analysis().constructorReadsCode(_contract.id())
		|| m_typeMapper.analysis().constructorReadsMessageData(_contract.id()))
		postInitBody->body.push_back(ExecutionContext::beginConstruction(m_typeMapper, method.sourceLocation));

	for (size_t i = 0; !evm && i < wire.parameters.size(); ++i)
	{
		auto const& parameter = wire.parameters[i];
		auto value = awst::makeVarExpression(parameter.wireName(), parameter.wireType, method.sourceLocation);
		auto decoded = wire.decodeParameter(i, value, method.sourceLocation, postInitBody->body);
		if (decoded == value) continue;
		postInitBody->body.push_back(awst::makeAssignmentStatement(
			awst::makeVarExpression(parameter.name, parameter.type, method.sourceLocation),
			std::move(decoded), method.sourceLocation));
	}

	emitConstructorPlan(_contract, postInitBody, method.sourceLocation);

	// `--ensure-budget __postInit:N`: __postInit is built here, not
	// through buildFunction's prependEnsureBudget, so budget injection
	// is explicit. fee_source=1 (AppAccount): the op-up calls are paid
	// from the application's funded balance, so the deploying call need
	// not overpay its fee as a group crediting them would (GroupCredit=0).
	// Pump inserted at the very top so box-init /
	// inline-asm / EIP-712 hashing all draw from the expanded pool.
	if (auto it = m_ensureBudget.find(postInit.memberName);
		it != m_ensureBudget.end() && it->second > 0)
	{
		postInitBody->body.insert(postInitBody->body.begin(), awst::makeEnsureBudgetStatement(
			awst::makeIntegerConstant(it->second, postInit.sourceLocation),
			awst::makeIntegerConstant("1", postInit.sourceLocation), postInit.sourceLocation));
	}

	m_deferredConstruction.push_back(std::move(postInit));
}

} // namespace puyasol::builder
