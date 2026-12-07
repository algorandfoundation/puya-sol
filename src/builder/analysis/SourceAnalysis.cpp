#include "builder/solc/SourceAnalysis.h"
#include "builder/solc/NodeOrder.h"
#include "builder/solc/SolcFacts.h"
#include "builder/abi/EvmValueCodec.h"
#include "builder/solc/PreparedAssembly.h"
#include "builder/calls/AsaIntrinsics.h"
#include "builder/calls/Arc4Stdlib.h"
#include "builder/solc/CallPlan.h"
#include "builder/solc/SolcTypes.h"
#include "builder/storage/StorageLayout.h"
#include "AvmLimits.h"

#include <libsolidity/ast/AST.h>

#include <cctype>
#include <libsolidity/ast/ASTVisitor.h>
#include <libsolidity/ast/CallGraph.h>
#include <libsolidity/ast/Types.h>
#include <libsolidity/ast/TypeProvider.h>
#include <libsolidity/interface/CompilerStack.h>
#include <algorithm>
#include <functional>
#include <vector>

namespace puyasol::builder
{

using namespace solidity::frontend;

void closeOverEdges(std::set<int64_t>& ids,
	std::map<int64_t, std::set<int64_t>> const& edges)
{
	std::vector<int64_t> pending(ids.begin(), ids.end());
	for (size_t index = 0; index < pending.size(); ++index)
		if (auto found = edges.find(pending[index]); found != edges.end())
			for (auto target: found->second)
				if (ids.insert(target).second)
					pending.push_back(target);
}

namespace
{

/// An internal or library (DelegateCall) function: its body runs in this frame.
bool runsInFrame(Type const* _type)
{
	auto const* type = typeAs<FunctionType>(_type);
	return type && (type->kind() == FunctionType::Kind::Internal || type->kind() == FunctionType::Kind::DelegateCall);
}

CallableDeclaration const* graphCallable(CallGraph::Node const& _node)
{
	auto const* callable = std::get_if<CallableDeclaration const*>(&_node);
	return callable ? *callable : nullptr;
}

void collectContractCallGraphFacts(
	ContractDefinition const& _contract,
	CallGraph const& _graph,
	SourceAnalysis& _out)
{
	auto& reachable = _out.reachableCallablesByContract[_contract.id()];
	for (auto const& [caller, callees]: _graph.edges)
	{
		// solc guarantees a key for every possible caller, including leaf
		// functions, so the graph's keys are the complete reachable set.
		if (auto const* callable = graphCallable(caller))
		{
			reachable.insert(callable->id());
			if (_contract.isLibrary())
				// Library calls have no host-dependent virtual resolution. Reuse
				// solc's exact edges (including overloaded operators) in the shared
				// graph; keep ordinary contract graphs context-specific.
				for (auto const& callee: callees)
					if (auto const* target = graphCallable(callee))
						_out.callableReferences[callable->id()].insert(target->id());
		}
	}

	// Caller edges as this host resolves them: virtual functions AND modifiers
	// (an invocation names the declared modifier; the host runs its override).
	// A pointer call reaches every target of solc's internal-dispatch hub.
	auto const isDispatch = [](CallGraph::Node const& _node) {
		auto const* special = std::get_if<CallGraph::SpecialNode>(&_node);
		return special && *special == CallGraph::SpecialNode::InternalDispatch;
	};
	std::set<int64_t> dispatchCallers, dispatchTargets;
	auto& internalCallers = _out.internalCallersByContract[_contract.id()];
	for (auto const& [caller, callees]: _graph.edges)
		for (auto const& callee: callees)
		{
			auto const* from = graphCallable(caller);
			auto const* to = graphCallable(callee);
			if (from && to) internalCallers[to->id()].insert(from->id());
			if (from && isDispatch(callee)) dispatchCallers.insert(from->id());
			if (to && isDispatch(caller)) dispatchTargets.insert(to->id());
		}
	for (auto target: dispatchTargets)
		internalCallers[target].insert(dispatchCallers.begin(), dispatchCallers.end());
}

/// A free function, or a function or modifier of a library: no contract resolves a call to it differently.
bool freestandingCallable(SourceAnalysis const& _source, int64_t _callable)
{
	if (auto const found = _source.functionDeclarations.find(_callable); found != _source.functionDeclarations.end())
	{
		auto const* contract = found->second->annotation().contract;
		return !contract || contract->isLibrary();
	}
	if (auto const found = _source.modifierDeclarations.find(_callable); found != _source.modifierDeclarations.end())
	{
		auto const* contract = dynamic_cast<ContractDefinition const*>(found->second->scope());
		return contract && contract->isLibrary();
	}
	return false;
}

struct CallableReferenceScanner: ASTConstVisitor
{
	explicit CallableReferenceScanner(std::set<std::string> const& _linkedLibraries): linkedLibraries(_linkedLibraries) {}
	std::set<std::string> const& linkedLibraries;
	std::set<int64_t> references;
	void add(Declaration const* _declaration)
	{
		if (dynamic_cast<FunctionDefinition const*>(_declaration)
			|| dynamic_cast<ModifierDefinition const*>(_declaration))
			references.insert(_declaration->id());
	}

	bool visit(Identifier const& _identifier) override
	{
		add(_identifier.annotation().referencedDeclaration);
		return true;
	}

	bool visit(MemberAccess const& _member) override
	{
		// Like solc's call graph, an external member reference (a self-call
		// too) is not a body executed in this frame, nor is a linked library's
		// function. Keep the library calls we internalize.
		auto const* function = dynamic_cast<FunctionDefinition const*>(_member.annotation().referencedDeclaration);
		if (runsInFrame(_member.annotation().type)
			&& !(function && SolcFacts::runsInLinkedLibrary(*function, linkedLibraries)))
			add(_member.annotation().referencedDeclaration);
		return true;
	}

	bool visit(IdentifierPath const& _path) override
	{
		add(_path.annotation().referencedDeclaration);
		return true;
	}

	bool visit(BinaryOperation const& _operation) override
	{
		add(*_operation.annotation().userDefinedFunction);
		return true;
	}

	bool visit(UnaryOperation const& _operation) override
	{
		add(*_operation.annotation().userDefinedFunction);
		return true;
	}
};

/// Self-call data whose target method is known from the source: an empty
/// literal (receive/fallback) or abi.encodeCall / encodeWithSelector(X.f
/// .selector) / encodeWithSignature("literal").
bool namesSelfRoute(Expression const& _data)
{
	if (auto const* literal = SolcFacts::expressionAs<Literal>(&_data))
		return literal->value().empty();
	return SolcFacts::namedSignature(_data).has_value();
}

void indexCallable(CallableDeclaration const& _callable, SourceAnalysis& _out)
{
	// The constants a callable names add no edge: solc takes no call of a function, a modifier or a user-defined
	// operator in a constant's initializer, so naming one runs no other callable.
	CallableReferenceScanner scanner(_out.linkedLibraries);
	_callable.accept(scanner);
	auto& references = _out.callableReferences[_callable.id()];
	references.insert(scanner.references.begin(), scanner.references.end());
}

} // namespace

void SourceAnalysis::closeCallableReferences(std::set<int64_t>& _ids) const
{
	closeOverEdges(_ids, callableReferences);
}

bool SourceAnalysis::constructorReaches(int64_t _contractId,
	std::initializer_list<std::set<int64_t> const*> _sets) const
{
	auto const creation = creationCallablesByContract.find(_contractId);
	solAssert(creation != creationCallablesByContract.end(), "contract without a solc creation graph");
	// Library bodies are inlined: close over solc's reference edges too.
	auto reached = creation->second;
	closeCallableReferences(reached);
	for (auto const* ids: _sets)
		for (auto id: *ids)
			if (reached.count(id)) return true;
	return false;
}

void ProgramPlan::forEachBody(std::function<void(ASTNode const&, bool)> const& _visit) const
{
	source().forEachBody(contract(), reachableCallableIds, code != Code::Runtime, _visit);
}

namespace
{
std::set<int64_t> const& plannedCallables(SourceAnalysis const& _source, ContractDefinition const& _contract,
	ProgramPlan::Code _code)
{
	switch (_code)
	{
	case ProgramPlan::Code::Creation: return _source.creationCallablesByContract.at(_contract.id());
	case ProgramPlan::Code::Runtime: return _source.deployedCallablesByContract.at(_contract.id());
	case ProgramPlan::Code::Whole: break;
	}
	return _source.reachableCallablesByContract.at(_contract.id());
}

/// A public constant: its getter returns the initializer, which the lowering puts in the getter's body. The
/// facts of that body are those of callable `_variable.id()` (collectBodyFacts).
bool hasConstantGetter(VariableDeclaration const& _variable)
{
	return _variable.isConstant() && _variable.value() && _variable.isPartOfExternalInterface();
}
}

ProgramPlan::ProgramPlan(SourceAnalysis const& _source, ContractDefinition const& _contract, Code _code,
	std::set<int64_t> const& _storedTargets)
	: reachableCallableIds(plannedCallables(_source, _contract, _code)),
	  code(_code), m_source(&_source), m_contract(&_contract)
{
	// Closed from the added targets alone: closing the whole set over the AST references would add the base
	// versions of the contract's own overridden functions (closeReachability).
	std::set<int64_t> added;
	for (auto id: _storedTargets)
		if (!reachableCallableIds.contains(id)) added.insert(id);
	_source.closeCallableReferences(added);
	reachableCallableIds.insert(added.begin(), added.end());
	// Every program of the contract holds the getters of its public constants.
	for (auto const* base: _contract.annotation().linearizedBaseContracts)
		for (auto const* variable: base->stateVariables())
			if (hasConstantGetter(*variable)) reachableCallableIds.insert(variable->id());
	for (auto const& declaration: _source.functionDeclarations)
		if (reachableCallableIds.contains(declaration.first))
			functionDeclarations.insert(functionDeclarations.end(), declaration);

	// The internal calls as this contract's code resolves them, never as another contract of the compile does.
	// The contract's graphs end at a public library function it enters by DELEGATECALL: the library's own graphs
	// hold the calls made from there.
	auto addCallers = [&](int64_t _graphsOf) {
		auto const found = _source.internalCallersByContract.find(_graphsOf);
		if (found == _source.internalCallersByContract.end()) return;
		for (auto const& [callee, callers]: found->second)
			if (reachableCallableIds.contains(callee))
				for (auto caller: callers)
					if (reachableCallableIds.contains(caller)) internalCallers[callee].insert(caller);
	};
	addCallers(_contract.id());
	if (auto const frames = _source.libraryFramesByContract.find(_contract.id());
		frames != _source.libraryFramesByContract.end())
		for (auto frame: frames->second)
			if (auto const function = _source.functionDeclarations.find(frame);
				function != _source.functionDeclarations.end() && function->second->annotation().contract)
				addCallers(function->second->annotation().contract->id());
	// What calls or names each callable, in this program alone: another contract's code can resolve a call of a
	// shared body to another callee.
	callers = internalCallers;
	for (auto caller: reachableCallableIds)
		if (auto const references = _source.callableReferences.find(caller);
			references != _source.callableReferences.end())
			for (auto callee: references->second)
				if (reachableCallableIds.contains(callee)) callers[callee].insert(caller);
	// The calldata frame passes from what takes it for its own body to its callers, and to the callers of a pointer
	// that can hold a function taking it, until nothing changes.
	for (auto id: _source.callablesWithOwnCalldata)
		if (reachableCallableIds.contains(id)) callablesWithCalldata.insert(id);
	for (size_t previous = size_t(-1); previous != callablesWithCalldata.size();)
	{
		previous = callablesWithCalldata.size();
		closeOverEdges(callablesWithCalldata, callers);
		for (auto const& [caller, type]: _source.internalPointerCalls)
			if (reachableCallableIds.contains(caller) && pointerNeedsCalldata(*type))
				callablesWithCalldata.insert(caller);
	}
	// What can reach a Yul halt in this program. The references add the callers the graphs do not hold: a body
	// that enters a public library function by DELEGATECALL, or takes a free or library function as a pointer.
	auto reachedFrom = internalCallers;
	for (auto caller: reachableCallableIds)
		if (auto const references = _source.callableReferences.find(caller);
			references != _source.callableReferences.end())
			for (auto callee: references->second)
				if (reachableCallableIds.contains(callee) && freestandingCallable(_source, callee))
					reachedFrom[callee].insert(caller);
	for (auto id: _source.callablesWithRawReturn)
		if (reachableCallableIds.contains(id)) callablesReachingRawReturn.insert(id);
	closeOverEdges(callablesReachingRawReturn, reachedFrom);
}

bool ProgramPlan::yulReturnEndsFrame(FunctionDefinition const& _function) const
{
	return source().callablesWithRawReturn.contains(_function.id()) && !internalCallers.contains(_function.id());
}

SourceAnalysis const& ProgramPlan::source() const
{
	solAssert(m_source, "a question about the program being built, asked outside its build");
	return *m_source;
}

ContractDefinition const& ProgramPlan::contract() const
{
	solAssert(m_contract, "a question about the program being built, asked outside its build");
	return *m_contract;
}

bool ProgramPlan::usesTransient() const
{
	for (auto const* base: contract().annotation().linearizedBaseContracts)
		for (auto const* variable: base->stateVariables())
			if (variable->referenceLocation() == VariableDeclaration::Location::Transient)
				return true;
	// Asked of the contract, not of this program: a contract and its copies agree through this answer on whether
	// a call's envelope carries the transient index.
	return source().reachesAny(source().callablesWithTransientAccess, contract().id());
}

bool ProgramPlan::reaches(std::set<int64_t> const& _ids) const
{
	return std::any_of(_ids.begin(), _ids.end(), [&](int64_t _id) { return reachableCallableIds.contains(_id); });
}

bool ProgramPlan::createsCopies() const
{
	return delegatable && (reaches(source().callablesThatDelegate) || source().contractSelfCalls(contract().id()));
}

bool ProgramPlan::reusesCopies() const
{
	auto const id = contract().id();
	return source().contractSelfCalls(id) || source().reachesAny(source().callablesWithExternalPointerCalls, id);
}

SourceAnalysis::SelfCallSite SourceAnalysis::selfCallSite(int64_t _contractId) const
{
	if (!contractSelfCalls(_contractId)) return {};
	auto const& reachable = reachableCallablesByContract.at(_contractId);
	for (auto const* sites: {&selfCallSites, &selfPointerSites})
		for (auto const& [callable, site]: *sites)
			if (reachable.count(callable)) return {site, sites == &selfPointerSites};
	return {};
}

bool SourceAnalysis::constructorSelfCalls(int64_t _contractId) const
{
	return constructorReaches(_contractId, {&callablesThatSelfCall, &callablesWithExternalPointerCalls});
}

bool SourceAnalysis::constructorReadsCode(int64_t _contractId) const
{
	return constructorReaches(_contractId, {&callablesReadingCode});
}

bool SourceAnalysis::constructorReadsMessageData(int64_t _contractId) const
{
	return constructorReaches(_contractId, {&callablesReadingMessageData});
}

void SourceAnalysis::forEachReachableBody(ContractDefinition const& _host,
	std::function<void(ASTNode const&, bool)> const& _visit) const
{
	forEachBody(_host, reachableCallablesByContract.at(_host.id()), true, _visit);
}

void SourceAnalysis::forEachBody(ContractDefinition const& _host, std::set<int64_t> const& _callables,
	bool _creationCode, std::function<void(ASTNode const&, bool)> const& _visit) const
{
	// A body runs the initializer of each constant it names (SolcFacts::forEachConstantInitializer): each is
	// visited once, after the first body that names it.
	NodeSet<VariableDeclaration> constants;
	auto visit = [&](ASTNode const& _body, bool _creationRoot) {
		_visit(_body, _creationRoot);
		SolcFacts::forEachConstantInitializer(_body, constants,
			[&](Expression const& _initializer) { _visit(_initializer, _creationRoot); });
	};
	// By AST id: the order in which the analyses visit the modifier bodies.
	NodeSet<ModifierDefinition> modifiers;
	for (auto const& [id, function]: functionDeclarations)
		if (function && _callables.contains(id))
		{
			visit(*function, false);
			for (auto const& invocation: function->modifiers())
				if (auto const* modifier = SolcFacts::resolveModifier(*invocation, &_host)) modifiers.insert(modifier);
		}
	for (auto const* modifier: modifiers) visit(*modifier, false);
	// The getter of a public constant is a body of its own: it returns the initializer.
	for (auto const* base: _host.annotation().linearizedBaseContracts)
		for (auto const* variable: base->stateVariables())
			if (hasConstantGetter(*variable) && constants.insert(variable).second) visit(*variable->value(), false);
	if (!_creationCode) return;
	for (auto const* base: _host.annotation().linearizedBaseContracts)
	{
		for (auto const* variable: base->stateVariables())
			if (!variable->isConstant() && variable->value()) visit(*variable->value(), true);
		for (auto const& specifier: base->baseContracts())
			if (auto const* arguments = specifier->arguments())
				for (auto const& argument: *arguments) visit(*argument, true);
	}
}

SourceAnalysis::CallNeeds SourceAnalysis::selfCallNeeds(ContractDefinition const& _host) const
{
	// Mirrors the sites: a typed self-call passes its callee's needs (all
	// through an interface the host does not inherit), a getter none, a
	// low-level self-call or an external pointer (a self route) all.
	CallNeeds const all{true, true};
	if (reachesAny(callablesWithExternalPointerCalls, _host.id())) return all;
	auto const& reachable = reachableCallablesByContract.at(_host.id());
	CallNeeds needs;
	for (auto const& [id, body]: callableBodies)
	{
		if (!reachable.count(id)) continue;
		for (auto const* call: body.calls)
		{
			auto const plan = planCall(*call);
			if (!plan.functionType || !plan.isSelfCall) continue;
			auto const kind = plan.functionType->kind();
			if (kind == FunctionType::Kind::BareCall || kind == FunctionType::Kind::BareStaticCall
				|| kind == FunctionType::Kind::Transfer || kind == FunctionType::Kind::Send) return all;
			if (kind != FunctionType::Kind::External) continue;
			auto const* member = SolcFacts::expressionAs<MemberAccess>(plan.callee);
			auto const* function = member
				? dynamic_cast<FunctionDefinition const*>(member->annotation().referencedDeclaration) : nullptr;
			if (!function) continue;
			auto const site = selfCallSiteNeeds(*function, _host);
			needs.escrow |= site.escrow;
			needs.creator |= site.creator;
		}
	}
	return needs;
}

SourceAnalysis::CallNeeds SourceAnalysis::selfCallSiteNeeds(FunctionDefinition const& _function,
	ContractDefinition const& _host) const
{
	if (!_function.annotation().contract) return {true, true};
	auto const& bases = _host.annotation().linearizedBaseContracts;
	if (std::find(bases.begin(), bases.end(), _function.annotation().contract) == bases.end()) return {true, true};
	// Everything the call can run: references closed over; a virtual function
	// or modifier stands for every same-named one in the host's bases (its
	// override, without resolveVirtual: an external override may change data
	// locations, which solc's lookup asserts on). Calls whose target is chosen
	// at runtime (function pointers, `super`) can reach anything: they need
	// every authority.
	std::map<std::string, std::vector<int64_t>> byName;
	std::map<int64_t, std::string> virtualNames;
	for (auto const* base: bases)
	{
		for (auto const* function: base->definedFunctions())
		{
			byName[function->name()].push_back(function->id());
			if (function->virtualSemantics()) virtualNames[function->id()] = function->name();
		}
		for (auto const* modifier: base->functionModifiers())
		{
			byName["modifier " + modifier->name()].push_back(modifier->id());
			if (modifier->virtualSemantics()) virtualNames[modifier->id()] = "modifier " + modifier->name();
		}
	}
	std::set<int64_t> reached;
	std::vector<int64_t> work;
	auto visit = [&](int64_t id) { if (reached.insert(id).second) work.push_back(id); };
	visit(_function.id());
	while (!work.empty())
	{
		auto const id = work.back();
		work.pop_back();
		if (auto name = virtualNames.find(id); name != virtualNames.end())
			for (auto other: byName[name->second]) visit(other);
		if (auto it = callableReferences.find(id); it != callableReferences.end())
			for (auto next: it->second) visit(next);
	}
	CallNeeds needs;
	for (auto id: reached)
		if (callablesWithIndirectCalls.count(id)) return {true, true};
	for (auto id: reached)
	{
		needs.creator |= callablesThatDelegate.count(id) > 0;
		needs.escrow |= callablesWithInnerTransactions.count(id) > 0;
	}
	// A delegation sends its call as the escrow.
	needs.escrow |= needs.creator;
	return needs;
}

CallSiteFacts const& ProgramPlan::callSite(FunctionCall const& call, ContractDefinition const& host) const
{
	auto [it, inserted] = callSiteFacts.try_emplace({host.id(), call.id()});
	auto& facts = it->second;
	if (inserted)
	{
		facts.arguments = SolcFacts::callArguments(call);
		facts.resolved = SolcFacts::resolveInternalCall(call, &host);
		if (facts.resolved) facts.targets.push_back(facts.resolved);
		else if (auto const* type = typeAs<FunctionType>(call.expression().annotation().type);
			type && type->kind() == FunctionType::Kind::Internal)
			for (auto const& [_, function]: functionDeclarations)
				if (SolcFacts::internalSignatureMatches(*function, *type)) facts.targets.push_back(function);
	}
	return facts;
}

namespace
{

/// Per-contract facts: modifier and creation-code reference edges, struct names
/// declared more than once, and the creation/deployed call-graph reachability.
void collectContractFacts(CompilerStack& _compiler, SourceAnalysis& _out)
{
	std::set<std::string> structNames;
	auto declare = [&](StructDefinition const* definition) {
		if (!structNames.insert(definition->name()).second) _out.repeatedStructNames.insert(definition->name());
	};
	for (auto const& sourceName: _compiler.sourceNames())
	{
		for (auto const* definition: ASTNode::filteredNodes<StructDefinition>(_compiler.ast(sourceName).nodes()))
			declare(definition);
		for (auto const* contract:
			ASTNode::filteredNodes<ContractDefinition>(_compiler.ast(sourceName).nodes()))
		{
			for (auto const* definition: contract->definedStructs()) declare(definition);
			_out.contracts.push_back(contract);
			for (auto const* modifier: contract->functionModifiers())
				indexCallable(*modifier, _out);
			// State-variable initializers and inheritance-specifier arguments run at
			// creation as callable `contract->id()` (collectBodyFacts): index
			// their references like any callable's, so what they call is reachable
			// and its facts (calldata, memory) reach this creation callable.
			{
				CallableReferenceScanner scanner(_out.linkedLibraries);
				for (auto const* variable: contract->stateVariables())
					if (!variable->isConstant() && variable->value()) variable->value()->accept(scanner);
				for (auto const& specifier: contract->baseContracts())
					if (auto const* arguments = specifier->arguments())
						for (auto const& argument: *arguments) argument->accept(scanner);
				if (!scanner.references.empty())
					_out.callableReferences[contract->id()].insert(scanner.references.begin(), scanner.references.end());
			}
			// solc assigns both call graphs to every contract once its analysis has no errors.
			auto const& graphs = contract->annotation();
			solAssert(graphs.creationCallGraph.set() && *graphs.creationCallGraph
				&& graphs.deployedCallGraph.set() && *graphs.deployedCallGraph, "contract without solc call graphs");
			auto const& creation = **graphs.creationCallGraph;
			collectContractCallGraphFacts(*contract, creation, _out);
			auto& reached = _out.creationCallablesByContract[contract->id()];
			for (auto const& [caller, _]: creation.edges)
				if (auto const* callable = graphCallable(caller)) reached.insert(callable->id());
			// The initializers and base arguments of every base (collectBodyFacts).
			for (auto const* base: contract->annotation().linearizedBaseContracts)
			{
				reached.insert(base->id());
				_out.reachableCallablesByContract[contract->id()].insert(base->id());
			}
			collectContractCallGraphFacts(*contract, **graphs.deployedCallGraph, _out);
			auto& deployed = _out.deployedCallablesByContract[contract->id()];
			for (auto const& [caller, _]: (**graphs.deployedCallGraph).edges)
				if (auto const* callable = graphCallable(caller)) deployed.insert(callable->id());
		}
	}
}

/// Creation also runs the deployed bodies of the public library functions it calls: this target lowers them
/// into the program. Each is followed in its library's deployed graph, with graph identity on every edge:
/// creation and deployed internal dispatch have different possible pointer targets, so the graphs are never
/// united.
void closeCreationOverLibraryCalls(SourceAnalysis& analysis)
{
	for (auto& [_, reached]: analysis.creationCallablesByContract)
	{
		std::vector<std::pair<CallGraph::Node, CallGraph const*>> pending;
		auto enter = [&](int64_t callable) {
			// An intrinsic's Solidity body never runs.
			auto const body = analysis.callableBodies.find(callable);
			if (body == analysis.callableBodies.end() || analysis.avmIntrinsics.count(callable)) return;
			for (auto const* function: body->second.libraryCalls)
			{
				auto const& graph = function->annotation().contract->annotation().deployedCallGraph;
				solAssert(graph.set() && *graph, "missing solc graph for a library call at creation");
				pending.emplace_back(function, (*graph).get());
			}
		};
		for (auto callable: reached) enter(callable);
		std::map<CallGraph const*, std::set<CallGraph::Node, CallGraph::CompareByID>> seen;
		for (size_t i = 0; i < pending.size(); ++i)
		{
			auto [node, graph] = pending[i];
			if (!seen[graph].insert(node).second) continue;
			if (auto const* callable = graphCallable(node); callable && reached.insert(callable->id()).second)
				enter(callable->id());
			if (auto found = graph->edges.find(node); found != graph->edges.end())
				for (auto const& callee: found->second) pending.emplace_back(callee, graph);
		}
	}
}

/// Index every function declaration and its reference edges.
void indexFunctionDeclarations(CompilerStack& _compiler, SourceAnalysis& _out)
{
	auto index = [&](FunctionDefinition const* function) {
		if (!function) return;
		_out.functionDeclarations[function->id()] = function;
		if (auto const* intrinsic = AsaIntrinsics::descriptor(*function))
			_out.avmIntrinsics.emplace(function->id(), intrinsic);
		else if (AsaIntrinsics::descriptor(*function, true) || (!Arc4Stdlib::isFacadeFunction(*function)
			&& Arc4Stdlib::isFacadeFunction(*function, true)))
			_out.avmLibraryCopies.insert(function->annotation().contract);
		indexCallable(*function, _out);
	};
	for (auto const& sourceName: _compiler.sourceNames())
	{
		auto const& unit = _compiler.ast(sourceName);
		for (auto const* contract: ASTNode::filteredNodes<ContractDefinition>(unit.nodes()))
		{
			for (auto const* function: contract->definedFunctions()) index(function);
			for (auto const* modifier: contract->functionModifiers()) _out.modifierDeclarations[modifier->id()] = modifier;
		}
		for (auto const* function: ASTNode::filteredNodes<FunctionDefinition>(unit.nodes())) index(function);
	}
}

/// Close the reachable sets over the reference edges.
/// Per-contract sets retain modifiers too: they can require runtime support.
/// A contract's own functions and modifiers come from its solc call graphs, which resolve virtual dispatch,
/// overrides and `super` for that host (their keys are the complete reachable set). The AST references name a
/// call's declared target, so following one to a contract function adds the base version and its callees, code the
/// host never runs, while missing the override it does run (HubPortal: Portal overrides NttManager._handleMsg, whose
/// _handleTransfer then came out dead and calling an override nothing emitted). They only add the callables of
/// libraries and free functions, functions and modifiers alike: no virtual dispatch, and solc's graph omits the
/// public library functions this program links in (a public library function's modifier is a callable of its own:
/// counting library functions only left the modifier, and what it calls, out of the program; CapToken). A call to
/// a linked library's public function adds nothing: it runs in the library's program.
void closeReachability(SourceAnalysis& _out)
{
	std::map<int64_t, std::set<int64_t>> freestandingEdges;
	for (auto const& [caller, callees]: _out.callableReferences)
		for (auto callee: callees)
			if (freestandingCallable(_out, callee)) freestandingEdges[caller].insert(callee);
	for (auto& [_, reachable]: _out.reachableCallablesByContract)
		closeOverEdges(reachable, freestandingEdges);
	for (auto& [_, reachable]: _out.deployedCallablesByContract)
		closeOverEdges(reachable, freestandingEdges);
}

/// Body/Yul facts of one callable at a time (`callableId`): memory-local
/// reassignment, inline assembly and its storage use, `.slot` references, and
/// the reference assignments between memory or storage variables.
struct BodyFactsWalker: ASTConstVisitor
{
	SourceAnalysis& analysis;
	std::set<int64_t> writtenDeclarations;
	/// `this.f` members called directly (visited before the member itself).
	NodeSet<MemberAccess> selfCallees;
	int64_t callableId = 0;
	/// A constructor's own body lowers its construction context statically.
	bool constructorBody = false;
	/// The loops of the body that hold the node being visited (a `for`'s initialization among them).
	unsigned loopDepth = 0;
	explicit BodyFactsWalker(SourceAnalysis& _analysis): analysis(_analysis) {}

	bool visit(ForStatement const&) override { ++loopDepth; return true; }
	void endVisit(ForStatement const&) override { --loopDepth; }
	bool visit(WhileStatement const&) override { ++loopDepth; return true; }
	void endVisit(WhileStatement const&) override { --loopDepth; }
	bool visit(PlaceholderStatement const&) override
	{
		if (loopDepth) analysis.callableBodies[callableId].loopRunsUnnamedCode = true;
		return true;
	}

	bool visit(Return const& statement) override
	{
		if (statement.expression())
		{
			auto const& returns = statement.annotation().functionReturnParameters->parameters();
			for (size_t i = 0; i < returns.size(); ++i)
			{
				transfer(*returns[i], *statement.expression(), returns.size() > 1 ? ComponentPath{i} : ComponentPath{});
			}
		}
		return true;
	}

	bool visit(VariableDeclarationStatement const& statement) override
	{
		if (statement.initialValue())
			for (size_t i = 0; i < statement.declarations().size(); ++i)
			{
				auto const path = statement.declarations().size() > 1 ? ComponentPath{i} : ComponentPath{};
				if (auto const& declaration = statement.declarations()[i])
					transfer(*declaration, *statement.initialValue(), path);
			}
		if (statement.declarations().size() == 1 && statement.declarations()[0]
			&& statement.initialValue())
		{
			if (typeAs<FunctionType>(statement.declarations()[0]->type())
				&& dynamic_cast<FunctionDefinition const*>(
					ASTNode::referencedDeclaration(SolcFacts::unparenthesized(*statement.initialValue()))))
				analysis.stableFunctionPointers.emplace(
					statement.declarations()[0]->id(), statement.initialValue());
		}
		return true;
	}

	bool visit(Identifier const& identifier) override
	{
		// Includes tuple assignments and delete: solc propagates lvalue facts
		// to the actual written identifiers. Writes anywhere disqualify a local,
		// including branches/loops that happen to lower after its call site.
		if (identifier.annotation().willBeWrittenTo)
			if (auto const* declaration = identifier.annotation().referencedDeclaration)
				writtenDeclarations.insert(declaration->id());
		noteSlotState(identifier.annotation().referencedDeclaration);
		return true;
	}

	/// Naming a state variable kept in slot storage needs the application (CallableBodyFacts::needsApplication);
	/// immutables and transients do not live in boxes.
	void noteSlotState(Declaration const* declaration)
	{
		if (auto const* variable = dynamic_cast<VariableDeclaration const*>(declaration);
			variable && variable->isStateVariable() && !variable->isConstant() && !variable->immutable()
			&& variable->referenceLocation() != VariableDeclaration::Location::Transient)
			analysis.callableBodies[callableId].needsApplication = true;
	}

	bool visit(NewExpression const& expression) override
	{
		if (typeAs<ContractType>(expression.typeName().annotation().type))
			analysis.callableBodies[callableId].needsApplication = true;
		return true;
	}

	void transferReference(VariableDeclaration const& target, Expression const& value, std::optional<size_t> component)
	{
		if (MemoryBindingFacts::tracks(target)) analysis.memoryBindings.bind(target.id(), value, component);
	}

	/// The positions that lead from a bound value to one target through the tuples around the target, outermost
	/// first: `((a, b), c) = v` binds `b` at {0, 1}. Empty when the value is bound whole.
	using ComponentPath = std::vector<size_t>;

	/// The values at `path` in `source`: through tuples, and through both branches of a conditional.
	void descend(Expression const& source, ComponentPath const& path,
		std::function<void(Expression const&, std::optional<size_t>)> const& use)
	{
		auto const& value = SolcFacts::unparenthesized(source);
		if (auto const* tuple = SolcFacts::expressionAs<TupleExpression>(&value); tuple && !tuple->isInlineArray())
		{
			if (!path.empty() && tuple->components().at(path.front()))
				descend(*tuple->components()[path.front()], {path.begin() + 1, path.end()}, use);
			return;
		}
		if (auto const* conditional = SolcFacts::expressionAs<Conditional>(&value))
		{
			descend(conditional->trueExpression(), path, use);
			descend(conditional->falseExpression(), path, use);
			return;
		}
		// Only a tuple expression, or a conditional between them, has tuples inside: a call returns a flat list.
		solAssert(path.size() <= 1, "nested tuple position in a value that is no tuple");
		use(value, path.empty() ? std::nullopt : std::optional<size_t>{path.front()});
	}

	void transfer(VariableDeclaration const& target, Expression const& source, ComponentPath const& path = {})
	{
		descend(source, path, [&](Expression const& value, std::optional<size_t> component) {
			transferReference(target, value, component);
		});
	}

	void transferAssignment(Expression const& lhs, Expression const& rhs, ComponentPath const& path = {})
	{
		if (auto const* tuple = SolcFacts::expressionAs<TupleExpression>(&lhs))
		{
			for (size_t i = 0; i < tuple->components().size(); ++i)
			{
				auto inner = path;
				inner.push_back(i);
				if (tuple->components()[i]) transferAssignment(*tuple->components()[i], rhs, inner);
			}
			return;
		}
		if (auto const* declaration = SolcFacts::referencedVariable(&lhs))
		{
			if (MemoryBindingFacts::tracks(*declaration)) analysis.memoryBindings.rebound.insert(declaration->id());
			transfer(*declaration, rhs, path);
		}
		if (!lhs.annotation().type->isValueType() && lhs.annotation().type->dataStoredIn(DataLocation::Memory))
		{
			// A dynamically sized child can outgrow any bound of its allocation.
			bool const grows = !SolcFacts::expressionAs<Identifier>(&lhs)
				&& SolcFacts::isDynamicallyEncoded(lhs.annotation().type);
			// What the target's object can be reached from now holds the value: the variables of the access
			// path and, where the path starts at a call's result or a constructor, the arguments (`id(h).p = y`
			// stores into the object `h` refers to).
			for (auto const* root: MemoryBindingFacts::roots(lhs))
			{
				if (grows) analysis.memoryBindings.grown.insert(root->id());
				transfer(*root, rhs, path);
			}
		}
	}

	bool visit(Assignment const& assignment) override
	{
		transferAssignment(assignment.leftHandSide(), assignment.rightHandSide());
		noteStoredValue(assignment.leftHandSide().annotation().type, assignment.rightHandSide().annotation().type);
		return true;
	}

	/// A value of `_from` is stored to a place of `_to` (the components of two tuples one by one). The copy that
	/// goes through solc's overlap check (SolcFacts::storageCopyChecksOverlap) can pass the source through
	/// memory, and its copy there stays above the free-memory pointer.
	void noteStoredValue(Type const* _to, Type const* _from)
	{
		auto const* targets = typeAs<TupleType>(_to);
		auto const* sources = typeAs<TupleType>(_from);
		if (targets && sources && targets->components().size() == sources->components().size())
		{
			for (size_t i = 0; i < targets->components().size(); ++i)
				if (targets->components()[i] && sources->components()[i])
					noteStoredValue(targets->components()[i], sources->components()[i]);
			return;
		}
		if (SolcFacts::storageCopyChecksOverlap(_to, _from))
			analysis.callableBodies[callableId].temporaryMemoryWrites = true;
	}

	bool visit(InlineAssembly const& _assembly) override
	{
		analysis.callablesWithInlineAssembly.insert(callableId);
		auto prepared = SolcFacts::prepareAssembly(_assembly);
		auto& body = analysis.callableBodies[callableId];
		body.needsApplication = true;
		body.assemblyEffects += prepared->facts.rootEffects;
		if (prepared->facts.rootEffects.memory == solidity::yul::SideEffects::Write)
			for (auto const& [_, reference]: prepared->externalReferences)
				if (auto const* variable = dynamic_cast<VariableDeclaration const*>(reference.declaration);
					variable && !variable->type()->isValueType() && variable->type()->dataStoredIn(DataLocation::Memory))
					body.assemblyWrites.insert(variable->id());
		if (prepared->facts.canTerminate) analysis.callablesWithRawReturn.insert(callableId);
		if (prepared->facts.usesDelegateCall) analysis.callablesThatDelegate.insert(callableId);
		if (prepared->facts.usesTransient) analysis.callablesWithTransientAccess.insert(callableId);
		if (prepared->facts.usesExternalCalls) analysis.callablesWithInnerTransactions.insert(callableId);
		if (prepared->facts.usesExtCodeSize) analysis.callablesReadingCode.insert(callableId);
		if (prepared->facts.readsReturnData) analysis.callablesReadingReturnData.insert(callableId);
		if (prepared->facts.usesCalldata)
		{
			analysis.callablesWithOwnCalldata.insert(callableId);
			analysis.callablesWithAssemblyCalldata.insert(callableId);
		}
		if (prepared->facts.usesStorage)
			analysis.callablesWithStorageSlotAccess.insert(callableId);
		if (prepared->facts.observesMemoryLayout) analysis.callablesObservingMemory.insert(callableId);
		analysis.assemblyCallables.emplace(_assembly.id(), callableId);
		analysis.preparedAssemblies.emplace(_assembly.id(), std::move(prepared));
		for (auto const& [_, reference]: _assembly.annotation().externalReferences)
			if (reference.declaration)
			{
				if (auto const* declaration = dynamic_cast<VariableDeclaration const*>(reference.declaration))
				{
					if (declaration->referenceLocation() == VariableDeclaration::Location::CallData)
					{
						analysis.callablesWithOwnCalldata.insert(callableId);
						analysis.callablesWithAssemblyCalldata.insert(callableId);
					}
					if (!declaration->isStateVariable() && !declaration->type()->isValueType()
						&& declaration->type()->dataStoredIn(DataLocation::Memory))
						analysis.callablesObservingMemory.insert(callableId);
				}
				writtenDeclarations.insert(reference.declaration->id());
				if (reference.suffix == "slot")
					analysis.callablesWithStorageSlotAccess.insert(callableId);
			}
		return false;
	}

	bool visit(FunctionCall const& _call) override
	{
		analysis.callableBodies[callableId].calls.push_back(&_call);
		// `address(L)` of a library is its application id (ExecutionContext::libraryAddress).
		if (_call.annotation().kind.set() && *_call.annotation().kind == FunctionCallKind::TypeConversion
			&& _call.arguments().size() == 1)
		{
			auto const* argument = _call.arguments()[0].get();
			Declaration const* named = nullptr;
			if (auto const* identifier = SolcFacts::expressionAs<Identifier>(argument))
				named = identifier->annotation().referencedDeclaration;
			else if (auto const* member = SolcFacts::expressionAs<MemberAccess>(argument))
				named = member->annotation().referencedDeclaration;
			if (auto const* library = dynamic_cast<ContractDefinition const*>(named); library && library->isLibrary())
				analysis.callableBodies[callableId].libraryIds.insert(library->name());
		}
		auto const plan = planCall(_call);
		auto const* type = plan.functionType;
		if (!type)
			return true;
		using K = FunctionType::Kind;
		auto const kind = type->kind();
		// Pure crypto and bit operations need no application; native transaction, application and asset
		// operations do, and so does a call that leaves the program, a linked library's function among them.
		// Any other public library function runs here.
		auto& body = analysis.callableBodies[callableId];
		if (kind == K::Creation) body.creations.emplace_back(&_call, loopDepth > 0);
		// What a loop runs of this program: an internal call, a library function lowered here, a self-call.
		if (loopDepth > 0)
		{
			if (plan.isFunctionPointer || (kind == K::Internal && !plan.declaration)) body.loopRunsUnnamedCode = true;
			else if (plan.declaration && (kind == K::Internal || kind == K::DelegateCall || plan.isSelfCall))
				body.loopCallees.insert(plan.declaration);
		}
		// A linked library's function runs in a delegate copy of the library's program, which this callable creates
		// with the creator account and calls as the escrow (SolExternalCall::linkedLibraryCall): it delegates and
		// sends inner transactions.
		bool const linkedLibraryCall = kind == K::DelegateCall && plan.declaration
			&& SolcFacts::runsInLinkedLibrary(*plan.declaration, analysis.linkedLibraries);
		if (plan.declaration && analysis.avmIntrinsics.count(plan.declaration->id()))
			body.needsApplication |= plan.declaration->stateMutability() != StateMutability::Pure;
		else if (linkedLibraryCall)
		{
			body.needsApplication = true;
			body.libraryIds.insert(plan.declaration->annotation().contract->name());
		}
		else if (kind == K::DelegateCall && plan.declaration
			&& plan.declaration->annotation().contract && plan.declaration->annotation().contract->isLibrary())
			body.libraryCalls.push_back(plan.declaration);
		else if (kind == K::External || kind == K::BareCall || kind == K::BareStaticCall
			|| kind == K::BareDelegateCall || kind == K::Send || kind == K::Transfer)
			body.needsApplication = true;
		// A self-call (typed, getter, low-level, transfer/send) is a real CALL
		// through a delegate copy of this program.
		if (plan.isSelfCall && (kind == K::External || kind == K::BareCall || kind == K::BareStaticCall
			|| kind == K::Transfer || kind == K::Send))
		{
			selfCallees.insert(SolcFacts::expressionAs<MemberAccess>(plan.callee));
			analysis.callablesThatSelfCall.insert(callableId);
			analysis.selfCallSites.try_emplace(callableId, &_call);
			analysis.callablesThatDelegate.insert(callableId);
		}
		if (kind == K::BareDelegateCall || linkedLibraryCall)
			analysis.callablesThatDelegate.insert(callableId);
		if (kind == K::External || kind == K::BareCall || kind == K::BareStaticCall || kind == K::BareDelegateCall
			|| kind == K::Creation || kind == K::Send || kind == K::Transfer || kind == K::Selfdestruct
			|| linkedLibraryCall || (plan.declaration && analysis.avmIntrinsics.count(plan.declaration->id())))
			analysis.callablesWithInnerTransactions.insert(callableId);
		if (plan.isSelfCall && _call.arguments().size() == 1 && (kind == K::BareCall || kind == K::BareStaticCall)
			&& !namesSelfRoute(*_call.arguments()[0]))
			analysis.callablesWithOpaqueSelfCall.insert(callableId);
		// An external pointer can point at this contract: a self-call at runtime.
		if (plan.isFunctionPointer && kind == K::External)
		{
			analysis.callablesWithIndirectCalls.insert(callableId);
			analysis.callablesWithExternalPointerCalls.insert(callableId);
		}
		// selfdestruct halts like Yul stop().
		if (kind == K::Selfdestruct)
			analysis.callablesWithRawReturn.insert(callableId);
		// Runtime signature hashing may leave a temporary copy above FMP.
		if (kind == K::ABIEncodeWithSignature && !typeAs<StringLiteralType>(_call.arguments()[0]->annotation().type))
			analysis.callableBodies[callableId].temporaryMemoryWrites = true;
		if (kind == K::ArrayPush || kind == K::ArrayPop)
			if (auto const* member = SolcFacts::expressionAs<MemberAccess>(plan.callee))
			{
				analysis.callableBodies[callableId].writes.push_back(&member->expression());
				// solc's legacy pipeline stores a pushed value as an assigned one; the fact is kept for both
				// pipelines.
				auto const* array = typeAs<ArrayType>(member->expression().annotation().type);
				if (array && kind == K::ArrayPush && _call.arguments().size() == 1)
					noteStoredValue(array->baseType(), _call.arguments()[0]->annotation().type);
			}
		if (SolcFacts::isMemoryEncoding(_call))
			analysis.callablesWithMemoryEncoding.insert(callableId);
		if (SolcFacts::isMemoryEncoding(_call) && kind != K::ABIEncode)
			analysis.callablesWithUnalignedAllocations.insert(callableId);
		if (kind == K::Internal && !dynamic_cast<FunctionDefinition const*>(ASTNode::referencedDeclaration(*plan.callee)))
		{
			analysis.internalPointerCalls.emplace_back(callableId, type);
			analysis.callablesWithIndirectCalls.insert(callableId);
		}
		return true;
	}

	bool recordWrite(Expression const& expression)
	{
		if (expression.annotation().willBeWrittenTo)
			analysis.callableBodies[callableId].writes.push_back(&expression);
		return true;
	}
	bool visit(MemberAccess const& expression) override
	{
		noteSlotState(expression.annotation().referencedDeclaration);
		if (auto const* id = SolcFacts::expressionAs<Identifier>(&expression.expression()))
			if (auto const* message = dynamic_cast<MagicVariableDeclaration const*>(id->annotation().referencedDeclaration);
				message && message->name() == "msg" && (expression.memberName() == "value"
					|| expression.memberName() == "sender" || expression.memberName() == "data"))
				analysis.callableBodies[callableId].needsApplication = true;
		// `super` resolves against the most derived contract's order.
		if (auto const* base = dynamic_cast<MagicVariableDeclaration const*>(
				ASTNode::referencedDeclaration(expression.expression())); base && base->name() == "super")
			analysis.callablesWithIndirectCalls.insert(callableId);
		// A `this.f` value (not called here, e.g. `.selector`, encodeCall, a
		// pointer): a self-call only where an external pointer is called.
		if (auto const* type = typeAs<FunctionType>(expression.annotation().type);
			type && type->kind() == FunctionType::Kind::External && SolcFacts::isThis(expression.expression())
			&& !selfCallees.count(&expression))
		{
			analysis.callablesTakingSelfPointers.insert(callableId);
			analysis.selfPointerSites.try_emplace(callableId, &expression);
		}
		if ((expression.memberName() == "code" || expression.memberName() == "codehash")
			&& typeAs<AddressType>(expression.expression().annotation().type) && !constructorBody)
			analysis.callablesReadingCode.insert(callableId);
		if (auto const* magic = typeAs<MagicType>(expression.expression().annotation().type);
			magic && magic->kind() == MagicType::Kind::Message && !constructorBody
			&& (expression.memberName() == "data" || expression.memberName() == "sig"))
			analysis.callablesReadingMessageData.insert(callableId);
		return recordWrite(expression);
	}
	bool visit(IndexAccess const& expression) override { return recordWrite(expression); }
	bool visit(IndexRangeAccess const& expression) override { return recordWrite(expression); }
	bool visit(UnaryOperation const& expression) override
	{
		if (expression.getOperator() == Token::Delete)
			analysis.callableBodies[callableId].writes.push_back(&expression.subExpression());
		return true;
	}

};

bool hasLazyCalldata(std::vector<ASTPointer<VariableDeclaration>> const& _declarations)
{
	return std::any_of(_declarations.begin(), _declarations.end(), [](auto const& declaration) {
		return declaration->referenceLocation() == VariableDeclaration::Location::CallData
			&& lazyCalldataObservable(declaration->type());
	});
}

/// Walk every implemented function body, then every implemented modifier
/// body, once with `_walker`.
void collectBodyFacts(BodyFactsWalker& _walker)
{
	// A callable runs the initializer of each constant it names (SolcFacts::forEachConstantInitializer): its
	// facts are the callable's. `constants`: those walked for the callable at hand.
	NodeSet<VariableDeclaration> constants;
	auto walk = [&](ASTNode const& _root) {
		_root.accept(_walker);
		SolcFacts::forEachConstantInitializer(_root, constants,
			[&](Expression const& _initializer) { _initializer.accept(_walker); });
	};
	for (auto const& [_, function]: _walker.analysis.functionDeclarations)
		if (function->isImplemented())
		{
			constants.clear();
			_walker.callableId = function->id();
			_walker.constructorBody = function->isConstructor();
			_walker.analysis.callableBodies.try_emplace(function->id());
			for (auto const& parameter: function->returnParameters())
				if (parameter->referenceLocation() == VariableDeclaration::Location::CallData)
					_walker.analysis.callablesWithOwnCalldata.insert(function->id());
			if (hasLazyCalldata(function->parameters()) || hasLazyCalldata(function->returnParameters()))
				_walker.analysis.callablesWithLazyCalldata.insert(function->id());
			walk(function->body());
			for (auto const& modifier: function->modifiers())
				if (auto const* arguments = modifier->arguments())
				{
					for (auto const& argument: *arguments) walk(*argument);
				}
		}
	_walker.constructorBody = false;
	for (auto const* contract: _walker.analysis.contracts)
	{
		for (auto const* modifier: contract->functionModifiers())
			if (modifier && modifier->isImplemented())
			{
				if (hasLazyCalldata(modifier->parameters()))
					_walker.analysis.callablesWithLazyCalldata.insert(modifier->id());
				constants.clear();
				_walker.callableId = modifier->id();
				_walker.analysis.callableBodies.try_emplace(modifier->id());
				walk(modifier->body());
			}
		// State-variable initializers and inheritance-specifier arguments
		// run at creation; they are callable `contract->id()`.
		constants.clear();
		_walker.callableId = contract->id();
		_walker.analysis.callableBodies.try_emplace(contract->id());
		for (auto const* variable: contract->stateVariables())
			if (!variable->isConstant() && variable->value())
			{
				walk(*variable->value());
				_walker.noteStoredValue(variable->type(), variable->value()->annotation().type);
			}
		for (auto const& specifier: contract->baseContracts())
			if (auto const* arguments = specifier->arguments())
				for (auto const& argument: *arguments) walk(*argument);
		// The getter of a public constant returns its initializer; it is callable `variable->id()`.
		for (auto const* variable: contract->stateVariables())
			if (hasConstantGetter(*variable))
			{
				constants.clear();
				_walker.callableId = variable->id();
				_walker.analysis.callableBodies.try_emplace(variable->id());
				walk(*variable->value());
			}
	}
}

/// The library calls of each program's reachable bodies (collectBodyFacts): the public library functions a
/// DELEGATECALL enters.
void collectLibraryFrames(SourceAnalysis& _out)
{
	for (auto const& [contractId, reachable]: _out.reachableCallablesByContract)
	{
		auto& frames = _out.libraryFramesByContract[contractId];
		for (auto id: reachable)
			if (auto body = _out.callableBodies.find(id); body != _out.callableBodies.end())
				for (auto const* function: body->second.libraryCalls)
					frames.insert(function->id());
	}
}

} // namespace

bool ProgramPlan::pointerNeedsCalldata(FunctionType const& type) const
{
	if (type.kind() != FunctionType::Kind::Internal) return false;
	for (auto const& [id, function]: functionDeclarations)
		if (callablesWithCalldata.contains(id) && SolcFacts::internalSignatureMatches(*function, type)) return true;
	return false;
}

std::set<size_t> ProgramPlan::pointerMemoryPositions(FunctionType const& type, bool _returns) const
{
	std::set<size_t> result;
	if (type.kind() != FunctionType::Kind::Internal) return result;
	for (auto const& [_, function]: functionDeclarations)
		if (SolcFacts::internalSignatureMatches(*function, type))
		{
			auto const& positions = _returns ? function->returnParameters() : function->parameters();
			for (size_t i = 0; i < positions.size(); ++i)
				if (memoryRepresentation.usesPointer(*positions[i])) result.insert(i);
		}
	return result;
}

std::string SourceAnalysis::artifactName(ContractDefinition const& _contract) const
{
	auto const stem = artifactStems.find(_contract.fullyQualifiedName());
	return stem == artifactStems.end() ? _contract.name() : stem->second;
}

SourceAnalysis SourceAnalysis::analyze(CompilerStack& _compiler, std::set<std::string> _linkedLibraries)
{
	SourceAnalysis result;
	result.linkedLibraries = std::move(_linkedLibraries);
	// solc emits colliding contract names under their fully qualified name
	// (CompilerStack::filesystemFriendlyName); unique names stay plain. The
	// backend derives artifact stems from the AWST contract name, so apply the
	// same rule here, sanitized to the artifact-stem alphabet.
	for (auto const& qualifiedName: _compiler.contractNames())
	{
		std::string friendly = _compiler.filesystemFriendlyName(qualifiedName);
		if (friendly == qualifiedName.substr(qualifiedName.rfind(':') + 1))
			continue;
		for (auto& c: friendly)
			if (!(std::isalnum(static_cast<unsigned char>(c)) || c == '_'))
				c = '_';
		if (!friendly.empty() && std::isdigit(static_cast<unsigned char>(friendly.front())))
			friendly.insert(friendly.begin(), '_');
		result.artifactStems[qualifiedName] = friendly;
	}

	collectContractFacts(_compiler, result);
	indexFunctionDeclarations(_compiler, result);
	closeReachability(result);

	BodyFactsWalker bodyFactsWalker(result);

	// Body/Yul facts are invariant: collect them once. A program closes the calldata needs over its own calls
	// (ProgramPlan::callablesWithCalldata).
	collectBodyFacts(bodyFactsWalker);
	collectLibraryFrames(result);
	closeCreationOverLibraryCalls(result);
	for (auto id: bodyFactsWalker.writtenDeclarations)
		result.stableFunctionPointers.erase(id);

	return result;
}

std::set<std::string> SourceAnalysis::libraryIdsNeeded(solidity::frontend::ContractDefinition const& _contract) const
{
	std::set<std::string> ids;
	std::set<int64_t> seen;
	std::vector<ContractDefinition const*> pending{&_contract};
	while (!pending.empty())
	{
		auto const* contract = pending.back();
		pending.pop_back();
		if (!seen.insert(contract->id()).second) continue;
		if (auto const reached = reachableCallablesByContract.find(contract->id());
			reached != reachableCallablesByContract.end())
			for (auto callable: reached->second)
				if (auto const body = callableBodies.find(callable); body != callableBodies.end())
					ids.insert(body->second.libraryIds.begin(), body->second.libraryIds.end());
		for (auto const& [created, _]: contract->annotation().contractDependencies) pending.push_back(created);
	}
	return ids;
}

std::vector<SourceAnalysis::CreationSite> SourceAnalysis::creationSites(int64_t _contractId) const
{
	std::set<int64_t> callables = reachableCallablesByContract.at(_contractId);
	if (auto const creation = creationCallablesByContract.find(_contractId); creation != creationCallablesByContract.end())
		callables.insert(creation->second.begin(), creation->second.end());
	// Caller -> callees: the contract's own call graphs (virtual functions, modifiers and `super` resolved for it) and
	// the source references, which go on through library functions where solc's graphs stop.
	std::map<int64_t, std::set<int64_t>> callees;
	if (auto const graph = internalCallersByContract.find(_contractId); graph != internalCallersByContract.end())
		for (auto const& [callee, callers]: graph->second)
			for (auto caller: callers) callees[caller].insert(callee);
	for (auto callable: callables)
		if (auto const references = callableReferences.find(callable); references != callableReferences.end())
			callees[callable].insert(references->second.begin(), references->second.end());
	// A loop calls a function by its declaration, which the contract may override: every function of that name can
	// run more than once.
	std::set<std::string> loopNames;
	bool unnamed = false;
	for (auto callable: callables)
		if (auto const body = callableBodies.find(callable); body != callableBodies.end())
		{
			unnamed |= body->second.loopRunsUnnamedCode;
			for (auto const* function: body->second.loopCallees) loopNames.insert(function->name());
		}
	std::vector<int64_t> pending;
	for (auto callable: callables)
		if (auto const function = functionDeclarations.find(callable);
			function != functionDeclarations.end() && loopNames.count(function->second->name()))
			pending.push_back(callable);
	// A recursion: a callable its own callees reach.
	for (auto callable: callables)
	{
		std::set<int64_t> seen;
		std::vector<int64_t> next(callees[callable].begin(), callees[callable].end());
		while (!next.empty())
		{
			auto const current = next.back();
			next.pop_back();
			if (current == callable)
			{
				pending.push_back(callable);
				break;
			}
			if (seen.insert(current).second)
				next.insert(next.end(), callees[current].begin(), callees[current].end());
		}
	}
	// Those and everything they call.
	std::set<int64_t> repeated;
	while (!pending.empty())
	{
		auto const callable = pending.back();
		pending.pop_back();
		if (repeated.insert(callable).second)
			pending.insert(pending.end(), callees[callable].begin(), callees[callable].end());
	}
	std::vector<CreationSite> sites;
	for (auto callable: callables)
		if (auto const body = callableBodies.find(callable); body != callableBodies.end())
			for (auto const& [call, inLoop]: body->second.creations)
				if (auto const* created = typeAs<ContractType>(call->annotation().type))
					sites.push_back({call, &created->contractDefinition(), unnamed || inLoop || repeated.count(callable) > 0});
	return sites;
}

uint64_t SourceAnalysis::declaredStorageDeposit(ContractDefinition const& _contract) const
{
	// A declared page box holds the words from the page's first to its last written one (storage-format.md), under
	// a name of slot storage's 32-byte key length. Variables above the declared region live in hashed pages.
	constexpr uint64_t pageKeyLength = 32;
	std::map<solidity::u256, solidity::u256> lastWord;
	for (auto const& [variable, slot, offset]:
		TypeProvider::contract(_contract)->linearizedStateVariables(DataLocation::Storage))
	{
		if (!variable || !variable->type()) continue;
		solidity::u256 const last = slot + variable->type()->storageSize() - 1;
		for (solidity::u256 word = slot; word <= last && word < kEvmDenseSlotLimit;
			word = (word / kEvmSlotsPerPage + 1) * kEvmSlotsPerPage)
		{
			solidity::u256 const page = word / kEvmSlotsPerPage;
			solidity::u256 const end = std::min<solidity::u256>(last, (page + 1) * kEvmSlotsPerPage - 1);
			auto& pageLast = lastWord[page];
			pageLast = std::max(pageLast, end - page * kEvmSlotsPerPage);
		}
	}
	uint64_t deposit = 0;
	for (auto const& [page, word]: lastWord)
		deposit += avm::boxFlatMinBalance
			+ avm::boxByteMinBalance * (pageKeyLength + 32 * (static_cast<uint64_t>(word) + 1));
	return deposit;
}

bool SourceAnalysis::needsPostInit(solidity::frontend::ContractDefinition const& contract) const
{
	// This remains an AVM policy, not a solc reachability fact: all mutable
	// initialization and constructor work conservatively defer.
	for (auto const* base: contract.annotation().linearizedBaseContracts)
	{
		if (base->constructor()) return true;
		for (auto const* variable: base->stateVariables())
			if (variable->value() && !variable->isConstant() && !variable->immutable()) return true;
	}
	// What is left, immutable initializers and base arguments, waits when a body it reaches needs the application.
	auto const reached = creationCallablesByContract.find(contract.id());
	solAssert(reached != creationCallablesByContract.end(), "missing solc creation graph for " + contract.name());
	return std::ranges::any_of(reached->second, [&](int64_t callable) {
		// An intrinsic's Solidity body never runs.
		auto const body = callableBodies.find(callable);
		return body != callableBodies.end() && body->second.needsApplication && !avmIntrinsics.count(callable);
	});
}

} // namespace puyasol::builder
