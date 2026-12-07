/// @file SolcFacts_Yul.cpp
/// SolcFacts over inline assembly: preparation, effect/slot/memory scans
/// (analyzeYul) and Yul constant and argument facts.

#include "builder/solc/SolcFacts.h"
#include "builder/solc/PreparedAssembly.h"
#include "builder/solc/SolcTypes.h"
#include "builder/solc/SolcConstFold.h"
#include "Logger.h"

#include <libsolidity/ast/AST.h>
#include <libsolidity/ast/CallGraph.h>
#include <libsolidity/ast/ASTVisitor.h>
#include <libsolidity/ast/Types.h>
#include <libsolidity/ast/TypeProvider.h>
#include <libsolutil/CommonData.h>
#include <libsolutil/Exceptions.h>
#include <libsolutil/Keccak256.h>
#include <libsolutil/Numeric.h>
#include <libyul/AST.h>
#include <libyul/Dialect.h>
#include <libyul/SideEffects.h>
#include <libyul/optimiser/CallGraphGenerator.h>
#include <libyul/optimiser/ASTWalker.h>
#include <libyul/optimiser/Disambiguator.h>
#include <libyul/Scope.h>
#include <libyul/optimiser/DataFlowAnalyzer.h>
#include <libyul/optimiser/KnowledgeBase.h>
#include <libyul/optimiser/NameCollector.h>
#include <libyul/optimiser/Semantics.h>
#include <libyul/optimiser/SSAValueTracker.h>
#include <libyul/optimiser/SimplificationRules.h>
#include <libyul/backends/evm/EVMDialect.h>
#include <libevmasm/SemanticInformation.h>

#include <algorithm>
#include <map>
#include <optional>
#include <set>
#include <functional>
#include <type_traits>
#include <variant>
#include <vector>

namespace puyasol::builder
{

using namespace solidity::yul;

namespace
{

/// Resolves like solc's AsmAnalyzer: a name declared in Yul scope is the Yul
/// declaration, even when an external reference elsewhere in the block spells
/// it (a Yul function's `n` beside a Solidity constant `n`); only a name with no
/// Yul declaration is external and keeps its spelling. Every Yul declaration is
/// renamed by the dispenser, which never yields an external name, and Yul
/// variables also get a `.y` suffix: no Solidity name contains a dot and no
/// external suffix is `y`, so a rename (`i` -> `i_1`) cannot land on a Solidity
/// parameter or return of the same name either.
class YulLocalNamer: public Disambiguator
{
public:
	using Disambiguator::Disambiguator;

protected:
	YulName translateIdentifier(YulName _originalName) override
	{
		auto const* id = m_scopes.back()->lookup(_originalName);
		if (!id)
		{
			solAssert(m_externallyUsedIdentifiers.contains(_originalName), "unresolved Yul identifier");
			return _originalName;
		}
		if (!m_translations.contains(id))
			m_translations[id] = m_nameDispenser.newName(_originalName);
		auto const& translated = m_translations.at(id);
		if (!std::holds_alternative<Scope::Variable>(*id))
			return translated;
		return YulName{translated.str() + ".y"};
	}
};

/// Walks the block and only the user functions reachable from it.
struct ReachableWalker: ASTWalker
{
	std::set<std::string> const& reachable;
	explicit ReachableWalker(std::set<std::string> const& _reachable): reachable(_reachable) {}
	using ASTWalker::operator();
	void operator()(FunctionDefinition const& function) override
	{
		if (reachable.contains(function.name.str()))
			ASTWalker::operator()(function);
	}
};

/// Incoming arguments of the reachable user functions.
struct Calls: ReachableWalker
{
	PreparedAssembly& assembly;
	explicit Calls(PreparedAssembly& a): ReachableWalker(a.facts.reachableFunctions), assembly(a) {}
	using ReachableWalker::operator();
	void operator()(FunctionCall const& call) override
	{
		if (auto const* id = std::get_if<Identifier>(&call.functionName))
			if (auto f = assembly.facts.functions.find(id->name.str()); f != assembly.facts.functions.end())
				for (size_t i = 0; i < call.arguments.size(); ++i)
				{
					auto const& p = f->second->parameters.at(i).name;
					if (!assembly.facts.assignedVariables.count(p.str()))
						assembly.incomingArguments[p].push_back(&call.arguments[i]);
				}
		ASTWalker::operator()(call);
	}
};

// Memory access inside the scratch words [0, 0x40) cannot learn where any
// object lies; the free-memory pointer, msize and any other offset can. An
// offset derived from a memory object the block names is judged the same way:
// naming one marks the block's callable as observing anyway (SourceAnalysis),
// and the program closes that mark over its callers and callees.
struct Layout: ReachableWalker
{
	PreparedAssembly const& assembly;
	EVMDialect const* evm;
	bool observes = false;
	/// A memory write not provably inside the scratch words [0, 0x40): it can
	/// reach the free-memory pointer, objects or memory past them.
	bool writesOutsideScratch = false;
	/// An mload/mstore whose offset is not a literal: its word may straddle a memory page.
	bool dynamicMemoryWords = false;
	bool usesMSize = false;
	explicit Layout(PreparedAssembly const& a):
		ReachableWalker(a.facts.reachableFunctions), assembly(a), evm(dynamic_cast<EVMDialect const*>(a.dialect)) {}
	using ReachableWalker::operator();
	std::optional<solidity::u256> literal(Expression const& e) const
	{
		if (auto const* l = std::get_if<Literal>(&e))
			return l->value.value(); // (no unlimited literal: those are arguments of object-mode builtins)
		if (auto const* id = std::get_if<Identifier>(&e))
			if (auto it = assembly.facts.constantValues.find(id->name.str());
				it != assembly.facts.constantValues.end())
				return solidity::u256(it->second);
		return std::nullopt;
	}
	void operator()(FunctionCall const& call) override
	{
		auto const* name = std::get_if<BuiltinName>(&call.functionName);
		using solidity::evmasm::SemanticInformation;
		if (name && evm) usesMSize |= evm->builtin(name->handle).isMSize;
		for (auto const& argument: call.arguments) visit(argument);
		if (!name || (observes && writesOutsideScratch)) return;
		if (!evm) { observes = writesOutsideScratch = true; return; }
		auto const& fn = evm->builtin(name->handle);
		if (fn.sideEffects.memory == SideEffects::None && !fn.isMSize) return;
		bool const writes = fn.sideEffects.memory == SideEffects::Write;
		if (fn.isMSize || !fn.instruction)
		{
			observes = true;
			writesOutsideScratch |= writes;
			return;
		}
		for (auto const& op: SemanticInformation::readWriteOperations(*fn.instruction))
		{
			if (op.location != SemanticInformation::Location::Memory) continue;
			bool const write = op.effect == SemanticInformation::Effect::Write;
			auto const& args = call.arguments;
			if (!op.startParameter)
			{
				observes = true;
				writesOutsideScratch |= write;
				continue;
			}
			std::optional<solidity::u256> length;
			if (op.lengthConstant) length = *op.lengthConstant;
			else if (op.lengthParameter) length = literal(args.at(*op.lengthParameter));
			else if (*op.startParameter + 2 == args.size())
				length = literal(args.at(*op.startParameter + 1)); // the call family's out size
			auto const start = literal(args.at(*op.startParameter));
			bool const inScratch = start && length && *start <= 0x40 && *length <= 0x40 && *start + *length <= 0x40;
			writesOutsideScratch |= write && !inScratch;
			dynamicMemoryWords |= !start && op.lengthConstant && *op.lengthConstant == 32;
			if (!inScratch)
				observes = true;
		}
	}
};

// Fixed slots: literals, Yul constants, a state variable's own slot, a
// Solidity constant, or a Yul function parameter every call of the block
// passes one of these. A Solidity parameter is not fixed here
// (SlotDerivation-style arithmetic in one block can feed a StorageSlot
// re-point in another): it is resolved per program from its call sites.
struct SlotAccess: ReachableWalker
{
	PreparedAssembly const& assembly;
	Dialect const& dialect;
	std::optional<BuiltinHandle> load, store, add;
	bool raw = false;
	std::set<int64_t> parameters;
	std::set<solidity::u256> numbers;
	bool unfolded = false;
	SlotAccess(PreparedAssembly const& a, Dialect const& d):
		ReachableWalker(a.facts.reachableFunctions), assembly(a), dialect(d), load(d.storageLoadFunctionHandle()),
		store(d.storageStoreFunctionHandle()), add(d.findBuiltin("add")) {}
	using ReachableWalker::operator();
	/// The Solidity variable an identifier of this block names, and its suffix
	/// (`.slot`, `.offset`, ...); none for a Yul variable. External references
	/// are keyed by node address, so `_id` must be the block's own node.
	struct VariableRef
	{
		solidity::frontend::VariableDeclaration const* declaration = nullptr;
		std::string suffix;
	};
	VariableRef variableOf(Identifier const* _id) const
	{
		auto ref = _id ? assembly.externalReferences.find(_id) : assembly.externalReferences.end();
		if (ref == assembly.externalReferences.end()) return {};
		return {dynamic_cast<solidity::frontend::VariableDeclaration const*>(ref->second.declaration), ref->second.suffix};
	}
	std::optional<solidity::u256> identifierValue(Identifier const& _id, unsigned _depth) const
	{
		if (auto it = assembly.facts.constantValues.find(_id.name.str()); it != assembly.facts.constantValues.end())
			return solidity::u256(it->second);
		auto const ref = variableOf(&_id);
		if (ref.declaration && ref.suffix.empty() && ref.declaration->isConstant())
			return SolcConstFold::constantVarEvmWord(*ref.declaration);
		// A local assigned once is the number its definition is (`let s := CONST`).
		if (auto definition = assembly.immutableDefinitions.find(_id.name);
			definition != assembly.immutableDefinitions.end() && _depth < 8)
			return slotValue(*definition->second, _depth + 1);
		return std::nullopt;
	}
	/// The number a slot is: a literal, a Yul constant, a Solidity constant (a
	/// state variable's `.slot` is not), a local assigned once from one of
	/// these, or a movable expression solc's simplification rules fold over
	/// them (`add(CONST, 1)`).
	std::optional<solidity::u256> slotValue(Expression const& e, unsigned _depth = 0) const
	{
		if (auto const* literal = std::get_if<Literal>(&e))
			return literal->kind == LiteralKind::Number ? std::optional(literal->value.value()) : std::nullopt;
		if (auto const* id = std::get_if<Identifier>(&e))
			return identifierValue(*id, _depth);
		auto value = SolcFacts::yulConstantValue(e, dialect, [&](Identifier const& id) -> std::optional<std::string> {
			auto word = identifierValue(id, _depth);
			return word ? std::optional(word->str()) : std::nullopt;
		});
		return value ? std::optional(solidity::u256(*value)) : std::nullopt;
	}
	/// A Yul function's parameter it never assigns, passed a number (slotValue) at every call, directly or
	/// through a parameter of its caller that is.
	bool numberAtEveryCall(Identifier const& _id, unsigned _depth = 0) const
	{
		auto const incoming = assembly.incomingArguments.find(_id.name);
		if (incoming == assembly.incomingArguments.end() || incoming->second.empty() || _depth >= 8) return false;
		return std::all_of(incoming->second.begin(), incoming->second.end(), [&](Expression const* _argument) {
			if (slotValue(*_argument)) return true;
			auto const* id = std::get_if<Identifier>(_argument);
			return id && numberAtEveryCall(*id, _depth + 1);
		});
	}
	/// `p.slot` of a storage pointer (local or parameter).
	bool pointerSlot(Expression const& e) const
	{
		auto const ref = variableOf(std::get_if<Identifier>(&e));
		return ref.declaration && ref.suffix == "slot" && !ref.declaration->isStateVariable()
			&& ref.declaration->type()->dataStoredIn(solidity::frontend::DataLocation::Storage);
	}
	/// What a slot expression is: a number (slotValue); `p.slot` of a storage
	/// pointer, or `add(p.slot, k)` with a small literal k (word k of p's
	/// object), whose lowering uses p's handle; a value parameter; a state
	/// variable's `.slot` (its layout slot, handled by typed code); fixed but
	/// not a number; or not fixed at all.
	enum class Slot { Raw, Value, Pointer, PointerPlus, Parameter, State, Unfolded };
	Slot classify(Expression const& e)
	{
		if (slotValue(e)) return Slot::Value;
		if (std::holds_alternative<Literal>(e)) return Slot::Unfolded;
		auto const* id = std::get_if<Identifier>(&e);
		if (!id)
		{
			auto const& call = std::get<FunctionCall>(e);
			auto const* builtin = std::get_if<BuiltinName>(&call.functionName);
			if (builtin && add && builtin->handle == *add && call.arguments.size() == 2)
				for (size_t side = 0; side < 2; ++side)
					if (auto const* k = std::get_if<Literal>(&call.arguments[1 - side]); pointerSlot(call.arguments[side])
						&& k && k->kind == LiteralKind::Number && k->value.value() < (solidity::u256(1) << 32))
						return Slot::PointerPlus;
			return Slot::Raw;
		}
		auto const [declaration, suffix] = variableOf(id);
		if (declaration && suffix == "slot")
			return declaration->isStateVariable() ? Slot::State
				: declaration->type()->dataStoredIn(solidity::frontend::DataLocation::Storage) ? Slot::Pointer : Slot::Raw;
		// `function w(s, v) { sstore(s, v) }` called with constants: each execution addresses a fixed slot.
		if (!declaration && numberAtEveryCall(*id)) return Slot::Value;
		if (!declaration || !suffix.empty()) return Slot::Raw;
		// A constant constantVarEvmWord does not evaluate.
		if (declaration->isConstant()) return Slot::Unfolded;
		if (!declaration->isCallableOrCatchParameter() || !declaration->type()->isValueType())
			return Slot::Raw;
		// Assigned here, it is no longer what the callers pass.
		if (assembly.facts.assignedVariables.contains(id->name.str())) return Slot::Raw;
		// Fixed if every reachable call passes a constant: resolved per
		// program (CompilationSession::resolveSlotParameters).
		parameters.insert(declaration->id());
		return Slot::Parameter;
	}
	/// The numbers a Slot::Value expression is: its own, or each call's for a Yul parameter (numberAtEveryCall).
	void collectNumbers(Expression const& e, unsigned _depth = 0)
	{
		if (auto value = slotValue(e))
		{
			numbers.insert(*value);
			return;
		}
		auto const* id = std::get_if<Identifier>(&e);
		auto const incoming = id ? assembly.incomingArguments.find(id->name) : assembly.incomingArguments.end();
		if (incoming == assembly.incomingArguments.end() || _depth >= 8) return;
		for (auto const* argument: incoming->second) collectNumbers(*argument, _depth + 1);
	}
	void record(Expression const& slot)
	{
		switch (classify(slot))
		{
		case Slot::Raw: raw = true; break;
		case Slot::Value: collectNumbers(slot); break;
		case Slot::Unfolded: unfolded = true; break;
		default: break;
		}
	}
	void operator()(FunctionCall const& call) override
	{
		if (auto const* builtin = std::get_if<BuiltinName>(&call.functionName))
			if (((load && builtin->handle == *load) || (store && builtin->handle == *store))
				&& !call.arguments.empty())
				record(call.arguments.front());
		ASTWalker::operator()(call);
	}
	void operator()(Assignment const& assignment) override
	{
		for (auto const& variable: assignment.variableNames)
			if (variableOf(&variable).suffix == "slot")
			{
				// A multi-variable assignment's slot is raw.
				if (assignment.variableNames.size() != 1) raw = true;
				else record(*assignment.value);
			}
		ASTWalker::operator()(assignment);
	}
};

/// Reachable functions, the builtin requirements propagated over
/// solc's call graph, the terminating and storage-touching functions.
void callGraphFacts(Block const& _block, Dialect const& _dialect,
	std::map<YulName, FunctionDefinition const*> const& definitions, SolcFacts::YulAnalysis& result)
{
	auto graph = CallGraphGenerator::callGraph(_block);

	// Function definitions are declarations, not roots. Traverse only from the
	// empty-name outer context and retain user functions present in this block.
	std::set<YulName> reachable;
	std::vector<YulName> work;
	auto addCallees = [&](YulName const& _caller) {
		auto const found = graph.functionCalls.find(FunctionHandle{_caller});
		if (found == graph.functionCalls.end())
			return;
		for (auto const& callee: found->second)
			if (auto const* name = std::get_if<YulName>(&callee);
				name && definitions.count(*name) && reachable.insert(*name).second)
				work.push_back(*name);
	};
	addCallees(YulName{});
	for (size_t i = 0; i < work.size(); ++i)
		addCallees(work[i]);
	for (auto const& name: reachable)
		result.reachableFunctions.insert(name.str());

	// Propagate builtin requirements over solc's graph, including recursive
	// SCCs. The termination test is deliberately conservative: even a dead
	// return builtin retains its enclosing Solidity-frame lowering for now.
	auto const effects = SideEffectsPropagator::sideEffects(_dialect, graph);
	result.rootEffects = effects.at(FunctionHandle{YulName{}});
	auto const storageLoad = _dialect.storageLoadFunctionHandle();
	auto const storageStore = _dialect.storageStoreFunctionHandle();
	std::set<FunctionHandle> calldata, terminating;
	std::set<BuiltinHandle> calldataBuiltins;
	for (auto const* name: {"calldataload", "calldatacopy", "calldatasize"})
		if (auto handle = _dialect.findBuiltin(name))
			calldataBuiltins.insert(*handle);
	for (auto const& [caller, callees]: graph.functionCalls)
	{
		auto const* callerName = std::get_if<YulName>(&caller);
		bool const live = callerName && (*callerName == YulName{} || reachable.count(*callerName));
		for (auto const& callee: callees)
			if (auto const* builtin = std::get_if<BuiltinHandle>(&callee))
			{
				auto const& info = _dialect.builtin(*builtin);
				if (calldataBuiltins.count(*builtin))
					calldata.insert(caller);
				if (live)
				{
					// Only an explicit sload/sstore needs the storage dispatcher (the
					// side-effect propagator also counts an EVM `call` as touching
					// storage, which would internalize libraries that only call out).
					result.usesStorage |= *builtin == storageLoad || *builtin == storageStore;
					result.usesDelegateCall |= info.name == "delegatecall";
					result.usesTransient |= info.name == "tload" || info.name == "tstore";
					result.usesExtCodeSize |= info.name == "extcodesize";
					result.readsReturnData |= info.name == "returndatasize" || info.name == "returndatacopy";
					for (auto const* external: {"call", "callcode", "staticcall", "delegatecall", "create", "create2", "selfdestruct"})
						result.usesExternalCalls |= info.name == external;
				}
				if (info.controlFlowSideEffects.canTerminate)
					terminating.insert(caller);
			}
	}
	bool changed;
	do
	{
		changed = false;
		for (auto const& [caller, callees]: graph.functionCalls)
			for (auto const& callee: callees)
			{
				if (calldata.count(callee))
					changed |= calldata.insert(caller).second;
				if (terminating.count(callee))
					changed |= terminating.insert(caller).second;
			}
	} while (changed);
	result.usesCalldata = calldata.count(FunctionHandle{YulName{}});
	result.canTerminate = terminating.count(FunctionHandle{YulName{}});
	for (auto const& name: reachable)
	{
		auto handle = FunctionHandle{name};
		if (calldata.count(handle))
			result.calldataFunctions.insert(name.str());
		if (terminating.count(handle))
			result.terminatingFunctions.insert(name.str());
		if (effects.at(handle).memory == SideEffects::Write)
			result.memoryWritingFunctions.insert(name.str());
	}

}

} // namespace

void SolcFacts::analyzeYul(PreparedAssembly& _assembly)
{
	auto const& _block = _assembly.block;
	auto const& _dialect = *_assembly.dialect;
	auto& result = _assembly.facts;
	auto definitions = allFunctionDefinitions(_block);
	for (auto const& [name, definition]: definitions)
		result.functions.emplace(name.str(), definition);

	for (auto const& name: assignedVariableNames(_block))
		result.assignedVariables.insert(name.str());

	SSAValueTracker ssaValues;
	ssaValues(_block);
	for (auto [name, value]: ssaValues.values())
	{
		if (!value)
			continue;
		auto const* literal = std::get_if<Literal>(value);
		if (literal && literal->kind == LiteralKind::Number)
		{
			result.constantValues.emplace(name.str(), literal->value.value().str());
			if (literal->value.value() == 0) value = &_assembly.zero;
		}
		if (!SideEffectsCollector(_dialect, *value).movable()) continue;
		// An immutable local can snapshot a mutable variable. Never substitute
		// that initializer using the variable's later value.
		auto refs = VariableReferencesCounter::countReferences(*value);
		if (std::none_of(refs.begin(), refs.end(), [&](auto const& ref) {
			return result.assignedVariables.count(ref.first.str());
		}))
			_assembly.immutableDefinitions.emplace(name, value);
	}

	callGraphFacts(_block, _dialect, definitions, result);
	Calls calls(_assembly);
	static_cast<ASTWalker&>(calls)(_block);
	Layout layout(_assembly);
	static_cast<ASTWalker&>(layout)(_block);
	result.observesMemoryLayout = layout.observes;
	result.writesOutsideScratch = layout.writesOutsideScratch;
	result.dynamicMemoryWords = layout.dynamicMemoryWords;
	result.usesMSize = layout.usesMSize;
	SlotAccess slots(_assembly, _dialect);
	static_cast<ASTWalker&>(slots)(_block);
	result.rawStorageSlots = slots.raw;
	result.slotParameters = std::move(slots.parameters);
	result.slotNumbers = std::move(slots.numbers);
	result.unfoldedSlots = slots.unfolded;
}

std::shared_ptr<PreparedAssembly const> SolcFacts::prepareAssembly(
	solidity::frontend::InlineAssembly const& _assembly)
{
	using Info = solidity::frontend::InlineAssemblyAnnotation::ExternalIdentifierInfo;
	std::set<YulName> reserved;
	std::map<YulName, Info> externalByName;
	for (auto const& [identifier, info]: _assembly.annotation().externalReferences)
	{
		reserved.insert(identifier->name);
		externalByName.emplace(identifier->name, info);
	}
	auto result = std::make_shared<PreparedAssembly>();
	result->dialect = &_assembly.dialect();
	YulLocalNamer disambiguator(
		_assembly.dialect(), *_assembly.annotation().analysisInfo, reserved);
	result->block = disambiguator.translate(_assembly.operations().root());

	// Only external references keep their spelling (Yul declarations are renamed
	// away from it), so every such name in the copy denotes its solc declaration.
	// Re-key metadata with the COPIED identifiers, not stale pointers.
	struct Remap: ASTWalker
	{
		std::map<YulName, Info> const& byName;
		PreparedAssembly& out;
		Remap(std::map<YulName, Info> const& names, PreparedAssembly& assembly)
			: byName(names), out(assembly) {}
		void operator()(Identifier const& identifier) override
		{
			if (auto found = byName.find(identifier.name); found != byName.end())
				out.externalReferences.emplace(&identifier, found->second);
		}
	};
	Remap remap(externalByName, *result);
	static_cast<ASTWalker&>(remap)(result->block);
	analyzeYul(*result);
	return result;
}

bool SolcFacts::yulExpressionIsMovable(
	Expression const& _expression, Dialect const& _dialect)
{
	return SideEffectsCollector(_dialect, _expression).movable();
}

std::optional<std::string> SolcFacts::yulConstantValue(
	Expression const& _expression, Dialect const& _dialect,
	std::function<std::optional<std::string>(Identifier const&)> const& _value)
{
	if (auto const* literal = std::get_if<Literal>(&_expression))
		return literal->value.value().str();
	if (auto const* identifier = std::get_if<Identifier>(&_expression))
		return _value(*identifier);
	auto const* call = std::get_if<FunctionCall>(&_expression);
	auto const* evm = dynamic_cast<EVMDialect const*>(&_dialect);
	if (!call || !evm || !std::holds_alternative<BuiltinName>(call->functionName)
		|| !yulExpressionIsMovable(_expression, _dialect))
		return std::nullopt;
	// Fold the original arguments: callbacks see the block's own identifiers.
	FunctionCall constantCall = *call;
	for (size_t i = 0; i < call->arguments.size(); ++i)
	{
		auto constant = yulConstantValue(call->arguments[i], _dialect, _value);
		if (!constant) return std::nullopt;
		constantCall.arguments[i] = Literal{{}, LiteralKind::Number, LiteralValue(solidity::u256{*constant})};
	}
	Expression folded = std::move(constantCall);
	while (auto const* match = SimplificationRules::findFirstMatch(
		folded, _dialect, [](YulName) -> AssignedValue const* { return nullptr; }))
		folded = match->action().toExpression({}, *evm);
	if (auto const* literal = std::get_if<Literal>(&folded))
		return literal->value.value().str();
	return std::nullopt;
}

std::map<std::string, std::string> SolcFacts::yulConstantArguments(
	PreparedAssembly const& _assembly,
	std::map<std::string, std::string> const& _externalConstants)
{
	std::map<std::string, std::string> result;
	auto const& facts = _assembly.facts;
	if (facts.reachableFunctions.empty() || !_assembly.dialect)
		return result;
	auto const& dialect = *_assembly.dialect;
	std::map<YulName, AssignedValue> values;
	for (auto const& [name, value]: _assembly.immutableDefinitions)
		values.emplace(name, AssignedValue{value, 0});
	std::map<YulName, Expression> literals;
	auto bindConstant = [&](YulName name, std::string const& value) {
		auto [it, inserted] = literals.emplace(name,
			Literal{{}, LiteralKind::Number, LiteralValue(solidity::u256{value})});
		values[name] = AssignedValue{&it->second, 0};
	};
	for (auto const& [name, value]: _externalConstants)
		if (!facts.assignedVariables.count(name) && !value.empty()
			&& value.find_first_not_of("0123456789") == std::string::npos)
			bindConstant(YulName{name}, value);

	bool changed;
	do
	{
		changed = false;
		// A fresh immutable snapshot per iteration: the knowledge base must
		// not retain relations across newly discovered parameter constants.
		auto snapshot = values;
		KnowledgeBase knowledge(snapshot, dialect);
		// A literal, a variable solc knows the value of, or a builtin call over those (`add(p, 32)`), folded by
		// solc's simplification rules.
		auto valueOf = [&](Expression const& _argument) {
			return yulConstantValue(_argument, dialect, [&](Identifier const& _id) -> std::optional<std::string> {
				auto value = knowledge.valueIfKnownConstant(_id.name);
				return value ? std::optional(value->str()) : std::nullopt;
			});
		};
		for (auto const& [parameter, args]: _assembly.incomingArguments)
		{
			auto constant = valueOf(*args.front());
			for (auto const* arg: args)
				if (constant != valueOf(*arg)) constant.reset();
			if (constant && result.emplace(parameter.str(), *constant).second)
			{
				bindConstant(parameter, *constant);
				changed = true;
			}
		}
	} while (changed);
	return result;
}

} // namespace puyasol::builder
