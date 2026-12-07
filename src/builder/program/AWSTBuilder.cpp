#include <map>
#include <set>
#include "builder/solc/SourceLocConvert.h"
#include "awst/NameGen.h"
#include "builder/program/AWSTBuilder.h"
#include "builder/avm/ExecutionContext.h"
#include "builder/postpasses/PostPasses.h"
#include "builder/storage/slot/runtime/EvmSlotCodec.h"
#include "builder/storage/StorageLayout.h"
#include "builder/calls/ApplicationCall.h"
#include "builder/memory/EvmMemoryAccess.h"
#include "builder/memory/StorageMemoryCopy.h"
#include "builder/solc/SolcFacts.h"
#include "builder/types/SolIntType.h"
#include "awst/Termination.h"
#include "awst/StatementWalk.h"
#include "awst/TypeCheck.h"
#include "awst/Visit.h"
#include "builder/solc/FunctionNames.h"
#include "builder/program/SubroutineRegistry.hpp"
#include "builder/calls/CallResolver.h"
#include "builder/avm/Ripemd160Builder.h"
#include "builder/calls/AsaIntrinsics.h"
#include "builder/storage/StorageMapper.h"
#include "builder/avm/ReentryOverlay.h"
#include "builder/storage/TransientStorage.h"
#include "builder/ast/SolStatement.h"
#include "builder/program/ContractBuilder.h"
#include "builder/router/LifecycleRoutes.h"
#include "builder/calls/FunctionPointerBuilder.h"
#include "builder/types/Arc4Defaults.h"
#include "builder/solc/SolcTypes.h"
#include "AvmLimits.h"
#include "Logger.h"

#include <libsolidity/ast/AST.h>
#include <libsolidity/ast/ASTVisitor.h>

namespace puyasol::builder
{


namespace
{
/// Every `--ensure-budget` key must name a function, public getter or `__postInit` of a program that is built: by
/// bare name (all overloads) or by full signature. One that names only code of a contract that is not built applies
/// to nothing and says so.
void rejectUnmatchedEnsureBudget(solidity::frontend::CompilerStack const& _compiler,
	std::map<std::string, uint64_t> const& _ensureBudget, SourceAnalysis const& _analysis,
	ProgramSelection const& _selection)
{
	using namespace solidity::frontend;
	if (_ensureBudget.empty()) return;
	struct Keys
	{
		std::set<std::string> keys{lifecycleName(LifecycleRoute::PostInit)};
		void function(FunctionDefinition const& _function)
		{
			TypePointers types;
			for (auto const& parameter: _function.parameters()) types.push_back(parameter->type());
			keys.insert(ContractBuilder::budgetName(_function));
			keys.insert(ContractBuilder::budgetSignature(ContractBuilder::budgetName(_function), types));
		}
		void getter(VariableDeclaration const& _variable)
		{
			if (_variable.isStateVariable() && _variable.isPartOfExternalInterface())
				if (auto const* getter = _variable.functionType(false))
				{
					keys.insert(_variable.name());
					keys.insert(ContractBuilder::budgetSignature(_variable.name(), getter->parameterTypes()));
				}
		}
	};
	// What the built programs hold: their contracts' functions and getters, bases included, and the free and
	// library functions they reach.
	Keys built;
	for (auto const* program: _selection.programs)
	{
		for (auto const* base: program->annotation().linearizedBaseContracts)
		{
			for (auto const* function: base->definedFunctions()) built.function(*function);
			for (auto const* variable: base->stateVariables()) built.getter(*variable);
		}
		for (auto id: _analysis.reachableCallablesByContract.at(program->id()))
			if (auto found = _analysis.functionDeclarations.find(id);
				found != _analysis.functionDeclarations.end() && found->second)
				built.function(*found->second);
	}
	struct Visitor: ASTConstVisitor
	{
		Keys all;
		bool visit(FunctionDefinition const& _function) override { all.function(_function); return false; }
		bool visit(VariableDeclaration const& _variable) override { all.getter(_variable); return false; }
	} visitor;
	for (auto const& sourceName: _compiler.sourceNames())
		_compiler.ast(sourceName).accept(visitor);
	for (auto const& [key, _]: _ensureBudget)
		if (!visitor.all.keys.contains(key))
			Logger::instance().error("--ensure-budget '" + key
				+ "' matches no function or public getter (use a name or a signature such as f(uint256))");
		else if (!built.keys.contains(key))
			Logger::instance().error("--ensure-budget '" + key + "' names only functions of contracts that are not "
				"built (declared in an imported file and needed by no program): give their file with --source");
}

/// A program holds the programs of the contracts it creates, so a contract that creates itself, directly or
/// through others, cannot be built. solc forbids that within contracts; through a public library function it
/// is allowed there, because the library is other code. Here such a function is compiled into its caller
/// unless the library is linked. The backend refuses the cycle when the creations are reachable in the built
/// programs; this names the library functions on it and the way out beforehand, as a warning.
void warnOfCreationCycles(std::map<std::string, std::map<std::string, BuildArtifacts::CreationSite>> const& _creates)
{
	std::set<std::string> done;
	std::vector<std::string> path;
	std::function<bool(std::string const&)> walk = [&](std::string const& _program) {
		auto const onPath = std::find(path.begin(), path.end(), _program);
		if (onPath != path.end())
		{
			std::string steps;
			std::set<std::string> libraries;
			for (auto it = onPath; it != path.end(); ++it)
			{
				auto const& next = std::next(it) == path.end() ? _program : *std::next(it);
				auto const& site = _creates.at(*it).at(next);
				steps += (steps.empty() ? "" : ", ") + *it + " creates " + next
					+ (site.libraryFunction.empty() ? "" : " in " + site.libraryFunction);
				if (!site.libraryFunction.empty())
					libraries.insert(site.libraryFunction.substr(0, site.libraryFunction.find('.')));
			}
			std::string flags;
			for (auto const& library: libraries) flags += " --link-library " + library;
			Logger::instance().warning("contract " + _program + " would hold its own program: " + steps
				+ ". A public library function is compiled into the contract that calls it; deploy the library "
				"on its own with --delegatable --delegate-calls" + flags, _creates.at(path.back()).at(_program).location);
			return true;
		}
		auto const created = _creates.find(_program);
		if (created == _creates.end() || !done.insert(_program).second) return false;
		path.push_back(_program);
		for (auto const& [child, _]: created->second)
			if (walk(child)) return true;
		path.pop_back();
		return false;
	};
	for (auto const& [program, _]: _creates)
		if (walk(program)) return;
}

/// Every `--link-library` name must be a library of this compilation.
void rejectUnknownLinkedLibraries(
	solidity::frontend::CompilerStack const& _compiler, std::set<std::string> const& _linked)
{
	std::set<std::string> libraries;
	for (auto const& sourceName: _compiler.sourceNames())
		for (auto const* contract: solidity::frontend::ASTNode::filteredNodes<solidity::frontend::ContractDefinition>(
				_compiler.ast(sourceName).nodes()))
			if (contract->isLibrary()) libraries.insert(contract->name());
	for (auto const& name: _linked)
		if (!libraries.contains(name))
			Logger::instance().error("--link-library '" + name + "' names no library in the compiled sources");
}

/// A contract that calls itself is built with delegate copies, which change how it is deployed (a creator account
/// of its own, its runtime program published in a box): only when --self-calls, or --delegatable with
/// --delegate-calls, asks for them.
/// Whether every program can be built.
bool rejectUnrequestedSelfCalls(CompilationSession const& _session)
{
	auto const& profile = _session.profile();
	if ((profile.delegatable && profile.delegateCalls) || profile.selfCalls) return true;
	bool built = true;
	for (auto const* contract: _session.selection().programs)
	{
		if (contract->isLibrary()) continue;
		auto const site = _session.analysis().selfCallSite(contract->id());
		if (!site.node) continue;
		Logger::instance().error("contract `" + contract->name() + "` "
			+ (site.pointer ? "takes an external function of its own as a value here and calls external function "
				"pointers, so it can call itself" : "calls itself here")
			+ ", which an AVM application cannot do. With --self-calls the call runs in a transient copy of the "
			"program and the contract is deployed differently (see --self-calls in the options reference). An "
			"internal call (`f()` for `this.f()`) needs no option",
			_session.sourceMap.toAwstLoc(contract->sourceUnitName(), site.node->location()));
		built = false;
	}
	return built;
}

/// The contracts of imported files that are not built, and how to have one built. With nothing to build, an error.
void reportUnreached(ProgramSelection const& _selection)
{
	if (_selection.unreached.empty()) return;
	std::string names;
	for (auto const* contract: _selection.unreached)
		names += (names.empty() ? "`" : ", `") + contract->name() + "` (" + contract->sourceUnitName() + ")";
	std::string const remedy = "; give a file with --source to build what it declares";
	if (_selection.programs.empty())
		Logger::instance().error("the given source files declare no contract to build. Declared in the files they "
			"import, and built only when a contract of a given file creates or links them: " + names + remedy);
	else
		Logger::instance().info("not built, declared in an imported file and needed by no program: " + names + remedy);
}

/// A reachable, implemented free or library function.
bool reachableFreestanding(solidity::frontend::FunctionDefinition const& _function, ProgramPlan const& _program)
{
	return _function.isImplemented() && !_function.isConstructor() && isFreeOrLibraryFunction(_function)
		&& _program.reachableCallableIds.contains(_function.id());
}

} // namespace

void AWSTBuilder::collectHostBoundFunctions(solidity::frontend::ContractDefinition const& _contract)
{
	std::map<int64_t, solidity::frontend::FunctionDefinition const*> candidates;
	std::set<int64_t> members;
	for (auto const& [id, function]: m_session.program().functionDeclarations)
	{
		// A deployable library's own functions are its program's methods already.
		if (!reachableFreestanding(*function, m_session.program()) || function->annotation().contract == &_contract)
			continue;
		candidates.emplace(id, function);
		// An ARC-4 facade function and an AVM intrinsic are lowered where they are called.
		if (CallResolver::loweredAtCall(m_session.analysis(), *function)) continue;
		// solc compiles an internal library function and a free function into the contract that calls them:
		// each is a member of that contract here too, so whatever it calls can be the contract's.
		members.insert(id);
	}

	// A facade function or an intrinsic whose Solidity body calls a member is built as a member too.
	std::vector<int64_t> pending(members.begin(), members.end());
	for (size_t i = 0; i < pending.size(); ++i)
		if (auto it = m_session.program().callers.find(pending[i]); it != m_session.program().callers.end())
			for (auto caller: it->second)
				if (candidates.count(caller) && members.insert(caller).second)
					pending.push_back(caller);

	for (auto const& [id, function]: candidates)
		if (members.count(id))
			m_hostBoundFunctions.push_back(function);
}

namespace
{

/// The function the `logicsig` modifier marks, else the only public one, resolved through inheritance and overloads.
solidity::frontend::FunctionDefinition const* logicSigFunction(solidity::frontend::ContractDefinition const& contract)
{
	using namespace solidity::frontend;
	auto const* marker = SolcFacts::logicSigMarker(contract);
	std::map<int64_t, FunctionDefinition const*> entries, marked;
	for (auto const& [_, type]: contract.interfaceFunctionList())
		if (type->hasDeclaration())
			if (auto const* function = dynamic_cast<FunctionDefinition const*>(&type->declaration()))
			{
				if (auto const* resolved = SolcFacts::resolveVirtualIn(*function, contract)) function = resolved;
				entries.emplace(function->id(), function);
				for (auto const& invocation: function->modifiers())
					if (SolcFacts::resolveModifier(*invocation, &contract) == marker)
						marked.emplace(function->id(), function);
			}
	auto const& candidates = marked.empty() ? entries : marked;
	if (candidates.size() != 1) return nullptr;
	auto const* function = candidates.begin()->second;
	if (function->returnParameters().size() != 1 || !typeAs<BoolType>(function->returnParameters()[0]->type()))
		return nullptr;
	return function;
}

/// The entry's routed method: the entry-check wrapper when its parameters need checks (prependAbiEntryChecks), else
/// the function's own, whose name may have an overload suffix. Its parameters are the transaction's arguments, which
/// Puya reads with `arg i` (a LogicSignature program's parameters).
awst::ContractMethod const* logicSigEntry(
	solidity::frontend::FunctionDefinition const& function, awst::Contract const& translated)
{
	for (auto const& method: translated.methods)
		if (method.memberName == "__puyasol_abi_entry_" + std::to_string(function.id()))
			return &method;
	for (auto const& method: translated.methods)
		if (method.returnType == awst::WType::boolType() && (method.memberName == overloadedName(function, false)
				|| method.memberName == overloadedName(function, true)))
			return &method;
	return nullptr;
}

std::shared_ptr<awst::LogicSignature> makeLogicSignature(
	awst::Contract const& _awstContract, awst::ContractMethod const& _entry)
{
	auto program = std::make_shared<awst::Subroutine>();
	program->sourceLocation = _entry.sourceLocation;
	program->id = _awstContract.id;
	program->name = _entry.memberName;
	program->args = _entry.args;
	program->returnType = _entry.returnType;
	// A block of its own: the program's start takes the entry initialization (AWSTBuilder::buildProgram), which a
	// helper made from the same method does not run.
	program->body = awst::makeBlock(_entry.body->sourceLocation, _entry.body->body);
	program->documentation = _entry.documentation;
	program->pure = _entry.pure;

	auto lsig = std::make_shared<awst::LogicSignature>();
	lsig->sourceLocation = _awstContract.sourceLocation;
	lsig->id = _awstContract.id;
	lsig->shortName = _awstContract.name;
	lsig->program = std::move(program);
	lsig->docstring = _awstContract.description;
	lsig->reservedScratchSpace = _awstContract.reservedScratchSpace;
	lsig->avmVersion = _awstContract.avmVersion;
	return lsig;
}

/// LogicSig: AVM lsig instead of stateful app. The entry function (logicsig
/// modifier, or sole public method) becomes the program; application-only
/// opcodes and fields (state, boxes, logs, inner txns, ...) fail downstream.
void emitLogicSignature(
	solidity::frontend::ContractDefinition const& _contract,
	awst::Contract const& _awstContract,
	bool _evmProfile,
	std::vector<std::shared_ptr<awst::RootNode>>& _roots)
{
	auto const* function = logicSigFunction(_contract);
	auto const* entry = function ? logicSigEntry(*function, _awstContract) : nullptr;
	if (!entry)
	{
		Logger::instance().error(
			"contract `" + _contract.name() + "` is LogicSig but has no single public/external entry that returns "
			"bool — mark exactly one with the bundled `logicsig` modifier",
			_awstContract.sourceLocation);
		return;
	}
	// Under the EVM profile the parameters are the values the EVM router decodes from calldata, not ARC-4 arguments.
	if (_evmProfile && !function->parameters().empty())
	{
		Logger::instance().error("the entry of logic signature `" + _contract.name() + "` takes parameters, which are "
			"the transaction's arguments as ARC-4 values: build it under the ARC-4 profile (the default), not "
			"--contract-abi evm", entry->sourceLocation);
		return;
	}
	auto lsig = makeLogicSignature(_awstContract, *entry);
	// A LogicSignature has no instance methods. Retain only its reachable helper
	// closure and relocate instance calls to unique root subroutine identities.
	std::map<std::string, awst::ContractMethod const*> methods;
	for (auto const& method: _awstContract.methods) methods.emplace(method.memberName, &method);
	std::vector<std::shared_ptr<awst::Subroutine>> pending{lsig->program};
	std::set<std::string> included;
	for (size_t i = 0; i < pending.size(); ++i)
		awst::visitExpressions(*pending[i]->body, [&](awst::Expression& expression) {
			auto* call = dynamic_cast<awst::SubroutineCallExpression*>(&expression);
			if (!call) return;
			auto const* target = std::get_if<awst::InstanceMethodTarget>(&call->target);
			if (!target) return;
			std::string name = target->memberName;
			auto found = methods.find(name);
			if (found == methods.end()) throw std::logic_error("Unresolved LogicSig helper: " + name);
			std::string id = _awstContract.id + ".lsig." + name;
			call->target = awst::SubroutineID{id};
			if (included.insert(name).second)
			{
				auto sub = makeLogicSignature(_awstContract, *found->second)->program;
				sub->id = id;
				pending.push_back(std::move(sub));
			}
		});
	for (size_t i = 1; i < pending.size(); ++i) _roots.push_back(std::move(pending[i]));
	_roots.push_back(std::move(lsig));
	Logger::instance().debug("Emitted LogicSignature: " + _contract.name());
}

/// A contract without public methods, receive or fallback still needs one
/// ARC4 method for puya to route and publish ARC-56: a bare NoOp create
/// (what deployment is; the approval program answers it before routing).
/// Every call after creation is then rejected, as on EVM.
void appendDummyArc4Method(awst::Contract& _awstContract)
{
	awst::ContractMethod dummy(_awstContract.id, "__dummy", awst::WType::boolType(), {}, _awstContract.sourceLocation);
	dummy.body->body.push_back(awst::makeReturnStatement(awst::makeTrue(dummy.sourceLocation), dummy.sourceLocation));

	awst::ARC4BareMethodConfig config;
	config.sourceLocation = dummy.sourceLocation;
	config.allowedCompletionTypes = {static_cast<int>(awst::OnCompletionAction::NoOp)};
	config.create = static_cast<int>(awst::ARC4CreateOption::Require);
	dummy.arc4MethodConfig = config;

	_awstContract.methods.push_back(std::move(dummy));
}

/// Emit the (concrete) contract; one without a public method gets the dummy route first.
void emitDeployableContract(std::shared_ptr<awst::Contract> _awstContract, std::vector<std::shared_ptr<awst::RootNode>>& _roots)
{
	if (std::none_of(_awstContract->methods.begin(), _awstContract->methods.end(),
		[](awst::ContractMethod const& method) { return method.arc4MethodConfig.has_value(); }))
		appendDummyArc4Method(*_awstContract);
	_roots.push_back(std::move(_awstContract));
}

/// Each expression body the program's contract reaches (its methods, then the
/// subroutines they call: a root it never calls is left out).
void forEachBody(std::vector<std::shared_ptr<awst::RootNode>> const& _roots, std::function<void(awst::Statement&)> const& _body)
{
	auto const reached = reachableSubroutines(_roots, /*_includeLsig=*/false);
	awst::forEachRootBody(_roots, [&](awst::Block& _block, auto const&, awst::Subroutine* _sub) {
		if (!_sub || reached.contains(_sub->id)) _body(_block);
	}, /*_includeClear=*/true, /*_includeLsig=*/false);
}

bool hasLoop(awst::Block& _block)
{
	bool found = false;
	for (auto& statement: _block.body)
		awst::forEachChildBlock(*statement, [&](awst::Block& _child, bool _loopBody) { found = found || _loopBody || hasLoop(_child); });
	return found;
}

/// A generated helper the program calls from one site, outside any cycle,
/// leaves inlining to Puya's single-use rule instead of staying forced:
/// unless it loops (an inlined loop costs the caller's frame more than the
/// call) or its arguments are all constants (Puya would fold the body into
/// constants larger than it).
void relaxSingleUseHelpers(std::vector<std::shared_ptr<awst::RootNode>> const& _roots,
	std::map<std::string, std::shared_ptr<awst::Subroutine>> const& _helpers)
{
	std::map<std::string, size_t> calls;
	std::map<std::string, bool> constantCall;
	std::map<std::string, std::set<std::string>> callees;
	// A constant behind value-preserving wrappers (cast, copy, single evaluation) is still one.
	auto constant = [](awst::Expression const& _e) {
		auto const* e = &_e;
		for (;;)
			if (auto const* cast = dynamic_cast<awst::ReinterpretCast const*>(e)) e = cast->expr.get();
			else if (auto const* copy = dynamic_cast<awst::Copy const*>(e)) e = copy->value.get();
			else if (auto const* single = dynamic_cast<awst::SingleEvaluation const*>(e)) e = single->source.get();
			else return awst::isConstantExpression(e);
	};
	// Calls from code the program reaches: an unreachable caller is not a use.
	auto const reached = reachableSubroutines(_roots, /*_includeLsig=*/true);
	awst::forEachRootBody(_roots, [&](awst::Block& _body, auto const&, awst::Subroutine* _sub) {
		if (_sub && !reached.contains(_sub->id)) return;
		awst::visitExpressions(std::as_const(_body), [&](awst::Expression const& _e) {
			auto const* id = awst::subroutineIdOf(_e);
			if (!id) return;
			++calls[id->target];
			auto const& args = static_cast<awst::SubroutineCallExpression const&>(_e).args;
			constantCall[id->target] = std::all_of(args.begin(), args.end(), [&](auto const& _a) { return constant(*_a.value); });
			if (_sub) callees[_sub->id].insert(id->target);
		});
	});
	auto cyclic = [&](std::string const& _id) {
		std::set<std::string> seen;
		std::vector<std::string> pending(callees[_id].begin(), callees[_id].end());
		while (!pending.empty())
		{
			auto next = std::move(pending.back());
			pending.pop_back();
			if (next == _id) return true;
			if (seen.insert(next).second) pending.insert(pending.end(), callees[next].begin(), callees[next].end());
		}
		return false;
	};
	for (auto const& [_, sub]: _helpers)
		if (sub->inlineOpt == false && calls[sub->id] == 1 && !constantCall[sub->id] && !cyclic(sub->id)
			&& sub->body && !hasLoop(*sub->body))
			sub->inlineOpt.reset();
}

/// A biguint width check, `bitlen(x) <= N` or `x <= 2^N - 1`, has one form per program
/// and width: the constant compare when the checks outnumber the bytes the constant
/// costs (about 1 B saved per check), `bitlen` otherwise. Constants seen in the AWST
/// are no evidence the constant survives (Puya folds many), so they only pick
/// `x < 2^N` over `x <= 2^N - 1`, which costs one byte when wrong.
void chooseWidthChecks(std::vector<std::shared_ptr<awst::RootNode>> const& _roots)
{
	auto maxOf = [](uint64_t _bits) { return ((solidity::bigint(1) << _bits) - 1).str(); };
	auto powOf = [](uint64_t _bits) { return (solidity::bigint(1) << _bits).str(); };
	auto bitsOfMax = [](std::string const& _value) -> std::optional<uint64_t> {
		solidity::bigint const next = solidity::bigint(_value) + 1;
		auto const bits = boost::multiprecision::msb(next);
		if (next != (solidity::bigint(1) << bits) || bits == 0 || bits > avm::maxBiguintBits || bits % 8)
			return std::nullopt;
		return static_cast<uint64_t>(bits);
	};
	// N, for either spelling.
	auto widthCheck = [&](awst::Expression const& _e) -> std::optional<uint64_t> {
		auto const* compare = dynamic_cast<awst::NumericComparisonExpression const*>(&_e);
		if (!compare || compare->op != awst::NumericComparison::Lte) return std::nullopt;
		auto const* bound = dynamic_cast<awst::IntegerConstant const*>(compare->rhs.get());
		if (!bound) return std::nullopt;
		if (auto const* call = dynamic_cast<awst::IntrinsicCall const*>(compare->lhs.get());
			call && call->opCode == "bitlen" && call->stackArgs.size() == 1
			&& call->stackArgs[0]->wtype == awst::WType::biguintType())
		{
			auto const bits = awst::uint64Literal(bound);
			if (!bits || *bits == 0 || *bits > avm::maxBiguintBits || *bits % 8) return std::nullopt;
			return bits;
		}
		if (compare->lhs->wtype != awst::WType::biguintType() || bound->wtype != awst::WType::biguintType())
			return std::nullopt;
		return bitsOfMax(bound->value);
	};
	std::map<uint64_t, size_t> checks;
	std::set<awst::Expression const*> bounds;
	std::map<std::string, size_t> constants; // decimal value -> uses outside the checks
	forEachBody(_roots, [&](awst::Statement& _body) {
		awst::visitExpressions(std::as_const(_body), [&](awst::Expression const& _e) {
			if (auto bits = widthCheck(_e))
			{
				++checks[*bits];
				bounds.insert(static_cast<awst::NumericComparisonExpression const&>(_e).rhs.get());
			}
			if (bounds.contains(&_e)) return;
			if (auto const* constant = dynamic_cast<awst::IntegerConstant const*>(&_e);
				constant && constant->wtype == awst::WType::biguintType())
				++constants[constant->value];
			else if (auto const* bytes = dynamic_cast<awst::BytesConstant const*>(&_e);
				bytes && !bytes->value.empty() && bytes->value.size() <= 65)
			{
				solidity::bigint value = 0;
				for (uint8_t byte: bytes->value) value = (value << 8) | byte;
				++constants[value.str()];
			}
		});
	});
	forEachBody(_roots, [&](awst::Statement& _body) {
		awst::visitExpressions(_body, [&](awst::Expression& _e) {
			auto bits = widthCheck(_e);
			if (!bits) return;
			auto& compare = static_cast<awst::NumericComparisonExpression&>(_e);
			auto const loc = compare.rhs->sourceLocation;
			std::shared_ptr<awst::Expression> operand = compare.lhs;
			if (auto* call = dynamic_cast<awst::IntrinsicCall*>(operand.get()); call && call->opCode == "bitlen")
				operand = call->stackArgs[0];
			if (checks[*bits] > *bits / 8 + 2)
			{
				bool const pow = !constants[maxOf(*bits)] && constants[powOf(*bits)];
				compare.lhs = std::move(operand);
				compare.rhs = awst::makeIntegerConstant(pow ? powOf(*bits) : maxOf(*bits), loc, awst::WType::biguintType());
				compare.op = pow ? awst::NumericComparison::Lt : awst::NumericComparison::Lte;
			}
			else if (compare.lhs == operand)
			{
				compare.lhs = awst::makeIntrinsicCall("bitlen", awst::WType::uint64Type(), loc, {}, {std::move(operand)});
				compare.rhs = awst::makeIntegerConstant(*bits, loc);
			}
		});
	});
}

/// Word-write helpers take their value unpadded when they zero-extend it themselves.
/// The page write always does; the memory word writes do per program,
/// when most of their call sites pass a padded value (an already full word would
/// pay the extra `b|`).
void padInsideWordWrites(std::vector<std::shared_ptr<awst::RootNode>> const& _roots)
{
	std::set<std::string> const padding{storageRoutineId(StorageRoutine::PageWrite)};
	std::set<std::string> const memory{
		EvmMemoryAccess::memoryHelperId(true, EvmMemoryAccess::MemoryHelper::Word),
		EvmMemoryAccess::memoryHelperId(true, EvmMemoryAccess::MemoryHelper::UnalignedWord)};
	auto bzero32 = [](awst::Expression const& _e) {
		auto const* call = dynamic_cast<awst::IntrinsicCall const*>(&_e);
		auto const* count = call && call->opCode == "bzero" && call->stackArgs.size() == 1
			? dynamic_cast<awst::IntegerConstant const*>(call->stackArgs[0].get()) : nullptr;
		return awst::uint64Literal(count);
	};
	// The value before its zero-extension to 32 bytes, or null.
	auto unpadded = [&](awst::Expression const& _e) -> std::shared_ptr<awst::Expression> {
		if (auto const* bytes = dynamic_cast<awst::BytesConstant const*>(&_e); bytes && bytes->value.size() == 32)
		{
			auto first = std::find_if(bytes->value.begin(), bytes->value.end(), [](uint8_t b) { return b != 0; });
			return awst::makeBytesConstant({first, bytes->value.end()}, _e.sourceLocation);
		}
		auto const* call = dynamic_cast<awst::IntrinsicCall const*>(&_e);
		if (!call || call->stackArgs.size() != 2) return nullptr;
		auto const pad = bzero32(*call->stackArgs[0]);
		if (call->opCode == "b|" && pad == 32) return call->stackArgs[1];
		if (call->opCode == "concat" && pad && awst::staticByteWidth(*call->stackArgs[1]) == int(32 - *pad))
			return call->stackArgs[1];
		return nullptr;
	};
	struct Sites { std::vector<awst::CallArg*> padded; size_t full = 0; };
	std::map<std::string, Sites> sites;
	forEachBody(_roots, [&](awst::Statement& _body) {
		awst::visitExpressions(_body, [&](awst::Expression& _e) {
			auto const* id = awst::subroutineIdOf(_e);
			if (!id || !(padding.contains(id->target) || memory.contains(id->target))) return;
			auto& args = static_cast<awst::SubroutineCallExpression&>(_e).args;
			if (args.empty()) return;
			auto& site = sites[id->target];
			if (unpadded(*args.back().value)) site.padded.push_back(&args.back());
			else ++site.full;
		});
	});
	for (auto& [target, site]: sites)
	{
		if (site.padded.empty()) continue;
		if (memory.contains(target))
		{
			if (site.padded.size() < site.full) continue;
			for (auto const& root: _roots)
				if (auto* sub = dynamic_cast<awst::Subroutine*>(root.get()); sub && sub->id == target && sub->body)
				{
					auto const& loc = sub->sourceLocation;
					// The parameter the call sites pass last.
					auto const& parameter = sub->args.back();
					auto value = [&] { return awst::makeVarExpression(parameter.name, parameter.wtype, loc); };
					sub->body->body.insert(sub->body->body.begin(), awst::makeAssignmentStatement(value(),
						awst::makeZeroExtendToN(value(), 32, loc), loc));
				}
		}
		for (auto* arg: site.padded) arg->value = unpadded(*arg->value);
	}
}

} // namespace

namespace
{
/// Moves the evaluation counter past every SingleEvaluation id in `_roots`. A contract numbers its evaluations
/// in a naming scope of its own; when that ends the counter is back where it stood before the contract, and a
/// pass that adds an evaluation to one of the contract's bodies would repeat an id of that body. The backend
/// takes equal ids on equal sources for one evaluation.
void continueEvaluationIds(std::vector<std::shared_ptr<awst::RootNode>> const& _roots)
{
	int highest = 0;
	awst::forEachRootBody(_roots, [&](awst::Block& _body, std::vector<awst::SubroutineArgument> const&, awst::Subroutine*) {
		awst::visitExpressions(std::as_const(_body), [&](awst::Expression const& _expression) {
			if (auto const* once = dynamic_cast<awst::SingleEvaluation const*>(&_expression))
				highest = std::max(highest, once->id);
		});
	});
	while (awst::nextSingleEvalId() <= highest) {}
}

/// ARC-56 names an ARC4 method's arguments after its wire arguments. While lowering, a decoded parameter's wire
/// argument is `~arc4_<p>` and its decoded value `<p>` (what the body, its modifier links and Yul read), so neither
/// can meet a user's name. Once the program is built, the wire argument takes the parameter's own name and the
/// decoded value becomes `<p>~`, in every frame that holds `~arc4_<p>`: there a bare `<p>` can only be that
/// parameter (user locals are `name~<declId>`, generated locals carry `~`, Yul cannot shadow a parameter), and a
/// call argument named `~arc4_<p>` names the callee's renamed wire argument.
void publishArc4ArgumentNames(std::vector<std::shared_ptr<awst::RootNode>>& _roots)
{
	std::string const wirePrefix = awst::generatedName("arc4_");
	auto frame = [&](std::vector<awst::SubroutineArgument>& _args, awst::Statement* _body) {
		std::map<std::string, std::string> rename;
		auto wire = [&](std::string const& _name) {
			if (!_name.starts_with(wirePrefix)) return;
			auto parameter = _name.substr(wirePrefix.size());
			rename[_name] = parameter;
			rename.try_emplace(parameter, parameter + awst::kGeneratedMark);
		};
		for (auto const& arg: _args) wire(arg.name);
		if (_body)
			awst::visitExpressions(*_body, [&](awst::Expression& _e) {
				if (auto const* var = dynamic_cast<awst::VarExpression const*>(&_e)) wire(var->name);
			});
		auto apply = [&](std::string& _name) {
			if (auto it = rename.find(_name); it != rename.end()) _name = it->second;
		};
		for (auto& arg: _args) apply(arg.name);
		if (_body)
			awst::visitExpressions(*_body, [&](awst::Expression& _e) {
				if (auto* var = dynamic_cast<awst::VarExpression*>(&_e)) apply(var->name);
				else if (auto* call = dynamic_cast<awst::SubroutineCallExpression*>(&_e))
					for (auto& arg: call->args)
						if (arg.name && arg.name->starts_with(wirePrefix)) *arg.name = arg.name->substr(wirePrefix.size());
			});
	};
	for (auto& root: _roots)
		if (auto* contract = dynamic_cast<awst::Contract*>(root.get()))
		{
			frame(contract->approvalProgram.args, contract->approvalProgram.body.get());
			frame(contract->clearProgram.args, contract->clearProgram.body.get());
			for (auto& method: contract->methods) frame(method.args, method.body.get());
		}
		else if (auto* sub = dynamic_cast<awst::Subroutine*>(root.get()))
			frame(sub->args, sub->body.get());
}
} // namespace

std::vector<std::shared_ptr<awst::RootNode>> AWSTBuilder::build(
	solidity::frontend::CompilerStack& _compiler,
	std::string const& _mainUnit,
	std::set<std::string> const& _sourceUnits,
	std::map<std::string, uint64_t> const& _ensureBudget,
	std::map<std::string, std::string> const& _sourceFiles,
	TargetProfile _targetProfile
)
{
	awst::NameGen::Scope namingScope;
	m_session.begin(_compiler, _sourceFiles, _sourceUnits, std::move(_targetProfile));
	rejectUnmatchedEnsureBudget(_compiler, _ensureBudget, m_session.analysis(), m_session.selection());
	rejectUnknownLinkedLibraries(_compiler, m_session.typeMapper.profile().linkedLibraryCalls);
	auto const& programs = m_session.selection().programs;
	reportUnreached(m_session.selection());
	if (!rejectUnrequestedSelfCalls(m_session)) return {};
	std::vector<std::shared_ptr<awst::RootNode>> roots;
	std::set<std::string> children, libraries;
	std::map<std::string, std::map<std::string, BuildArtifacts::CreationSite>> creates;
	decltype(m_session.artifacts.lifecycleRoutes) lifecycle;
	decltype(m_session.artifacts.evmAbiContracts) evmAbiContracts;
	auto collect = [&] {
		children.insert(m_session.artifacts.childContracts.begin(), m_session.artifacts.childContracts.end());
		libraries.insert(m_session.artifacts.linkedLibraries.begin(), m_session.artifacts.linkedLibraries.end());
		evmAbiContracts.insert(m_session.artifacts.evmAbiContracts.begin(), m_session.artifacts.evmAbiContracts.end());
		for (auto const& [name, routes]: m_session.artifacts.lifecycleRoutes)
			lifecycle[name].insert(routes.begin(), routes.end());
	};
	for (auto const* contract: programs)
	{
		LoweringSite site(m_session.sourceMap.toAwstLoc(contract->sourceUnitName(), contract->location()));
		m_session.beginProgram(*contract);
		// Said once per contract: its deployment differs from that of the others of the compilation.
		auto const& profile = m_session.profile();
		if (m_session.program().delegatable && !(profile.delegatable && profile.delegateCalls)
			&& m_session.analysis().contractSelfCalls(contract->id()))
			Logger::instance().info("contract `" + contract->name() + "` calls itself: --self-calls builds it with "
				"delegate copies", m_session.sourceMap.toAwstLoc(contract->sourceUnitName(),
					m_session.analysis().selfCallSite(contract->id()).node->location()));
		bool const delegatable = m_session.program().delegatable && !SolcFacts::logicSigMarker(*contract);
		bool const published = m_session.program().published && !SolcFacts::logicSigMarker(*contract);
		bool const separated = m_session.program().creationOnly();
		auto program = buildProgram(*contract, _mainUnit, _ensureBudget,
			programs.size() > 1 || delegatable);
		roots.insert(roots.end(), program.begin(), program.end());
		creates[m_session.analysis().artifactName(*contract)] = m_session.artifacts.creationSites;
		collect();
		// A delegatecall target's copies run its runtime-only program (no
		// constructor or creation path), published in its delegate box.
		// A creation program (--creation-runtime-separation) installs the same program.
		if (published || separated)
		{
			// Another contract of the compilation already has the runtime program's name (`C__runtime` beside `C`).
			auto const runtimeName = m_session.analysis().artifactName(*contract) + ExecutionContext::runtimeSuffix;
			for (auto const* other: programs)
				if (m_session.analysis().artifactName(*other) == runtimeName)
				{
					Logger::instance().error("contract `" + other->name() + "` has the name of the runtime program of `"
						+ contract->name() + "`, which " + (separated ? "--creation-runtime-separation"
							: m_session.profile().delegatable ? "--delegatable" : "--self-calls")
						+ " builds beside it: rename the contract",
						m_session.sourceMap.toAwstLoc(other->sourceUnitName(), other->location()));
					return {};
				}
			m_session.beginProgram(*contract, /*_runtimeProgram=*/true);
			auto runtime = buildProgram(*contract, _mainUnit, _ensureBudget, true, ExecutionContext::runtimeSuffix);
			for (auto const& root: runtime)
				if (auto* app = dynamic_cast<awst::Contract*>(root.get()))
				{
					auto const id = app->id;
					app->id += ExecutionContext::runtimeSuffix;
					app->name += ExecutionContext::runtimeSuffix;
					for (auto* method: {&app->approvalProgram, &app->clearProgram}) method->cref = app->id;
					for (auto& method: app->methods) if (method.cref == id) method.cref = app->id;
				}
			roots.insert(roots.end(), runtime.begin(), runtime.end());
			collect();
		}
	}
	warnOfCreationCycles(creates);
	// What a built program refers to has a program: the selection read the bodies the programs were built from.
	for (auto const* contract: m_session.selection().unreached)
		if (contract->isLibrary() ? libraries.contains(contract->name())
			: children.contains(m_session.analysis().artifactName(*contract)))
			Logger::instance().internalError("a built program refers to `" + contract->name()
				+ "`, which was not selected as a program");
	m_session.artifacts.childContracts = std::move(children);
	m_session.artifacts.linkedLibraries = std::move(libraries);
	m_session.artifacts.lifecycleRoutes = std::move(lifecycle);
	m_session.artifacts.evmAbiContracts = std::move(evmAbiContracts);
	validateAwstRoots(roots);
	if (auto const removed = removeUnreferencedRootSubroutines(roots))
		Logger::instance().debug("dropped " + std::to_string(removed) + " unreferenced root subroutines");
	publishArc4ArgumentNames(roots);
	// The type disagreements the backend does not check are builder bugs, so internal errors: the backend lowers
	// the call or node by its own rules, not by the type the builder stated. After a reported error they are
	// those of the placeholders the lowering went on from.
	for (auto const& mismatch: awst::typeMismatches(roots))
		Logger::instance().internalError(mismatch.message, mismatch.location);
	return roots;
}

std::vector<std::shared_ptr<awst::RootNode>> AWSTBuilder::buildProgram(
	solidity::frontend::ContractDefinition const& contract,
	std::string const& _sourceFile,
	std::map<std::string, uint64_t> const& _ensureBudget, bool scopeHelpers, std::string const& variant)
{
	m_storageMapper = std::make_unique<StorageMapper>(m_session.typeMapper);
	m_hostBoundFunctions.clear();
	std::vector<std::shared_ptr<awst::RootNode>> roots;

	collectHostBoundFunctions(contract);
	Logger::instance().debug("Translating deployable root: " + contract.name());
	LoweringSite site(m_session.sourceMap.toAwstLoc(contract.sourceUnitName(), contract.location()));
	std::shared_ptr<awst::Contract> translated;
	{
		// solc's slot assignment; the translator's lowering context points at it.
		StorageLayout layout;
		layout.computeLayout(contract, m_session.typeMapper);
		ContractBuilder translator(
			m_session.typeMapper, *m_storageMapper, m_session.functionPointers, _sourceFile, _ensureBudget,
			m_hostBoundFunctions);
		translator.setLogicSig(SolcFacts::logicSigMarker(contract) != nullptr);
		auto const& analysis = m_session.analysis();
		// A --delegatable library app works on its delegating caller's storage.
		bool const runtime = (layout.totalSlots() != 0
			|| (contract.isLibrary() && m_session.program().delegatable)
			|| m_session.program().reaches(analysis.callablesWithStorageSlotAccess));
		translated = translator.build(contract, layout, runtime);
		// The storage runtime and the subroutines of Yul functions are root nodes.
		awst::appendAll(roots, translator.takeDispatchSubroutines());
	}
	if (SolcFacts::logicSigMarker(contract))
		emitLogicSignature(contract, *translated, m_session.profile().contractAbi == ContractAbi::Evm, roots);
	else emitDeployableContract(std::move(translated), roots);

	// Yul subroutines made after the contract took its own (ContractBuilder::emitFunctionPointerDispatch).
	awst::appendAll(roots, m_session.artifacts.pendingYulSubroutines);
	m_session.artifacts.pendingYulSubroutines.clear();

	// Builtin helpers are requested by their lowering sites, so unused
	// algorithms never enter the root set.
	for (auto const& [_, sub]: m_session.artifacts.bufferSubroutines)
		roots.push_back(sub);
	if (m_session.artifacts.needsRipemd160)
		roots.push_back(builder::buildRipemd160Subroutine(awst::SourceLocation(_sourceFile)));
	// Every body is built: the passes from here on add to them and count what they call, so dead code goes
	// first, in every body alike (an asm `return()` ending a body leaves the synthesized epilogue unreachable,
	// which puya rejects).
	awst::forEachRootBody(roots, [](awst::Block& _body, auto const&, awst::Subroutine*) {
		awst::removeDeadCode(_body.body);
	});
	continueEvaluationIds(roots);
	TransientStorage::finishProgram(roots, m_session.typeMapper);
	ReentryOverlay::finishProgram(roots);
	chooseWidthChecks(roots);

	// The slots the contract's bodies use are reserved, and a region in use is initialized at the start of the
	// program that runs: a logic signature's own program (its contract's approval program is not emitted), else the
	// approval program.
	for (auto& use: m_session.artifacts.pendingScratchReservations)
	{
		awst::LogicSignature* lsig = nullptr;
		for (auto const& root: roots)
			if (auto* candidate = dynamic_cast<awst::LogicSignature*>(root.get()))
				if (candidate->id == use.contract->id) lsig = candidate;
		auto const layout = m_session.typeMapper.scratchLayout();
		auto const& loc = use.contract->approvalProgram.sourceLocation;
		auto& entry = lsig ? lsig->program->body->body : use.contract->approvalProgram.body->body;
		if (use.slots.contains(layout.memoryFirst()))
			awst::prependAll(entry, use.memoryInit);
		// Solc's initial mstore(0x40, 0x80) makes memory 0x60 bytes, whether or not the program touches a page.
		if (layout.tracksMemorySize())
		{
			use.slots.insert(ScratchLayout::memorySizeSlot);
			entry.insert(entry.begin(), awst::makeExpressionStatement(awst::makeStoreSlot(
				ScratchLayout::memorySizeSlot, awst::makeIntegerConstant(96, loc), loc), loc));
		}
		if (use.slots.contains(ScratchLayout::returnDataSlot))
			entry.insert(entry.begin(), awst::makeExpressionStatement(awst::makeStoreSlot(
				ScratchLayout::returnDataSlot, awst::makeBytesConstant({}, loc), loc), loc));
		auto& reserved = lsig ? lsig->reservedScratchSpace : use.contract->reservedScratchSpace;
		for (int slot: use.slots) reserved.push_back(slot);
	}
	m_session.artifacts.pendingScratchReservations.clear();
	EvmSlotCodec::selectDynArrayCodec(roots, m_session.artifacts.dynArrayCodecShapes);
	ApplicationCall::dropUnreadCaptures(roots);
	specializeStorageWordAccess(roots);
	cacheStorageWords(roots);
	padInsideWordWrites(roots);
	relaxSingleUseHelpers(roots, m_session.artifacts.bufferSubroutines);
	// Different programs can give the same source function different physical
	// signatures and helper bodies. Only their root-subroutine identities need
	// qualification; externally referenced contract identities stay canonical.
	std::set<std::string> helpers;
	std::string const suffix = "." + contract.fullyQualifiedName() + variant;
	if (scopeHelpers)
		for (auto const& root: roots)
			if (auto* sub = dynamic_cast<awst::Subroutine*>(root.get()))
			{
				helpers.insert(sub->id);
				sub->id += suffix;
			}
	auto qualify = [&](awst::Statement& body) {
		awst::visitExpressions(body, [&](awst::Expression& expression) {
			if (auto* target = awst::subroutineIdOf(expression); target && helpers.contains(target->target))
				target->target += suffix;
		});
	};
	for (auto& root: roots)
	{
		root->typeArena = m_session.typeMapper.typeArena();
		if (auto* lsig = dynamic_cast<awst::LogicSignature*>(root.get()))
			lsig->program->typeArena = root->typeArena;
	}
	awst::forEachRootBody(roots, [&](awst::Block& _body, auto const&, awst::Subroutine*) { qualify(_body); });
	return roots;
}

} // namespace puyasol::builder
