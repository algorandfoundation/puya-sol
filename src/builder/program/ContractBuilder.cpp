#include "builder/solc/SourceLocConvert.h"
#include "builder/router/RouterConditions.h"
#include "builder/solc/SourceAnalysis.h"
#include <variant>
#include "builder/program/ContractBuilder.h"
#include "builder/calls/CallResolver.h"
#include "builder/router/LifecycleRoutes.h"

#include <algorithm>
#include "builder/types/ApplicationTarget.h"
#include "builder/avm/ExecutionContext.h"
#include "builder/solc/FunctionNames.h"
#include "builder/solc/SolcFacts.h"
#include "builder/router/SelectorRouter.h"
#include "builder/memory/EvmMemoryCodec.h"
#include "builder/abi/SelectorSemantics.h"
#include "awst/NameGen.h"
#include "awst/Visit.h"
#include "builder/ast/SolStatement.h"
#include "builder/types/Arc4Defaults.h"
#include "builder/solc/StateVarWalker.h"
#include "builder/calls/FunctionPointerBuilder.h"
#include "builder/types/TypeCoercion.h"
#include "builder/yul/AssemblyBoundary.h"
#include "builder/storage/StorageLayout.h"
#include "builder/storage/slot/runtime/EvmSlotCodec.h"
#include "builder/avm/BuildArtifacts.h"
#include "Logger.h"
#include "builder/avm/EvmFeaturePolicy.h"
#include "builder/solc/PreparedAssembly.h"

#include <libsolidity/ast/ASTVisitor.h>
#include <libsolutil/UTF8.h>

#include <boost/multiprecision/cpp_int.hpp>
#include <map>
#include <set>

namespace puyasol::builder
{

/// --child-programs-via-box: the deployer streams each child approval program
/// into its "__cp_<Child>" box through this synthesized ABI method (creator-
/// gated; the name-prefix assert keeps it off storage boxes) before the
/// `new C()` site box_extracts the pages. One method serves every child.
static awst::ContractMethod makeProvisionChildProgMethod(
	TypeMapper& _typeMapper, std::string const& _cref,
	awst::SourceLocation const& _loc, std::shared_ptr<awst::IntegerConstant> _delegateNeeds, bool _delegateOnly)
{
	auto method = awst::ContractMethod(_cref, lifecycleName(LifecycleRoute::ProvisionChildProg),
		awst::WType::voidType(),
		{{"name", awst::WType::bytesType(), _loc},
			{"total", awst::WType::uint64Type(), _loc},
			{"offset", awst::WType::uint64Type(), _loc},
			{"chunk", awst::WType::bytesType(), _loc}},
		_loc);

	method.arc4MethodConfig = awst::makeAbiMethodConfig(method.memberName, _loc);

	auto arg = [&](char const* name, awst::WType const* wtype) {
		return awst::makeVarExpression(name, wtype, _loc);
	};
	auto body = method.body;
	body->body.push_back(ApplicationTarget::requireCreator(
		"__provisionChildProg callable only by the app creator", _loc));
	// `name` starts with `prefix` (false when shorter).
	auto startsWith = [&](std::string const& prefix) {
		auto const size = std::to_string(prefix.size());
		auto name = arg("name", awst::WType::bytesType());
		return awst::makeConditional(awst::makeNumericCompare(awst::makeLen(name, _loc), awst::NumericComparison::Gte,
				awst::makeIntegerConstant(size, _loc), _loc),
			awst::makeBytesComparison(awst::makeExtract3(name, awst::makeIntegerConstant("0", _loc),
				awst::makeIntegerConstant(size, _loc), _loc), awst::EqualityComparison::Eq,
				awst::makeUtf8BytesConstant(prefix, _loc), _loc),
			awst::makeFalse(_loc), awst::WType::boolType(), _loc);
	};
	bool const routes = _typeMapper.profile().delegateRoutes;
	// --delegate-routes: every "__cp_$delegate..." box is a published
	// program (one per group of selectors), "__cp_r" ++ selector a route.
	auto isDelegateBox = [&]() -> std::shared_ptr<awst::Expression> {
		if (routes) return startsWith(ExecutionContext::delegateBoxName);
		return awst::makeBytesComparison(arg("name", awst::WType::bytesType()), awst::EqualityComparison::Eq,
			awst::makeUtf8BytesConstant(ExecutionContext::delegateBoxName, _loc), _loc);
	};
	// A route box is "__cp_r" ++ a 4-byte selector.
	auto isRouteBox = [&] {
		return awst::makeBoolBinOp(awst::makeNumericCompare(awst::makeLen(arg("name", awst::WType::bytesType()), _loc),
				awst::NumericComparison::Eq, awst::makeIntegerConstant(std::to_string(
					std::string_view(ExecutionContext::routeBoxPrefix).size() + 4), _loc), _loc),
			awst::BinaryBooleanOperator::And, startsWith(ExecutionContext::routeBoxPrefix), _loc);
	};
	// With no box-provisioned children the delegate box is the only target.
	body->body.push_back(_delegateOnly
		? awst::makeAssertStatement(routes ? awst::makeBoolBinOp(isDelegateBox(), awst::BinaryBooleanOperator::Or,
				isRouteBox(), _loc) : isDelegateBox(), _loc,
			"__provisionChildProg targets the delegate box only")
		: awst::makeAssertStatement(awst::makeBytesComparison(
				awst::makeExtract3(arg("name", awst::WType::bytesType()),
					awst::makeIntegerConstant("0", _loc),
					awst::makeIntegerConstant("5", _loc), _loc),
				awst::EqualityComparison::Eq,
				awst::makeUtf8BytesConstant("__cp_", _loc), _loc), _loc, "__provisionChildProg targets child-program boxes only"));
	// Slot storage owns the 32-byte keys (ExecutionContext::isSlotKeyLength): a name that can vary (a child's, or
	// under --delegate-routes a published program's) must not take that length.
	if (!_delegateOnly || routes)
	{
		auto notLength = [&](char const* length) {
			return awst::makeNumericCompare(awst::makeLen(arg("name", awst::WType::bytesType()), _loc),
				awst::NumericComparison::Ne, awst::makeIntegerConstant(length, _loc), _loc);
		};
		body->body.push_back(awst::makeAssertStatement(notLength("32"), _loc,
			"__provisionChildProg key has a storage-slot length"));
	}
	auto delegateBoxOnly = [&](std::shared_ptr<awst::Block> block) -> std::shared_ptr<awst::Statement> {
		// Route boxes hold a plain program box name.
		if (_delegateOnly && !routes) return block;
		return awst::makeIfElse(isDelegateBox(), std::move(block), nullptr, _loc);
	};
	// --delegatable: the published program follows one byte of the
	// authorities its copies use (ExecutionContext::DelegateNeed).
	if (_delegateNeeds)
	{
		auto shifted = awst::makeBlock(_loc);
		for (char const* name: {"total", "offset"})
			shifted->body.push_back(awst::makeAssignmentStatement(arg(name, awst::WType::uint64Type()),
				awst::makeUInt64BinOp(arg(name, awst::WType::uint64Type()), awst::UInt64BinaryOperator::Add,
					awst::makeOne(_loc), _loc), _loc));
		body->body.push_back(delegateBoxOnly(std::move(shifted)));
	}
	{
		auto exists = awst::makeTupleItem(
			awst::makeIntrinsicCall("box_len", awst::withFlag(awst::WType::uint64Type()), _loc, {arg("name", awst::WType::bytesType())}),
			1, awst::WType::boolType(), _loc);
		auto createBlock = awst::makeBlock(_loc);
		createBlock->body.push_back(awst::makeExpressionStatement(
			awst::makeIntrinsicCall("box_create", awst::WType::boolType(), _loc,
				{arg("name", awst::WType::bytesType()), arg("total", awst::WType::uint64Type())}),
			_loc));
		body->body.push_back(awst::makeIfElse(
			awst::makeNot(std::move(exists), _loc), std::move(createBlock),
			nullptr, _loc));
	}
	body->body.push_back(awst::makeExpressionStatement(
		awst::makeBoxReplace(arg("name", awst::WType::bytesType()),
			arg("offset", awst::WType::uint64Type()),
			arg("chunk", awst::WType::bytesType()), _loc),
		_loc));
	if (_delegateNeeds)
	{
		auto flags = awst::makeBlock(_loc);
		flags->body.push_back(awst::makeExpressionStatement(awst::makeBoxReplace(
			arg("name", awst::WType::bytesType()), awst::makeZero(_loc),
			awst::makeExtract(awst::makeItob(std::move(_delegateNeeds), _loc), 7, 1, _loc), _loc), _loc));
		body->body.push_back(delegateBoxOnly(std::move(flags)));
	}
	return method;
}

ContractBuilder::ContractBuilder(
	TypeMapper& _typeMapper,
	StorageMapper& _storageMapper,
	FunctionPointerRegistry& _functionPointers,
	std::string const& _sourceFile,
	std::map<std::string, uint64_t> const& _ensureBudget,
	std::vector<solidity::frontend::FunctionDefinition const*> const& _hostBoundFunctions
)
	: m_typeMapper(_typeMapper),
	  m_storageMapper(_storageMapper),
	  m_functionPointers(_functionPointers),
	  m_sourceFile(_sourceFile),
	  m_ensureBudget(_ensureBudget),
	  m_hostBoundFunctions(_hostBoundFunctions)
{
}

awst::MethodDocumentation natspecDocumentation(solidity::frontend::StructurallyDocumentedAnnotation const& _annotation,
	std::vector<std::string> const& _described, awst::SourceLocation const& _location)
{
	auto const text = [&](solidity::frontend::DocTag const& _tag) -> std::optional<std::string> {
		if (solidity::util::validateUTF8(_tag.content)) return _tag.content;
		Logger::instance().error("documentation comment is not valid UTF-8", _location);
		return std::nullopt;
	};
	auto const append = [](std::optional<std::string>& _into, std::string const& _part) {
		_into = _into ? *_into + "\n" + _part : _part;
	};
	awst::MethodDocumentation documentation;
	for (auto const& name: _described)
		for (auto [tag, end] = _annotation.docTags.equal_range(name); tag != end; ++tag)
			if (auto content = text(tag->second)) append(documentation.description, *content);
	for (auto [tag, end] = _annotation.docTags.equal_range("param"); tag != end; ++tag)
		if (auto content = text(tag->second)) documentation.args[tag->second.paramName] = *content;
	for (auto [tag, end] = _annotation.docTags.equal_range("return"); tag != end; ++tag)
		if (auto content = text(tag->second)) append(documentation.returns, *content);
	return documentation;
}

bool hasModifierDefinition(solidity::frontend::FunctionDefinition const& _function)
{
	return std::ranges::any_of(_function.modifiers(), [](auto const& invocation) {
		return dynamic_cast<solidity::frontend::ModifierDefinition const*>(
			invocation->name().annotation().referencedDeclaration) != nullptr;
	});
}

namespace {

/// A function the program does not hold: one its plan does not reach (solc's call graphs) and no route of the
/// program enters. Public/external methods are routed, and deliberately retained even if a malformed graph ever
/// omits one: the ABI surface is a stronger contract than this optimization. A creation program routes the
/// deferred-constructor methods alone (`_routesInterface` false), so it holds what its constructor reaches.
bool isAbsentFunction(
	solidity::frontend::FunctionDefinition const& _fn,
	solidity::frontend::ContractDefinition const& _contract,
	ProgramPlan const& _program,
	bool _routesInterface)
{
	// LogicSig entry selection happens after contract translation and is not an
	// EVM call-graph root. Keep an explicitly marked entry even when it is
	// internal/private so reachability pruning cannot remove the AVM program.
	if (SolcFacts::marksLogicSig(_fn, _contract))
		return false;
	using solidity::frontend::Visibility;
	if (_routesInterface && _fn.visibility() != Visibility::Internal
		&& _fn.visibility() != Visibility::Private)
		return false;
	return !_program.reachableCallableIds.contains(_fn.id());
}

} // namespace

std::shared_ptr<awst::Block> buildBlock(
	FunctionContext& _ctx,
	solidity::frontend::Block const& _block,
	PlaceholderFactory _placeholder)
{
	auto& fn = _ctx;
	auto& exprBuilder = _ctx.tr.contractCtx;
	auto fnGuard = exprBuilder.pushScopeRaii(&fn.scope);
	BlockContext blk{fn, nullptr, _placeholder};
	auto blkGuard = exprBuilder.pushScopeRaii(&blk.scope);

	std::vector<std::shared_ptr<awst::Statement>> paramSpills;
	prepareAssemblyBoundary(fn, _block, paramSpills);

	auto body = buildBlock(blk, _block);
	awst::prependAll(body->body, paramSpills);
	return body;
}

awst::SourceLocation ContractBuilder::makeLoc(
	solidity::langutil::SourceLocation const& _solLoc
)
{
	return m_typeMapper.sourceMap().toAwstLoc(m_sourceFile, _solLoc);
}

void ContractBuilder::setFunctionContext(
	std::vector<std::pair<std::string, awst::WType const*>> const& _params,
	awst::WType const* _returnType)
{
	auto& ctx = m_functionCtx.emplace(*m_tr, _params, _returnType);
	m_exprBuilder->currentScope = &ctx.scope;
}

/// ARC-4 profile: when nothing the router dispatches accepts value, one guard
/// before the router replaces the per-method ones (a call per method, more
/// for the selector-gated form). A deferred constructor, a payable fallback
/// and the delegate/child-program modes keep the per-method guards: lifecycle
/// routes are funded through the router, and the unmatched-selector path to
/// a payable fallback runs after the hoisted guard (SelectorRouter).
bool ContractBuilder::hoistableNonPayable(solidity::frontend::ContractDefinition const& _contract) const
{
	auto const& profile = m_typeMapper.profile();
	if (profile.contractAbi == ContractAbi::Evm || m_logicSig || m_typeMapper.program().delegatable
		|| profile.childProgramsViaBox)
		return false;
	if (m_needsPostInit || _contract.isLibrary())
		return false;
	// The single hoisted call is inlined by Puya (~24 B), so it pays from three
	// guarded routes on.
	size_t routed = 0;
	for (auto const& [_, type]: _contract.interfaceFunctionList())
	{
		if (type->isPayable())
			return false;
		++routed;
	}
	// receive() answers a bare call before the hoisted guard; a non-payable
	// fallback's routes run after it.
	auto const* fallback = _contract.fallbackFunction();
	return routed >= 3 && !(fallback && fallback->isImplemented() && fallback->isPayable());
}

void ContractBuilder::prependNonPayableCheck(awst::ContractMethod& _method, bool _routed)
{
	// EVM dispatch owns this check for every non-payable solc interface
	// function (including getters and fallback). Its targets are ordinary
	// internal subroutines: checking again here wastes bytes and can reject a
	// legitimate internal call from a payable entry. Native ARC4 dispatch
	// relies on the body check below (internal calls take the private carrier,
	// CallResolver::needsPrivateCarrier) unless one guard before the router
	// covers every method (hoistableNonPayable).
	if (m_typeMapper.profile().contractAbi == ContractAbi::Evm || m_logicSig || m_hoistNonPayable)
		return;
	// Only ARC4-dispatched methods and the routed fallback are externally callable.
	if (!_method.arc4MethodConfig.has_value() && !_routed)
		return;
	if (!_method.body)
		return;

	auto loc = _method.sourceLocation;
	auto guard = makeNonPayableCall(m_typeMapper, loc);

	_method.body->body.insert(_method.body->body.begin(), std::move(guard));
}

std::string ContractBuilder::beginContract(solidity::frontend::ContractDefinition const& _contract)
{
	m_needsPostInit = m_typeMapper.analysis().needsPostInit(_contract);
	m_hoistNonPayable = hoistableNonPayable(_contract);
	m_storageMapper.beginContract(_contract, m_sourceFile);
	// solc's CompilerStack::filesystemFriendlyName rule: a contract whose name
	// collides with another compiled contract is emitted under its fully
	// qualified name (path and name joined by `_`); unique names stay plain.
	std::string contractName = m_typeMapper.analysis().artifactName(_contract);
	m_contractId = _contract.fullyQualifiedName();

	// Collect transient state variables
	m_transientStorage.collectVars(_contract, m_typeMapper);
	return contractName;
}

std::set<int64_t> ContractBuilder::collectOverloadedNames(
	solidity::frontend::ContractDefinition const& _contract)
{
	// Overloaded names: true overloads (same name, different params) only;
	// virtual overrides occupy the same slot and don't count.
	// Must be computed before translator creation so ctor uses correct names.
	// Function ids that a more-derived contract overrides — computed here for
	// overload naming, reused by buildFunctions to skip re-emitting
	// overridden inherited functions.
	std::set<int64_t> overriddenIds;
	forEachDefinedFunction(_contract, [&](auto const* func)
	{
		if (func->isConstructor() || !func->isImplemented())
			return;
		// Mark all base functions of this override as overridden
		for (auto const* baseFunc: func->annotation().baseFunctions)
			overriddenIds.insert(baseFunc->id());
	});
	// `uint public override x` overrides base functions too, and its getter
	// takes part in overloading (base `x(uint256)` next to it).
	std::unordered_map<std::string, int> nameCount;
	forEachStateVar(_contract, [&](auto const* var)
	{
		if (!var->isPartOfExternalInterface())
			return;
		for (auto const* baseFunc: var->annotation().baseFunctions)
			overriddenIds.insert(baseFunc->id());
		nameCount[var->name()]++;
	});
	forEachDefinedFunction(_contract, [&](auto const* func)
	{
		if (func->isConstructor() || !func->isImplemented())
			return;
		// Skip functions that have been overridden by a more-derived version
		if (overriddenIds.count(func->id()))
			return;
		nameCount[func->name()]++;
	});
	for (auto const& [name, count]: nameCount)
	{
		if (count > 1)
		{
			m_overloadedNames.insert(name);
			Logger::instance().debug("Overloaded function: " + name + " (" + std::to_string(count) + " versions)");
		}
	}
	return overriddenIds;
}

void ContractBuilder::registerHostBoundFunctionNames()
{
	// Pre-populate host-bound function map before translation so the call
	// resolver routes them as InstanceMethodTargets.
	for (auto const* function: m_hostBoundFunctions)
	{
		auto const* scope = function->annotation().contract;
		std::string methodName = "__hostfn_"
			+ (scope ? scope->name() : std::string("free"))
			+ "_" + function->name() + "_" + std::to_string(function->id());
		m_exprBuilder->internalizedFunctionNames[function->id()] = methodName;
	}
}

void ContractBuilder::createFunctionContexts()
{
	m_tr.emplace(*m_exprBuilder, m_typeMapper, m_sourceFile);
	m_functionCtx.emplace(*m_tr,
		std::vector<std::pair<std::string, awst::WType const*>>{},
		nullptr);
	m_exprBuilder->currentScope = &m_functionCtx->scope;

	m_exprBuilder->transientStorage =
		m_transientStorage.hasTransientVars() ? &m_transientStorage : nullptr;
}

std::shared_ptr<awst::Contract> ContractBuilder::makeContractNode(
	solidity::frontend::ContractDefinition const& _contract)
{
	auto contract = std::make_shared<awst::Contract>();
	contract->sourceLocation = makeLoc(_contract.location());
	contract->id = m_contractId;
	contract->name = m_contractName;

	contract->description = natspecDocumentation(_contract.annotation(), {"title", "notice", "dev"},
		makeLoc(_contract.documentation() ? _contract.documentation()->location() : _contract.location())).description;

	for (auto const* base: _contract.annotation().linearizedBaseContracts)
	{
		if (base != &_contract)
			contract->methodResolutionOrder.push_back(
				base->fullyQualifiedName()
			);
	}

	// Numbered slots stay opaque; immutables are named cells
	// and must contribute their real keys to ARC-56 and deployment schema.
	contract->appState = m_storageMapper.mapStateVariables(_contract, m_sourceFile);

	// EVM memory and AVM.sol group scratch are reserved
	// (and initialized at entry) only where used: their emitters record the
	// slots and AWSTBuilder resolves them per program. A logic signature
	// keeps the whole layout.
	if (m_logicSig)
		contract->reservedScratchSpace = m_typeMapper.scratchLayout().reservedSlots();
	return contract;
}

void ContractBuilder::buildPrograms(
	solidity::frontend::ContractDefinition const& _contract,
	awst::Contract& _contractNode)
{
	// Approval and clear programs
	_contractNode.approvalProgram = buildApprovalProgram(_contract);
	auto& clear = _contractNode.clearProgram = awst::ContractMethod(m_contractId, "clear_state_program",
		awst::WType::boolType(), {}, makeLoc(_contract.location()));
	clear.body->body.push_back(awst::makeReturnStatement(awst::makeTrue(clear.sourceLocation), clear.sourceLocation));

	if (!m_typeMapper.program().runtimeOnly())
		for (auto const& library: m_typeMapper.program().libraryIdGlobals)
			_contractNode.appState.push_back(awst::makeAppGlobalDefinition(ExecutionContext::libraryIdKey(library),
				awst::WType::uint64Type(), _contractNode.approvalProgram.sourceLocation));
	if (!m_deferredConstruction.empty())
	{
		auto const& loc = _contractNode.approvalProgram.sourceLocation;
		_contractNode.appState.push_back(awst::makeAppGlobalDefinition("__ctor_pending", awst::WType::uint64Type(), loc));
		if (m_typeMapper.program().delegatable)
			_contractNode.appState.push_back(awst::makeAppGlobalDefinition("__deployer", awst::WType::bytesType(), loc));

		awst::appendAll(_contractNode.methods, m_deferredConstruction);
	}
	buildPendingGuardSubroutines();
	awst::appendAll(_contractNode.methods, m_modifierSubroutines);
	m_modifierSubroutines.clear();
}

std::string ContractBuilder::translationKey(
	solidity::frontend::FunctionDefinition const& _func) const
{
	std::string key = _func.name();
	if (m_overloadedNames.count(key))
		key += "#" + std::to_string(_func.id());
	return key;
}

void ContractBuilder::appendMethodWithModifierSubs(
	awst::Contract& _contractNode, awst::ContractMethod _method)
{
	_contractNode.methods.push_back(std::move(_method));
	buildPendingGuardSubroutines();
	awst::appendAll(_contractNode.methods, m_modifierSubroutines);
	m_modifierSubroutines.clear();
}

/// fallback/receive have empty Solidity names; give explicit memberName.
static std::string specialMemberName(
	solidity::frontend::FunctionDefinition const& _func)
{
	return _func.isFallback() ? "__fallback" : _func.isReceive() ? "__receive" : "";
}

/// The contract's own functions (`_inherited` false) or its bases', most
/// derived first. A base function overridden by a more-derived one is not
/// re-emitted: the override already holds its ABI route (the name#id key alone
/// would let a stale base body through on the same selector).
void ContractBuilder::buildFunctions(
	solidity::frontend::ContractDefinition const& _contract,
	awst::Contract& _contractNode,
	std::set<int64_t> const& _overriddenIds,
	std::set<std::string>& _translatedFunctions,
	bool _inherited)
{
	for (auto const* base: _contract.annotation().linearizedBaseContracts)
	{
		if ((base == &_contract) == _inherited)
			continue;
		for (auto const* func: base->definedFunctions())
		{
			if (func->isConstructor() || !func->isImplemented() || _overriddenIds.count(func->id()))
				continue;
			std::string key = translationKey(*func);
			if (_translatedFunctions.count(key))
				continue;
			if (isAbsentFunction(*func, _contract, m_typeMapper.program(), !m_typeMapper.program().creationOnly()))
			{
				Logger::instance().debug("skipping function `" + func->name() + "`, which this program does not "
					"reach (absent from solc's call graph of its code)", makeLoc(func->location()));
				continue;
			}
			_translatedFunctions.insert(key);
			appendMethodWithModifierSubs(_contractNode, buildFunction(*func, specialMemberName(*func)));
		}
	}
}

void ContractBuilder::buildRouters(
	solidity::frontend::ContractDefinition const& _contract,
	awst::Contract& _contractNode)
{
	// --child-programs-via-box: this contract's bodies emitted box-loading
	// `new C()` creates — append the deployer's provisioning method BEFORE
	// dispatch so the router (ARC-4, or the EVM lifecycle routes) serves it.
	// A delegatecall target publishes its program with the same method.
	if (!m_typeMapper.program().runtimeOnly() && (!m_typeMapper.artifacts().contract().boxProvisionedChildren.empty()
		|| m_typeMapper.program().published))
	{
		if (m_typeMapper.program().published)
			m_delegateNeeds = awst::makeIntegerConstant("0", _contractNode.approvalProgram.sourceLocation);
		_contractNode.methods.push_back(makeProvisionChildProgMethod(
			m_typeMapper, _contractNode.id,
			_contractNode.approvalProgram.sourceLocation, m_delegateNeeds,
			m_typeMapper.artifacts().contract().boxProvisionedChildren.empty()));
	}
	// A creation program routes the deferred-constructor methods only: no other method is an entry, so
	// nothing needs the gate that keeps other routes shut while construction is pending.
	bool const creationOnly = m_typeMapper.program().creationOnly();
	if (creationOnly)
	{
		for (auto& method: _contractNode.methods)
			if (!lifecycleRoute(method.memberName)) method.arc4MethodConfig.reset();
	}
	else
		emitConstructionGate(_contract, _contractNode);
	size_t const leavesAt = _contractNode.methods.size();

	if (m_typeMapper.profile().contractAbi == ContractAbi::Evm)
		emitEvmEntryDispatch(_contract, _contractNode);
	else if (creationOnly)
	{
		if (_contractNode.approvalProgram.body)
			emitSelectorDispatch(m_typeMapper, *_contractNode.approvalProgram.body, nullptr, nullptr,
				/*_hoistedGuard=*/false, _contractNode.approvalProgram.sourceLocation);
	}
	else
	{
		// EVM compat arms FIRST (guarded on the [selector, body] carrier
		// shape), then the untouched ARC-4 dispatch — including its
		// exit-early `return ARC4Router()` form for fallback-less contracts,
		// which errs internally on unknown selectors and therefore must come
		// last.
		auto const* fallbackFunc = _contract.fallbackFunction();
		auto const* receiveFunc = _contract.receiveFunction();
		// A contract without methods has no route to guard.
		bool const hoisted = m_hoistNonPayable && !_contractNode.methods.empty();
		// The router's one guard covers the compatibility routes too: they take NoOp calls with one or two
		// arguments, the bare route calls without any, so they go right after that guard with none of their own.
		if (!hoisted) emitEvmCompatRoutes(_contract, _contractNode);
		if (_contractNode.approvalProgram.body)
			emitSelectorDispatch(
				m_typeMapper, *_contractNode.approvalProgram.body, fallbackFunc, receiveFunc,
				hoisted, _contractNode.approvalProgram.sourceLocation,
				[&] { emitEvmCompatRoutes(_contract, _contractNode, /*_guardRan=*/true); });
	}

	// The entry leaves in use stand ahead of the methods the routers added.
	auto at = static_cast<std::ptrdiff_t>(leavesAt);
	for (auto& [_, leaf]: m_typeMapper.artifacts().contract().pendingLeaves)
	{
		leaf.cref = _contractNode.id;
		_contractNode.methods.insert(_contractNode.methods.begin() + at++, std::move(leaf));
	}
}

void ContractBuilder::buildHostBoundFunctions(awst::Contract& _contractNode)
{
	// The free and library functions the program reaches, as methods of its contract.
	for (auto const* function: m_hostBoundFunctions)
	{
		auto method = buildFunction(
			*function, m_exprBuilder->internalizedFunctionNames.at(function->id()), /*asInternalCopy=*/true);
		appendMethodWithModifierSubs(_contractNode, std::move(method));
	}
}

/// The concrete implementations requested by `super.f()` and `Base.f()` lookups, as internal copies.
void ContractBuilder::emitSuperSubroutines(
	awst::Contract& contract)
{
	// Registration deduplicates before enqueueing. Translating a body can
	// append more targets (including lower AST IDs); index traversal reaches
	// all of them without revisiting recursive edges or invalidating iterators.
	auto& pending = m_exprBuilder->pendingBaseImplementations;
	for (size_t i = 0;; ++i)
	{
		// Every body lowered so far has named its dispatches: they say which overridden targets are called.
		if (i == pending.size()) FunctionPointerBuilder::requestOverriddenTargets(*m_exprBuilder);
		if (i == pending.size()) break;
		auto const* function = pending[i];
		appendMethodWithModifierSubs(contract, buildFunction(
			*function, CallResolver::baseImplementationName(*m_exprBuilder, *function),
			/*_asInternalCopy=*/true));
	}
	pending.clear();
}

void ContractBuilder::emitFunctionPointerDispatch(awst::Contract& _contractNode)
{
	// Each pointer target is named by the method that holds its body.
	FunctionPointerBuilder::nameTargets(*m_exprBuilder);
	awst::SourceLocation loc(m_sourceFile);
	auto dispatchMethods = FunctionPointerBuilder::generateDispatchMethods(
		*m_exprBuilder, m_contractId, loc, _contractNode.methods);
	awst::appendAll(_contractNode.methods, dispatchMethods);
	auto& registry = m_exprBuilder->functionPointers;
	registry.builtTargets = registry.targets;
	registry.builtNextId = registry.nextId;
	registry.reset();

	// Drain any Subroutines emitted for reachable Yul functions so the
	// contract-builder caller picks them up.
	awst::appendAll(m_dispatchSubroutines, std::exchange(m_typeMapper.artifacts().pendingYulSubroutines, {}));
}

/// Hard error, for now: a Yul `return`/`stop` that can run during contract
/// creation. On EVM the constructor is initcode, and whatever it returns becomes
/// the deployed code: `return(p, s)` deploys memory [p, p+s) instead of the
/// compiled contract (data-contract / metamorphic constructors), `stop()` deploys
/// empty code, and every later call finds that code, not the contract's
/// functions. An AVM application's program is fixed by its create transaction,
/// so lowering it as a plain halt would end creation and deploy the whole
/// contract: a different contract, silently (EVM `f()` returns nothing, AVM 5).
/// Scope is solc's creation call graph, i.e. the EVM creation frame: the
/// constructors, their modifiers, initializers and every internal callee,
/// even one that also runs later (conservative; a halt that the constructor
/// never actually reaches is refused too). Self-calls and public library
/// calls return from their own frame and stay allowed. `canTerminate` is
/// solc's own fact: a reachable `return`/`stop`, directly or via a Yul function.
void ContractBuilder::rejectCreationHalts(solidity::frontend::ContractDefinition const& _contract)
{
	auto const& prepared = m_typeMapper.analysis().preparedAssemblies;
	for (auto const* assembly: SolcFacts::creationAssemblies(_contract))
		if (auto found = prepared.find(assembly->id());
			found != prepared.end() && found->second->facts.canTerminate)
			EvmFeaturePolicy::report(
				EvmFeature::CreationHalt, m_typeMapper.profile(), makeLoc(assembly->location()));
}

void ContractBuilder::rejectArc4SignatureCollisions(
	solidity::frontend::ContractDefinition const& _contract)
{
	using namespace solidity::frontend;
	if (m_typeMapper.profile().contractAbi == ContractAbi::Evm || m_logicSig
		|| _contract.contractKind() != ContractKind::Contract)
		return;
	std::map<std::string, std::string> seen; // ARC-4 signature -> solc signature
	for (auto const& [_, type]: _contract.interfaceFunctionList())
	{
		if (!type->hasDeclaration())
			continue;
		auto const* declaration = &type->declaration();
		std::string arc4;
		if (auto const* function = dynamic_cast<FunctionDefinition const*>(declaration))
		{
			if (auto const* resolved = SolcFacts::resolveVirtualIn(*function, _contract)) function = resolved;
			declaration = function;
			arc4 = SelectorSemantics::buildMethodSelector(*m_exprBuilder, function);
		}
		else
			arc4 = SelectorSemantics::buildMethodSelector(*m_exprBuilder, declaration->name(), *type);
		std::string solidity = declaration->name() + "(";
		for (auto const* parameter: type->parameterTypes())
			solidity += (solidity.back() == '(' ? "" : ",") + parameter->toString(true);
		solidity += ")";
		auto [it, fresh] = seen.emplace(arc4, solidity);
		if (fresh)
			continue;
		Logger::instance().error("`" + it->second + "` and `" + solidity + "` of contract `"
			+ _contract.name() + "` share the ARC-4 method signature `" + arc4
			+ "`: ARC-4 publishes integers of up to 64 bits as uint64, signed integers as unsigned, "
			"and user-defined value types as their underlying type. Rename one of them, or compile "
			"with --contract-abi evm", makeLoc(declaration->location()));
	}
}

void ContractBuilder::rejectArc28EventCollisions(
	solidity::frontend::ContractDefinition const& _contract)
{
	using namespace solidity::frontend;
	if (m_typeMapper.profile().evmEvents || m_logicSig || _contract.contractKind() != ContractKind::Contract)
		return;
	std::map<std::string, std::string> seen; // ARC-28 signature -> solc signature
	for (auto const* event: _contract.interfaceEvents())
	{
		if (event->isAnonymous())
			continue;
		std::string arc28 = SelectorSemantics::eventSignature(*m_exprBuilder, *event);
		std::string solidity = event->functionType(true)->externalSignature();
		auto [it, fresh] = seen.emplace(arc28, solidity);
		if (fresh || it->second == solidity)
			continue;
		Logger::instance().error("events `" + it->second + "` and `" + solidity + "` of contract `"
			+ _contract.name() + "` log the same ARC-28 event signature `" + arc28
			+ "`: ARC-28 fields take their ARC-4 types. "
			"Rename one of them, or compile with --events evm", makeLoc(event->location()));
	}
}

std::shared_ptr<awst::Contract> ContractBuilder::build(
	solidity::frontend::ContractDefinition const& _contract,
	StorageLayout const& _layout,
	bool _emitEvmStorageRuntime
)
{
	BuildArtifacts::ContractScope emissions(m_typeMapper.artifacts());
	m_typeMapper.artifacts().contract().location = makeLoc(_contract.location());
	awst::NameGen::Scope namingScope;
	m_contractName = beginContract(_contract);
	rejectCreationHalts(_contract);
	std::set<int64_t> const overriddenIds = collectOverloadedNames(_contract);
	// One layout feeds state access, inline-assembly slot routing and runtime-dispatch generation: solc's exact
	// logical layout. StorageMapper binds declarations to physical AVM storage separately.
	m_exprBuilder = std::make_unique<ContractContext>(m_typeMapper, m_storageMapper, m_sourceFile, m_contractName,
		m_overloadedNames, m_functionPointers, _contract, _layout);
	rejectArc4SignatureCollisions(_contract);
	rejectArc28EventCollisions(_contract);
	// The lifecycle routes are recognized by name.
	for (auto const& [_, type]: _contract.interfaceFunctionList())
		if (type->hasDeclaration() && lifecycleRoute(type->declaration().name()))
			Logger::instance().error("`" + type->declaration().name() + "` is reserved for puya-sol's construction routes",
				makeLoc(type->declaration().location()));
	registerHostBoundFunctionNames();
	createFunctionContexts();

	auto contract = makeContractNode(_contract);
	buildPrograms(_contract, *contract);

	std::set<std::string> translatedFunctions;
	buildFunctions(_contract, *contract, overriddenIds, translatedFunctions, false);
	// Getters before inherited functions so `uint256 public override test` beats
	// an inherited `function test()`.
	buildPublicStateVariableGetters(_contract, *contract, translatedFunctions);
	buildFunctions(_contract, *contract, overriddenIds, translatedFunctions, true);

	buildHostBoundFunctions(*contract);
	// Close the concrete-implementation worklist before generating dispatchers.
	emitSuperSubroutines(*contract);

	// The storage runtime (__storage_read/__storage_write and the helpers above them).
	auto const dynArrayShapeCount = m_typeMapper.artifacts().contract().dynArrayShapes.size()
		+ m_typeMapper.artifacts().contract().wordArrayStores.size() + m_typeMapper.artifacts().contract().wordArrayLoads.size();
	if (_emitEvmStorageRuntime)
		buildEvmSlotStorageDispatch(_layout);

	emitFunctionPointerDispatch(*contract);
	buildRouters(_contract, *contract);
	// Attach after hosted/base implementations too: those bodies can request
	// helpers after router construction. All references retain one host-local ID.
	for (auto& method: m_typeMapper.artifacts().contract().pendingHelpers)
	{
		method.cref = contract->id;
		contract->methods.push_back(std::move(method));
	}
	// Codec instances are emitted above; a shape met later has no subroutine.
	if (m_typeMapper.artifacts().contract().dynArrayShapes.size() + m_typeMapper.artifacts().contract().wordArrayStores.size()
		+ m_typeMapper.artifacts().contract().wordArrayLoads.size() != dynArrayShapeCount)
		throw std::logic_error("dynamic-array codec shape recorded after the storage runtime was emitted");
	ExecutionContext::wrapApprovalProgram(m_typeMapper, *contract);
	if (m_delegateNeeds)
	{
		// Complete only now: every body (hosted, base, helpers) has lowered.
		unsigned needs = m_typeMapper.artifacts().contract().delegateNeeds;
		// The slot hash this program derives hashed slots with: a caller's __dlg_open compares it with its own
		// before delegating.
		if (m_typeMapper.profile().storageHashSha256) needs |= static_cast<unsigned>(ExecutionContext::sha256SlotsBit);
		m_delegateNeeds->value = std::to_string(needs);
		m_delegateNeeds.reset();
	}
	m_typeMapper.artifacts().pendingScratchReservations.push_back({contract,
		std::move(m_typeMapper.artifacts().contract().scratchSlots),
		std::move(m_memoryInit)});

	return contract;
}

/// Emits the EVM-slot storage runtime (EvmSlotCodec) as root subroutines.
void ContractBuilder::buildEvmSlotStorageDispatch(
	StorageLayout const& _layout
)
{
	awst::SourceLocation loc(m_sourceFile);
	// The dynamic-array codec: the generic form and one instance per element
	// shape met by the contract's bodies
	// (EvmSlotCodec::selectDynArrayCodec keeps one form per program).
	auto const elemShapes = m_typeMapper.artifacts().contract().dynArrayShapes;
	EvmSlotCodec codec{loc, m_typeMapper};
	for (bool write: {false, true}) codec.emitStorageWord(m_dispatchSubroutines, write);
	for (bool write: {false, true}) codec.emitBytesCodec(m_dispatchSubroutines, write);
	for (bool write: {false, true}) codec.emitDynamicArrayCodec(m_dispatchSubroutines, write, std::nullopt);
	for (auto const& elemShape: elemShapes)
		for (bool write: {false, true}) codec.emitDynamicArrayCodec(m_dispatchSubroutines, write, elemShape);
	for (unsigned const wordsPerElement: m_typeMapper.artifacts().contract().wordArrayStores)
		codec.emitWordArrayStore(m_dispatchSubroutines, wordsPerElement);
	for (unsigned const wordsPerElement: m_typeMapper.artifacts().contract().wordArrayLoads)
		codec.emitWordArrayLoad(m_dispatchSubroutines, wordsPerElement);
	codec.emitPageMethods(m_dispatchSubroutines);
	codec.emitBytesElementMethods(m_dispatchSubroutines);
	codec.emitSpanMethods(m_dispatchSubroutines);
	// Constant-slot callers take the keyed flavour (StorageAccessSpecializer).
	EvmSlotCodec keyed{loc, m_typeMapper, true};
	for (bool write: {false, true}) keyed.emitBytesCodec(m_dispatchSubroutines, write);
	keyed.emitBytesElementMethods(m_dispatchSubroutines);

	Logger::instance().debug("Generated the EVM-slot storage runtime for "
		+ std::to_string(_layout.totalSlots()) + " declared slots", loc);
}

} // namespace puyasol::builder
