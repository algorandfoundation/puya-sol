#include <memory>
#include "builder/analysis/CompilationSession.h"
#include "builder/solc/NodeOrder.h"
#include <libsolidity/ast/AST.h>
#include "builder/solc/PreparedAssembly.h"
#include "builder/calls/AsaIntrinsics.h"
#include "builder/solc/SolcTypes.h"
#include "Logger.h"
#include "builder/solc/SolcConstFold.h"
#include "builder/solc/SolcFacts.h"

#include <libsolidity/ast/ASTVisitor.h>
#include <libsolidity/ast/TypeProvider.h>
#include <libsolutil/Numeric.h>

#include <algorithm>
#include <filesystem>
#include <functional>
#include <optional>
#include <set>
#include <tuple>
#include <utility>

namespace puyasol::builder
{

void CompilationSession::begin(
	solidity::frontend::CompilerStack& _compiler,
	std::map<std::string, std::string> const& _sourceFiles,
	std::set<std::string> const& _sourceUnits,
	TargetProfile _profile)
{
	m_program = {};
	replaceProgramState();
	sourceMap.clear();
	// The units that are files: those the reader resolved to a path, and one whose name is its path.
	std::set<std::string> files;
	for (auto const& [path, sourceName]: _sourceFiles)
		files.insert(sourceName);
	for (auto const& sourceName: _compiler.sourceNames())
		sourceMap.registerCharStream(sourceName, &_compiler.charStream(sourceName),
			files.contains(sourceName) || std::filesystem::path(sourceName).is_absolute());

	m_profile = std::move(_profile);
	m_analysis = SourceAnalysis::analyze(_compiler, m_profile.linkedLibraryCalls);
	m_selection = selectPrograms(m_analysis, m_profile, _sourceUnits);
	for (auto const* library: m_analysis.avmLibraryCopies)
		Logger::instance().warning("library `" + library->name() + "` declares AVM.sol intrinsics but is not the bundled "
			"libs/AVM.sol: its functions compile as their Solidity bodies; import libs/AVM.sol",
			sourceMap.toAwstLoc(library->sourceUnitName(), library->location()));
	// Explicit LogicSig entries are native roots outside solc's EVM graphs.
	for (auto const* host: m_analysis.contracts)
		for (auto const* base: host->annotation().linearizedBaseContracts)
			for (auto const* function: base->definedFunctions())
				if (SolcFacts::marksLogicSig(*function, *host))
				{
					auto& reachable = m_analysis.reachableCallablesByContract[host->id()];
					reachable.insert(function->id());
					m_analysis.closeCallableReferences(reachable);
				}
}

namespace
{
bool isAddressType(solidity::frontend::Type const* _type)
{
	using namespace solidity::frontend;
	if (auto const* udvt = typeAs<UserDefinedValueType>(_type))
		_type = &udvt->underlyingType();
	return typeAs<AddressType>(_type) || typeAs<ContractType>(_type);
}

/// Addresses this program can store packed beside other fields in one slot, with
/// the slot's location: the host's storage and transient state variables and
/// every storage-located declaration of its reachable functions (storage
/// parameters, ERC-7201 `$` pointers), closed over mapping values, array
/// elements and struct members. In source order (by AST id), the order of the errors.
NodeMap<solidity::frontend::Declaration, char const*>
programPackedAddresses(solidity::frontend::ContractDefinition const& _contract, SourceAnalysis const& _analysis)
{
	using namespace solidity::frontend;
	NodeMap<Declaration, char const*> packed;
	std::set<Type const*> seen;
	std::function<void(Type const*)> visit = [&](Type const* _type) {
		_type = TypeProvider::withLocationIfReference(DataLocation::Storage, _type);
		if (!_type || !seen.insert(_type).second) return;
		if (auto const* mapping = typeAs<MappingType>(_type)) visit(mapping->valueType());
		else if (auto const* array = typeAs<ArrayType>(_type)) { if (!array->isByteArrayOrString()) visit(array->baseType()); }
		else if (auto const* structType = typeAs<StructType>(_type))
			for (auto const& member: structType->members(nullptr))
			{
				if (isAddressType(member.type))
					for (auto const& other: structType->members(nullptr))
						if (member.name != other.name && structType->storageOffsetsOfMember(member.name).first
							== structType->storageOffsetsOfMember(other.name).first)
							packed.emplace(member.declaration, "storage");
				visit(member.type);
			}
	};
	for (auto const location: {DataLocation::Storage, DataLocation::Transient})
	{
		auto const variables = TypeProvider::contract(_contract)->linearizedStateVariables(location);
		for (auto const& [variable, slot, offset]: variables)
		{
			if (isAddressType(variable->type()))
				for (auto const& [other, otherSlot, _]: variables)
					if (variable != other && slot == otherSlot)
						packed.emplace(variable, location == DataLocation::Storage ? "storage" : "transient");
			if (location == DataLocation::Storage) visit(variable->type());
		}
	}
	struct StorageDeclarations: ASTConstVisitor
	{
		std::function<void(Type const*)> const& onType;
		explicit StorageDeclarations(std::function<void(Type const*)> const& _onType): onType(_onType) {}
		bool visit(VariableDeclaration const& _declaration) override
		{
			if (_declaration.type() && _declaration.type()->dataStoredIn(DataLocation::Storage))
				onType(_declaration.type());
			return true;
		}
	} declarations(visit);
	_analysis.forEachReachableBody(_contract, [&](ASTNode const& _body, bool) { _body.accept(declarations); });
	return packed;
}

/// No path reaches the end of `_statement`: each ends in `return <value>` or a
/// revert. Loops, try, assembly and require/assert conservatively fall through.
bool alwaysReturnsValue(solidity::frontend::Statement const& _statement)
{
	using namespace solidity::frontend;
	if (auto const* statement = dynamic_cast<Return const*>(&_statement)) return statement->expression() != nullptr;
	if (dynamic_cast<RevertStatement const*>(&_statement)) return true;
	if (auto const* block = dynamic_cast<Block const*>(&_statement))
		return !block->statements().empty() && alwaysReturnsValue(*block->statements().back());
	if (auto const* branch = dynamic_cast<IfStatement const*>(&_statement))
		return branch->falseStatement() && alwaysReturnsValue(branch->trueStatement())
			&& alwaysReturnsValue(*branch->falseStatement());
	if (auto const* statement = dynamic_cast<ExpressionStatement const*>(&_statement))
		if (auto const* call = SolcFacts::expressionAs<FunctionCall>(&statement->expression()))
			if (auto const* type = typeAs<FunctionType>(call->expression().annotation().type))
				return type->kind() == FunctionType::Kind::Revert;
	return false;
}

/// The slots solc's layout gives `contract`'s state variables, [first, end): the same numbers under either
/// --storage-hash. Any other number may be a slot solc derives with keccak256 (`sload(keccak256(0))` written as its
/// value), which sha256 moves.
std::pair<solidity::bigint, solidity::bigint> declaredSlots(solidity::frontend::ContractDefinition const& contract)
{
	using namespace solidity::frontend;
	std::optional<solidity::bigint> first;
	solidity::bigint end = 0;
	for (auto const& variable: TypeProvider::contract(contract)->linearizedStateVariables(DataLocation::Storage))
	{
		auto const* declaration = std::get<0>(variable);
		if (!declaration || !declaration->type()) continue;
		solidity::bigint const slot(std::get<1>(variable));
		solidity::bigint const span(declaration->type()->storageSize());
		first = first ? std::min(*first, slot) : slot;
		end = std::max(end, solidity::bigint(slot + std::max(span, solidity::bigint(1))));
	}
	return {first.value_or(0), end};
}

/// True when every reachable call passes a constant to the value parameters
/// that assembly uses as slots, and each is a number `declared` accepts; false
/// when some call passes another value or cannot be seen.
bool slotParametersAreConstant(
	solidity::frontend::ContractDefinition const& contract, ProgramPlan const& program,
	std::set<int64_t> const& parameters, std::function<bool(solidity::bigint const&)> const& declared)
{
	using namespace solidity::frontend;
	// Each parameter's function and position; a public function has callers
	// this program cannot see, a virtual one overrides it may not resolve to.
	NodeMap<FunctionDefinition, std::set<size_t>> owners;
	size_t found = 0;
	for (auto const& [_, function]: program.functionDeclarations)
		if (function)
			for (size_t i = 0; i < function->parameters().size(); ++i)
				if (parameters.contains(function->parameters()[i]->id()))
				{
					if (function->visibility() >= Visibility::Public || function->virtualSemantics()) return false;
					owners[function].insert(i);
					++found;
				}
	if (found != parameters.size()) return false;
	struct Calls: ASTConstVisitor
	{
		ContractDefinition const& host;
		NodeMap<FunctionDefinition, std::set<size_t>> const& owners;
		std::set<int64_t> const& parameters;
		std::function<bool(solidity::bigint const&)> const& declared;
		bool ok = true;
		/// Walking an initializer or base argument: its calls run at creation.
		bool creationRoot = false;
		Calls(ContractDefinition const& _host, decltype(owners) _owners, std::set<int64_t> const& _parameters,
			std::function<bool(solidity::bigint const&)> const& _declared):
			host(_host), owners(_owners), parameters(_parameters), declared(_declared) {}
		/// A reference to an owner, or to a declaration it overrides.
		bool namesOwner(Declaration const* _declaration) const
		{
			auto const* function = dynamic_cast<FunctionDefinition const*>(_declaration);
			if (!function) return false;
			if (owners.contains(function)) return true;
			// Owners are internal or private, and so is every override of an internal function.
			if (function->visibility() >= Visibility::Public) return false;
			return function->virtualSemantics() && owners.contains(SolcFacts::resolveVirtualIn(*function, host));
		}
		bool visit(FunctionCall const& _call) override
		{
			auto const* function = SolcFacts::resolveInternalCall(_call, &host);
			auto owner = function ? owners.find(function) : owners.end();
			if (owner == owners.end()) return true;
			if (creationRoot) { ok = false; return true; }
			auto const arguments = SolcFacts::callArguments(_call);
			for (auto index: owner->second)
			{
				auto const* argument = index < arguments.size() ? arguments[index] : nullptr;
				ok &= argument && argument->annotation().isPure.set() && *argument->annotation().isPure;
				if (ok)
				{
					auto const value = SolcConstFold::integerValue(*argument);
					ok = value && declared(*value);
				}
			}
			return true;
		}
		bool visit(Identifier const& _id) override
		{
			// A function value (pointer) has call sites this scan cannot see.
			if (namesOwner(_id.annotation().referencedDeclaration) && !calleePosition.contains(&_id))
				ok = false;
			// A slot parameter the body writes is not the value its callers pass.
			if (_id.annotation().willBeWrittenTo && _id.annotation().referencedDeclaration
				&& parameters.contains(_id.annotation().referencedDeclaration->id()))
				ok = false;
			return true;
		}
		bool visit(MemberAccess const& _member) override
		{
			if (namesOwner(_member.annotation().referencedDeclaration) && !calleePosition.contains(&_member))
				ok = false;
			return true;
		}
		NodeSet<Expression> calleePosition;
		void collectCallees(ASTNode const& _node)
		{
			struct Callees: ASTConstVisitor
			{
				NodeSet<Expression>& out;
				explicit Callees(NodeSet<Expression>& _out): out(_out) {}
				bool visit(FunctionCall const& _call) override { out.insert(&_call.expression()); return true; }
			} callees(calleePosition);
			_node.accept(callees);
		}
	} calls(contract, owners, parameters, declared);
	program.forEachBody([&](ASTNode const& _body, bool _creationRoot) {
		calls.creationRoot = _creationRoot;
		calls.collectCallees(_body);
		_body.accept(calls);
	});
	return calls.ok;
}

} // namespace

void CompilationSession::replaceProgramState()
{
	awst::NameGen::resetAll();
	artifacts.clear();
	functionPointers.reset();
	// Emitted roots keep the arena of their types alive.
	std::destroy_at(&typeMapper);
	std::construct_at(&typeMapper, m_analysis, m_program, m_profile, sourceMap, artifacts);
}

void CompilationSession::planProgram(solidity::frontend::ContractDefinition const& contract, bool _runtimeProgram)
{
	auto const roles = delegateRoles(m_analysis, m_profile, contract);
	bool const published = roles.published;
	bool const delegateCalls = roles.delegateCalls;
	bool const delegatable = roles.delegatable();
	// The role, before anything is decided for the program. A delegatable contract's copies run its runtime-only
	// program, which its delegate box holds. The exception is a contract created with `new` by a creator that
	// reads its children from boxes (--child-programs-via-box, childrenViaBox): the one program that creator
	// publishes is the full one, which its copies run.
	auto const createdBy = [&](solidity::frontend::ContractDefinition const& _created) {
		return std::ranges::any_of(m_selection.programs, [&](auto const* _other) {
			return _other->annotation().contractDependencies.count(&_created) > 0;
		});
	};
	bool const createdByNew = createdBy(contract);
	bool const publishesFull = m_profile.childProgramsViaBox
		&& std::ranges::any_of(m_selection.programs, [&](auto const* _other) {
			return _other->annotation().contractDependencies.count(&contract) > 0 && !createdBy(*_other);
		});
	// --creation-runtime-separation: a contract that is deployed by hand and defers its constructor. A creator's
	// `new C()` would have to install the runtime program itself, and a delegatable contract publishes programs of
	// its own.
	bool const separated = m_profile.creationRuntimeSeparation && !delegatable
		&& !m_profile.childProgramsViaBox && !createdByNew && !contract.isLibrary()
		&& !SolcFacts::logicSigMarker(contract) && m_analysis.needsPostInit(contract);
	using Role = ProgramPlan::Role;
	Role const role = _runtimeProgram ? (published ? Role::RuntimeCopy : Role::RuntimeOnly)
		: published && publishesFull ? Role::PublishedFull
		: separated ? Role::Creation : Role::Deployed;
	// The program holds the code solc would put in its object: all of it, the creation code or the runtime code.
	// Storage can hold the id of any function the contract's other program, built just before, took as a
	// pointer: runtime code reaches each of them.
	using Code = ProgramPlan::Code;
	std::set<int64_t> storedTargets;
	if (_runtimeProgram)
		for (auto const& [id, _]: functionPointers.builtTargets) storedTargets.insert(id);
	m_program = ProgramPlan(m_analysis, contract,
		_runtimeProgram ? Code::Runtime : role == Role::Creation ? Code::Creation : Code::Whole, storedTargets);
	m_program.role = role;
	m_program.delegatable = delegatable;
	m_program.published = published;
	m_program.delegateCalls = delegateCalls;
	m_program.childrenViaBox = m_profile.childProgramsViaBox && !createdByNew;
	if (createdByNew) m_program.libraryIdGlobals = m_analysis.libraryIdsNeeded(contract);
	// Data the contract built for a call to itself reaches its copy as EVM calldata, which an ARC-4 program takes
	// only through the EVM routes. Decided with the role, before the memory analysis: with those routes two
	// arguments can share one tail of the calldata.
	m_program.evmCalldataRoutes = m_profile.evmCalldataRoutes || (m_program.runsAsCopy()
		&& m_profile.contractAbi == ContractAbi::Arc4
		&& m_analysis.reachesAny(m_analysis.callablesWithOpaqueSelfCall, contract.id()));
	m_program.memoryPromotion = m_profile.memoryPromotion;
	// solc checks calldata elements and tails on access: in the EVM profile these callables take the calldata
	// frame, not decoded values. Their callers do not take the frame for them.
	if (m_profile.contractAbi == ContractAbi::Evm)
		for (auto id: m_analysis.callablesWithLazyCalldata)
			if (m_program.reachableCallableIds.contains(id)) m_program.callablesWithCalldata.insert(id);
}

bool CompilationSession::collectCallableFacts()
{
	// Every walked callable has a body entry (the per-callable fact sets are
	// filled alongside it); an intrinsic is walked too, though its Solidity
	// body is a stub that never runs.
	for (auto const& [callable, body]: m_analysis.callableBodies)
	{
		if (!programReaches(callable)) continue;
		if (m_analysis.callablesObservingMemory.contains(callable))
		{
			m_program.yulObservesMemoryLayout = true;
			m_program.memoryObservingCallables.insert(callable);
		}
		m_program.hasRawOrTemporaryMemoryWrites |= body.temporaryMemoryWrites;
		m_program.hasUnalignedMemoryAllocations |= !m_profile.viaIRSequencing
			&& m_analysis.callablesWithUnalignedAllocations.contains(callable);
		m_program.hasMemoryEncoding |= m_analysis.callablesWithMemoryEncoding.contains(callable);
	}
	// A native scratch access or a forged memory pointer observes the arena
	// whatever a Yul block proves.
	bool rawObserver = false;
	for (auto const& [callable, intrinsic]: m_analysis.avmIntrinsics)
		if (programReaches(callable))
		{
			m_program.hasRawMemoryAccess |= AsaIntrinsics::accessesScratch(*intrinsic);
			rawObserver |= AsaIntrinsics::accessesScratch(*intrinsic);
			if (AsaIntrinsics::accessesScratch(*intrinsic))
				m_program.memoryObservingCallables.insert(callable);
			m_program.hasRawOrTemporaryMemoryWrites |= AsaIntrinsics::writesScratch(*intrinsic);
			if (AsaIntrinsics::writesScratch(*intrinsic))
				m_program.memoryWritingCallables.insert(callable);
		}
	m_program.narrowCalldata = m_profile.contractAbi == ContractAbi::Evm
		&& std::none_of(m_analysis.callablesWithAssemblyCalldata.begin(), m_analysis.callablesWithAssemblyCalldata.end(),
			[&](int64_t _callable) { return programReaches(_callable); });
	return rawObserver;
}

void CompilationSession::reportPackedAddresses(solidity::frontend::ContractDefinition const& contract)
{
	// A 160-bit address fits a packed 20-byte field; a 32-byte account does not.
	if (m_profile.addressWidth() == AddressWidth::Account)
		for (auto const& [declaration, location]: programPackedAddresses(contract, m_analysis))
			Logger::instance().error("`" + declaration->name() + "`: an address packed beside other fields in one "
				+ std::string(location) + " slot has no 20-byte form under the ARC-4 profile (an address is a 32-byte "
				"account); give it a slot of its own or compile with --contract-abi evm", sourceMap.toAwstLoc(declaration->location().sourceName ? *declaration->location().sourceName : std::string(), declaration->location()));
}

void CompilationSession::collectAssemblyFacts(solidity::frontend::ContractDefinition const& contract, bool& rawObserver)
{
	// --storage-hash sha256 changes only the derived slots: a slot number assembly names is solc's only when a
	// declared state variable is at it.
	auto const slots = declaredSlots(contract);
	std::function<bool(solidity::bigint const&)> const declared = [&slots](solidity::bigint const& slot) {
		return slot >= slots.first && slot < slots.second;
	};
	std::vector<std::shared_ptr<PreparedAssembly const>> assemblies;
	for (auto const& [assemblyId, prepared]: m_analysis.preparedAssemblies)
		if (programReaches(m_analysis.assemblyCallables.at(assemblyId)))
		{
			assemblies.push_back(prepared);
			if (m_profile.storageHashSha256 && prepared->facts.rawStorageSlots)
				Logger::instance().error(contract.name() + ": --storage-hash sha256 cannot be used here: assembly "
					"addresses a computed storage slot, which assumes keccak256-derived slots");
			if (m_profile.storageHashSha256 && (prepared->facts.unfoldedSlots
				|| std::any_of(prepared->facts.slotNumbers.begin(), prepared->facts.slotNumbers.end(),
					[&](solidity::u256 const& slot) { return !declared(solidity::bigint(slot)); })))
				Logger::instance().error(contract.name() + ": --storage-hash sha256 cannot be used here: assembly "
					"addresses a storage slot that no state variable is declared at, which may be a keccak256-derived "
					"slot");
			if (prepared->facts.usesMSize)
				m_program.yulReadsMemorySize = true;
			auto const memory = prepared->facts.rootEffects.memory;
			// Writes inside the scratch words [0, 0x40) reach neither the
			// free-memory pointer nor any object.
			m_program.hasRawOrTemporaryMemoryWrites |= prepared->facts.writesOutsideScratch;
			m_program.hasYulDynamicMemoryWords |= prepared->facts.dynamicMemoryWords;
			if (prepared->facts.writesOutsideScratch)
				m_program.memoryWritingCallables.insert(m_analysis.assemblyCallables.at(assemblyId));
			m_program.hasRawMemoryAccess |= memory != solidity::yul::SideEffects::None;
			for (auto const& [identifier, reference]: prepared->externalReferences)
				if (auto const* declaration = dynamic_cast<solidity::frontend::VariableDeclaration const*>(reference.declaration);
					declaration && !declaration->type()->isValueType()
					&& declaration->type()->dataStoredIn(solidity::frontend::DataLocation::Memory)
					&& prepared->facts.assignedVariables.contains(identifier->name.str()))
				{
					// A forged pointer lets subsequent typed writes reach outside
					// allocations even if the assembly itself only assigns a name.
					m_program.hasRawOrTemporaryMemoryWrites = m_program.hasRawMemoryAccess = true;
					rawObserver = true;
					m_program.memoryObservingCallables.insert(m_analysis.assemblyCallables.at(assemblyId));
					m_program.memoryWritingCallables.insert(m_analysis.assemblyCallables.at(assemblyId));
				}
		}
	// --storage-hash sha256 translates the slot derivation, so assembly that computes slots (a non-constant slot
	// argument, keccak-derived slots) keeps keccak: the program is refused under sha256. Slot parameters are fixed
	// when every reachable call passes a constant.
	if (m_profile.storageHashSha256)
	{
		std::set<int64_t> slotParameters;
		for (auto const& prepared: assemblies)
			slotParameters.insert(prepared->facts.slotParameters.begin(), prepared->facts.slotParameters.end());
		if (!slotParameters.empty() && !slotParametersAreConstant(contract, m_program, slotParameters, declared))
			Logger::instance().error(contract.name() + ": --storage-hash sha256 cannot be used here: assembly "
				"addresses a storage slot passed as an argument that is not a state variable's slot");
	}
}

void CompilationSession::closeMemoryEffects(
	solidity::frontend::ContractDefinition const& contract, bool _runtimeProgram)
{
	// Close in both directions: an observer can inspect its callers' objects,
	// and callers can inspect allocations left behind by any of their callees.
	// What creation runs also shares one heap. A base's initializers (callable `base->id()`) are in it
	// through what they call.
	auto contexts = m_program.callers;
	auto creation = _runtimeProgram ? std::set<int64_t>{} : m_analysis.creationCallablesByContract.at(contract.id());
	for (auto const* base: contract.annotation().linearizedBaseContracts) creation.erase(base->id());
	for (auto callable: creation) contexts[callable].insert(*creation.begin());
	auto callers = contexts;
	for (auto const& [callee, parents]: callers)
		for (auto caller: parents) contexts[caller].insert(callee);
	for (auto* effects: {&m_program.memoryObservingCallables, &m_program.memoryWritingCallables})
		closeOverEdges(*effects, contexts);
	auto observers = m_analysis.callablesWithInlineAssembly;
	std::erase_if(observers, [&](auto id) { return !programReaches(id); });
	closeOverEdges(observers, contexts);
	for (auto const& [id, function]: m_program.functionDeclarations)
	{
		if (!function->isImplemented() || !function->modifiers().empty()
			|| observers.contains(id) || !alwaysReturnsValue(function->body())) continue;
		for (auto const& result: function->returnParameters())
			if (result->name().empty() && result->referenceLocation() == solidity::frontend::VariableDeclaration::Location::Memory)
				m_program.elidedMemoryReturnInitializers.insert(result->id());
	}
}

void CompilationSession::planMemoryRepresentation(solidity::frontend::ContractDefinition const& contract)
{
	m_program.memoryRepresentation = analyzeMemoryRepresentation(m_program, typeMapper);
	// A memory reference used in a way the analysis has no rule for: nothing says what else can reach its object,
	// so the program is built without memory promotion, every object in memory.
	if (auto const* reference = m_program.memoryRepresentation.unfollowed(); reference && m_program.memoryPromotion)
	{
		auto const& location = reference->location();
		Logger::instance().warning(contract.name() + ": memory promotion is off for this program: the memory "
			"analysis does not follow this reference",
			sourceMap.toAwstLoc(location.sourceName ? *location.sourceName : std::string(), location));
		m_program.memoryPromotion = false;
		m_program.preserveMemoryObjects = true;
		m_program.memoryRepresentation = analyzeMemoryRepresentation(m_program, typeMapper);
	}
	// At the debug level: how many memory variables the program has, and why each one held in memory is there.
	auto const& plan = m_program.memoryRepresentation;
	Logger::instance().debug(contract.name() + ": " + std::to_string(plan.covered()) + " memory variables, "
		+ std::to_string(plan.held().size()) + " held in memory");
	for (auto const& held: plan.held())
	{
		auto const& location = held.declaration->location();
		auto const& name = held.declaration->name();
		Logger::instance().debug((name.empty() ? std::string("a parameter or result without a name") : "`" + name + "`")
			+ " is held in memory: " + held.rules,
			sourceMap.toAwstLoc(location.sourceName ? *location.sourceName : std::string(), location));
	}
}

void CompilationSession::beginProgram(solidity::frontend::ContractDefinition const& contract, bool _runtimeProgram)
{
	planProgram(contract, _runtimeProgram);
	replaceProgramState();
	// Function pointers in storage hold the deployed program's ids, including targets only its constructor
	// references: the runtime-only program starts from the ids its full program was built with.
	if (_runtimeProgram) functionPointers.startFromBuilt();
	// Helpers and types share the geometry and effects of this emitted program.
	bool rawObserver = collectCallableFacts();
	reportPackedAddresses(contract);
	collectAssemblyFacts(contract, rawObserver);
	// A raw observer can reach unnamed objects across call frames. Keep every
	// object in that case; otherwise size and alias proofs may promote values.
	m_program.preserveMemoryObjects = !m_program.memoryPromotion || m_program.yulObservesMemoryLayout || rawObserver;
	closeMemoryEffects(contract, _runtimeProgram);
	analyzeAssemblyWords(m_program, typeMapper);
	planMemoryRepresentation(contract);
}

} // namespace puyasol::builder
