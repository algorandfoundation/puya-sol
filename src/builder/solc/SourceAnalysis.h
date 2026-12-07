#pragma once

#include "builder/solc/NodeOrder.h"

#include <libyul/SideEffects.h>

#include <cstddef>
#include <cstdint>
#include <functional>
#include <initializer_list>
#include <map>
#include <memory>
#include <optional>
#include <set>
#include <string>
#include <tuple>
#include <utility>
#include <vector>

namespace solidity::frontend
{
class ASTNode;
class CompilerStack;
class ContractDefinition;
class Expression;
class FunctionCall;
class FunctionDefinition;
class FunctionType;
class IndexAccess;
class ModifierDefinition;
class VariableDeclaration;
}

namespace puyasol::builder
{

struct PreparedAssembly;
struct SourceAnalysis;
struct ProgramPlan;
class TypeMapper;
struct Intrinsic;
/// Checked decisions for one emitted program. Absence is conservative: only
/// a covered declaration with a Value decision may be promoted out of scratch.
class MemoryRepresentationPlan
{
public:
	enum class Residence { Unknown, Scratch, Value };
	Residence residence(int64_t declaration) const;
	bool usesPointer(solidity::frontend::VariableDeclaration const& declaration) const;
	/// A memory reference used in a way the analysis has no rule for, or null: a program that has one is built
	/// without memory promotion (CompilationSession::beginProgram).
	solidity::frontend::Expression const* unfollowed() const { return m_unfollowed; }
	/// A covered declaration that is held in memory, and the rules that hold it there, in words.
	struct Held
	{
		solidity::frontend::VariableDeclaration const* declaration;
		std::string rules;
	};
	std::vector<Held> const& held() const { return m_held; }
	/// How many declarations the plan covers.
	size_t covered() const { return m_declarations.size(); }

private:
	std::map<int64_t, Residence> m_declarations;
	std::vector<Held> m_held;
	solidity::frontend::Expression const* m_unfollowed = nullptr;
	friend MemoryRepresentationPlan analyzeMemoryRepresentation(ProgramPlan const&, TypeMapper&);
};

/// Whether the memory object `expression` creates has no proven place in one AVM value (4,096 bytes): an
/// allocation, a construction or an encoding without a static bound, or a copy of a storage aggregate that
/// streams. Parentheses, conversions between reference types and conditionals are looked through. One rule for
/// both sides: the analysis holds what such an object is bound to by reference, and the lowering creates the
/// object in the arena (MemoryOperand::buildMemoryReference), never as a value that is copied there.
bool mayExceedOneValue(TypeMapper& types, solidity::frontend::Expression const& expression);

/// Whether a memory object of `type` may not fit one AVM value: its encoding over 4,096 bytes, or of a size known only
/// at run time. The bound of a copy across an in-place library call, and of its results held as values.
bool memoryObjectMayExceedOneValue(TypeMapper& types, solidity::frontend::Type const* type);

/// Whether result `index` of an in-place library call comes back as the offset of an object in the caller's memory
/// (SolInternalCall::ownLibraryResults copies it there): a memory result that may not fit one AVM value and that the
/// library function holds by reference. A result the function holds as a value fits one, and its caller holds it as a
/// value too. A `calldata` result keeps its coordinates (solc types it memory at the call site).
bool libraryResultIsOffset(TypeMapper& types, solidity::frontend::FunctionCall const& call, size_t index);

/// Why a value that is about to be copied into the modelled memory fits one AVM value. spillEvmMemoryValue
/// cannot be called without one, so every site that builds a value and stores it in memory states its bound.
class OneValue
{
public:
	/// The value was built from `source`. An internal compiler error when `source` may not fit one value
	/// (mayExceedOneValue): such an object is created in the arena.
	static OneValue builtFrom(TypeMapper& types, solidity::frontend::Expression const& source);
	/// The value is a copy of storage of `type`. An internal compiler error when that copy streams
	/// (storageCopyStreams): MemoryReference::copyFromStorage copies it without a value.
	static OneValue storageCopy(TypeMapper& types, solidity::frontend::Type const* type);
	/// The value is one AVM value before the copy: a decoded ABI argument, a variable or a call's result held
	/// as a value, a bounded encoding.
	static OneValue held() { return OneValue(); }
	/// The value is the read-back of a memory object (materializeEvmMemoryValue), whose read stops the call
	/// when the object is larger than one value. Only for a copy that has no route through the arena.
	static OneValue readBack() { return OneValue(); }

private:
	OneValue() = default;
};

/// Whole-value bindings of memory aggregates, collected with the reference
/// transfer walk: representation seeds besides mutation, calls and assembly.
struct MemoryBindingFacts
{
	/// (declaration, bound fresh value): the plan keeps in the arena those that
	/// may not fit one AVM value.
	std::vector<std::pair<int64_t, solidity::frontend::Expression const*>> allocations;
	/// Aggregates with a dynamically sized child assigned after allocation.
	std::set<int64_t> grown;
	/// Aggregates assigned or deleted as a whole.
	std::set<int64_t> rebound;
	/// (declaration, call, result index): a variable bound from one result of a call that returns several.
	std::vector<std::tuple<int64_t, solidity::frontend::FunctionCall const*, size_t>> callResults;

	static bool tracks(solidity::frontend::VariableDeclaration const& declaration);
	/// Aggregate roots of a memory reference, through internal-call and
	/// struct-constructor arguments.
	static std::vector<solidity::frontend::VariableDeclaration const*> roots(
		solidity::frontend::Expression const& value);
	/// Seeds of binding one selected value (no conditional): `component` is the position of the result when the value
	/// is a call that returns several.
	void bind(int64_t destination, solidity::frontend::Expression const& value,
		std::optional<size_t> component = std::nullopt);
};

struct CallSiteFacts
{
	solidity::frontend::FunctionDefinition const* resolved = nullptr;
	std::vector<solidity::frontend::FunctionDefinition const*> targets;
	std::vector<solidity::frontend::Expression const*> arguments;
};

/// Direct effects collected once with the callable's other source facts.
struct CallableBodyFacts
{
	std::vector<solidity::frontend::FunctionCall const*> calls;
	std::vector<solidity::frontend::Expression const*> writes;
	std::set<int64_t> assemblyWrites;
	solidity::yul::SideEffects assemblyEffects;
	bool temporaryMemoryWrites = false;
	/// The public library functions the body calls: this target lowers their deployed bodies into the program
	/// (a linked library's are not among them).
	std::vector<solidity::frontend::FunctionDefinition const*> libraryCalls;
	/// The body cannot run before the application exists: it creates a contract, makes an external call, reads
	/// msg.value, msg.sender or msg.data, runs a native operation that is not pure, has assembly, or names a
	/// state variable kept in slot storage (boxes need the funded account).
	bool needsApplication = false;
	/// The libraries whose application id this body uses: those it calls under --link-library, and those `address(L)`
	/// names.
	std::set<std::string> libraryIds;
	/// Its `new C(...)` calls, each with whether a loop of the body holds it.
	std::vector<std::pair<solidity::frontend::FunctionCall const*, bool>> creations;
	/// The functions a loop of the body calls, by declaration; and whether a loop holds a call through a function
	/// pointer or a modifier's `_`, whose callee no declaration names.
	NodeSet<solidity::frontend::FunctionDefinition> loopCallees;
	bool loopRunsUnnamedCode = false;
};

/// Facts about the compiled sources: collected once (analyze, CompilationSession::begin) and not written afterwards.
/// What is decided from them for one emitted program is its ProgramPlan.
struct SourceAnalysis
{
	/// Every contract, in source-unit order.
	std::vector<solidity::frontend::ContractDefinition const*> contracts;
	/// Struct names declared more than once in the compiled sources (`L1.S` beside `C.S`): their
	/// ARC-4 structs take solc's canonical name, so ARC-56 keeps one definition each.
	std::set<std::string> repeatedStructNames;
	/// Validated libs/AVM.sol declaration id -> immutable lowering descriptor.
	std::map<int64_t, Intrinsic const*> avmIntrinsics;
	/// Libraries outside libs/AVM.sol declaring an AVM.sol intrinsic: not intrinsics.
	NodeSet<solidity::frontend::ContractDefinition> avmLibraryCopies;
	MemoryBindingFacts memoryBindings;
	/// Direct function initializers of locals that solc never marks as written
	/// and that no assembly block references. Safe specialization, not a
	/// translation-order-dependent cache of a variable's current value.
	std::map<int64_t, solidity::frontend::Expression const*> stableFunctionPointers;
	std::set<int64_t> callablesWithInlineAssembly;
	/// Legacy packed encodings/selector envelopes can advance FMP by any byte size.
	std::set<int64_t> callablesWithUnalignedAllocations;
	/// abi.encode* / concat into memory: written through the cross-page word helper.
	std::set<int64_t> callablesWithMemoryEncoding;
	std::set<int64_t> callablesObservingMemory;
	std::map<int64_t, int64_t> assemblyCallables;
	/// Callables whose own body holds a successful Yul termination (`return` or `stop`, also in a Yul function it
	/// calls) or a selfdestruct. Which callables can reach one depends on how a contract resolves its calls: that
	/// is a fact of one program (ProgramPlan::callablesReachingRawReturn).
	std::set<int64_t> callablesWithRawReturn;
	/// Callables whose own body takes the calldata frame: their Yul reads calldata or a calldata variable's pointer,
	/// or they return calldata. Which other callables take it depends on how one program resolves its calls
	/// (ProgramPlan::callablesWithCalldata).
	std::set<int64_t> callablesWithOwnCalldata;
	/// Callables whose Yul reads calldata or a calldata variable's pointer.
	std::set<int64_t> callablesWithAssemblyCalldata;
	/// Callables with a lazily observable calldata parameter or return
	/// (lazyCalldataObservable): solc checks those on access.
	std::set<int64_t> callablesWithLazyCalldata;
	/// Each call through an internal function pointer: the calling callable and the pointer's type.
	std::vector<std::pair<int64_t, solidity::frontend::FunctionType const*>> internalPointerCalls;
	std::map<int64_t, std::shared_ptr<PreparedAssembly const>> preparedAssemblies;
	/// Callables whose Yul uses storage or `.slot`. Callers need no closure:
	/// a callee is reachable wherever its caller is.
	std::set<int64_t> callablesWithStorageSlotAccess;
	/// Callables that delegate: address.delegatecall, Yul delegatecall, a call
	/// to a linked library, or a self-call (a real CALL through a copy).
	std::set<int64_t> callablesThatDelegate;
	/// Callables whose Yul uses tload/tstore.
	std::set<int64_t> callablesWithTransientAccess;
	/// Callables that call this contract (`this.f()`, `this.x()`,
	/// `address(this).call/staticcall`). Their programs are built
	/// delegatable (--self-calls or --delegatable; an error without).
	std::set<int64_t> callablesThatSelfCall;
	/// Callables taking a `this.f` value without calling it here: a self-call
	/// only in a program that calls an external function pointer.
	std::set<int64_t> callablesTakingSelfPointers;
	/// The first self-call of each callable of `callablesThatSelfCall`, and the first `this.f` value of each of
	/// `callablesTakingSelfPointers`.
	std::map<int64_t, solidity::frontend::ASTNode const*> selfCallSites, selfPointerSites;
	/// Callables making a low-level self-call with opaque data (no source-
	/// named method): an ARC4-profile copy needs EVM calldata routes for it.
	std::set<int64_t> callablesWithOpaqueSelfCall;
	/// Callables that send an inner transaction themselves (external calls,
	/// linked library calls, creations, payments, AVM intrinsics, Yul call/create builtins).
	std::set<int64_t> callablesWithInnerTransactions;
	/// Callables whose call target is chosen at runtime: internal or external
	/// function pointer calls, `super`.
	std::set<int64_t> callablesWithIndirectCalls;
	/// Callables calling an external function pointer (a self-call when it
	/// points at this contract: delegatable programs reuse copies for it).
	std::set<int64_t> callablesWithExternalPointerCalls;
	/// The authorities a CALL can use: the storage escrow (it sends inner
	/// transactions) and the family creator (it delegates further).
	struct CallNeeds { bool escrow = false; bool creator = false; };
	/// The union of what `_host`'s self-calls hand their copy (the mask each
	/// self-call site passes): its reused-copy helpers need no more.
	CallNeeds selfCallNeeds(solidity::frontend::ContractDefinition const& _host) const;
	/// What one typed self-call to `_function` hands its copy: the callee's
	/// needs, or everything through an interface `_host` does not inherit.
	CallNeeds selfCallSiteNeeds(solidity::frontend::FunctionDefinition const& _function,
		solidity::frontend::ContractDefinition const& _host) const;
	std::map<int64_t, std::set<int64_t>> reachableCallablesByContract;
	/// Contract AST id → the callables of solc's deployed call graph alone, closed as the set above is: what the
	/// contract can run once it is deployed. solc puts the internal functions the creation code could have stored
	/// as pointers into this graph. A program of runtime code is planned over this set.
	std::map<int64_t, std::set<int64_t>> deployedCallablesByContract;
	/// Contract AST id → the public library functions a DELEGATECALL of its program enters: solc's call kind at
	/// each call site (`L.f()` from outside the library) in a reachable body, a linked library's excepted. Each
	/// has a frame of its own on EVM. One the program reaches only by internal calls (a call by name inside the
	/// library) runs in its caller's frame on EVM too and is absent.
	std::map<int64_t, std::set<int64_t>> libraryFramesByContract;
	/// Cached from solc's library graphs and resolved declaration references. Complements the
	/// context-specific creation/deployed graphs, which can stop at library
	/// entrypoints. Includes modifier bodies and function-pointer references.
	std::map<int64_t, std::set<int64_t>> callableReferences;
	/// Contract AST id → callable id → the callables that call it by an internal call in that contract's code: the
	/// edges of the contract's own solc call graphs (a pointer call reaches every internal-dispatch target),
	/// without the declaration references, among them a DELEGATECALL's `L.f`. Kept per contract: the graphs resolve
	/// virtual functions, modifiers and `super` for their contract, so one call in a shared base function has
	/// another callee in another contract. A program reads its own (ProgramPlan::internalCallers).
	std::map<int64_t, std::map<int64_t, std::set<int64_t>>> internalCallersByContract;

	/// Close a seed set over the cached source-reference edges, without AST walks.
	void closeCallableReferences(std::set<int64_t>& _ids) const;
	/// Every body `_host`'s program can run: its reachable functions and the
	/// modifiers they invoke, the initializers of its public constants (their
	/// getters), then (`_creationRoot`) its bases' state-variable
	/// initializers and inheritance-specifier arguments. After a body, the
	/// initializer of each constant it names, once: the lowering puts it there.
	void forEachReachableBody(solidity::frontend::ContractDefinition const& _host,
		std::function<void(solidity::frontend::ASTNode const&, bool _creationRoot)> const& _visit) const;
	/// The same over the functions among `_callables`, with the initializers and base arguments only when
	/// `_creationCode`.
	void forEachBody(solidity::frontend::ContractDefinition const& _host, std::set<int64_t> const& _callables,
		bool _creationCode, std::function<void(solidity::frontend::ASTNode const&, bool _creationRoot)> const& _visit) const;

	/// Whether a contract's program reaches a self-call: a direct one, or a
	/// `this.f` value it can call through an external function pointer.
	bool contractSelfCalls(int64_t _contractId) const
	{
		return reachesAny(callablesThatSelfCall, _contractId)
			|| (reachesAny(callablesTakingSelfPointers, _contractId)
				&& reachesAny(callablesWithExternalPointerCalls, _contractId));
	}
	/// One place where a contract's program calls itself (`contractSelfCalls`): a direct call or, with none, a
	/// `this.f` value (`pointer`). No node when it does not.
	struct SelfCallSite { solidity::frontend::ASTNode const* node = nullptr; bool pointer = false; };
	SelfCallSite selfCallSite(int64_t _contractId) const;
	/// Whether a contract's program reaches any of `_ids`. Every contract has solc's call graphs.
	bool reachesAny(std::set<int64_t> const& _ids, int64_t _contractId) const
	{
		auto const& reachable = reachableCallablesByContract.at(_contractId);
		for (auto id: _ids)
			if (reachable.count(id)) return true;
		return false;
	}

	/// What each contract's creation runs: the callables of solc's creation graph (constructors, modifiers and
	/// their callees), each base's initializers and base arguments (callable `base->id()`), and the deployed
	/// bodies of the public library functions those call. Never closed over the deployed source references.
	std::map<int64_t, std::set<int64_t>> creationCallablesByContract;
	/// Callables reading an account's code (`x.code`, `x.codehash`, Yul `extcodesize`).
	std::set<int64_t> callablesReadingCode;
	/// Callables whose assembly reads return data (`returndatasize`, `returndatacopy`).
	std::set<int64_t> callablesReadingReturnData;
	/// Callables reading `msg.data` or `msg.sig` (EVM: empty during construction).
	std::set<int64_t> callablesReadingMessageData;
	/// Whether a contract's constructor reaches any of `_sets`.
	bool constructorReaches(int64_t _contractId, std::initializer_list<std::set<int64_t> const*> _sets) const;
	/// Whether a contract's constructor can make a self-call (a direct one or
	/// an external function pointer call).
	bool constructorSelfCalls(int64_t _contractId) const;
	/// Whether a contract's constructor can read its own code (EVM: none).
	bool constructorReadsCode(int64_t _contractId) const;
	/// Whether a contract's constructor can read msg.data/msg.sig outside
	/// its body (EVM: empty), where only the runtime flag tells.
	bool constructorReadsMessageData(int64_t _contractId) const;

	/// Whether `_contract`'s construction defers to __postInit, which runs after the application is
	/// created. An AVM policy over solc's creation graph: a constructor, a state initializer, a call
	/// or contract creation, message or native context, assembly and slot storage (boxes need the
	/// funded account) all defer. The contract builder and a parent's `new C()` ask the same question.
	bool needsPostInit(solidity::frontend::ContractDefinition const& _contract) const;
	/// The libraries whose application id a contract needs: those its callables use (CallableBodyFacts::libraryIds),
	/// and those of every contract it creates, which it hands on at their creation. Sorted by name.
	std::set<std::string> libraryIdsNeeded(solidity::frontend::ContractDefinition const& _contract) const;
	/// A `new C(...)` in a contract's program, and whether one call of the program can run it more than once: a loop
	/// holds it, or a function a loop calls, or a recursion (a loop that calls through a pointer or runs a modifier's
	/// `_` counts for every site).
	struct CreationSite
	{
		solidity::frontend::FunctionCall const* call = nullptr;
		solidity::frontend::ContractDefinition const* created = nullptr;
		bool repeated = false;
	};
	/// The `new` sites of every body a contract's program can run, in callable-id order.
	std::vector<CreationSite> creationSites(int64_t _contractId) const;
	/// The minimum balance of a contract's declared page boxes, each grown to its last declared word: what its
	/// declared variables can hold, whichever of them its code writes (microAlgos).
	uint64_t declaredStorageDeposit(solidity::frontend::ContractDefinition const& _contract) const;

	/// Function declarations indexed by globally unique solc ID.
	std::map<int64_t, solidity::frontend::FunctionDefinition const*>
		functionDeclarations;
	/// Modifier declarations indexed by globally unique solc ID.
	std::map<int64_t, solidity::frontend::ModifierDefinition const*>
		modifierDeclarations;
	/// By callable: a function, a modifier, a contract (its state-variable initializers and base arguments) or a
	/// public constant (its getter). What the walk of the bodies records by callable, here and in the
	/// `callables...` sets above, covers the initializer of each constant the callable names.
	std::map<int64_t, CallableBodyFacts> callableBodies;

	/// The libraries named by --link-library: a call to one's public function runs in the library's program.
	std::set<std::string> linkedLibraries;

	/// solc's artifact stem of a contract whose name another compiled contract shares (fully qualified name to
	/// stem: CompilerStack::filesystemFriendlyName in the artifact-stem alphabet); a unique name is its own stem.
	std::map<std::string, std::string> artifactStems;
	/// The name a contract's artifacts, deploy template and child-program box are known by.
	std::string artifactName(solidity::frontend::ContractDefinition const& _contract) const;

	static SourceAnalysis analyze(solidity::frontend::CompilerStack& _compiler, std::set<std::string> _linkedLibraries);
};

/// What one emitted program is built from: decided from the source facts and the options before anything is lowered
/// for it (CompilationSession::beginProgram), and replaced as a whole for the next program. The options themselves
/// (TargetProfile) are what was asked for, the same for every program.
struct ProgramPlan
{
	ProgramPlan() = default;
	/// What the program reaches; beginProgram decides the rest.
	/// Which of its contract's code a program holds, as solc splits creation code from runtime code: all of it
	/// (one program), the creation code (the creation program of --creation-runtime-separation: what solc's
	/// creation call graph reaches) or the runtime code (`<C>__runtime`, which delegate copies and the
	/// creation program's `__postInit` install: what solc's deployed call graph reaches).
	enum class Code { Whole, Creation, Runtime };
	/// `_storedTargets`, for runtime code: the functions the contract's other program took as pointers, which
	/// storage can hold. The program reaches them and what they call (solc's deployed graph has those of the
	/// contract's own functions, not those of a public library function lowered into the constructor).
	ProgramPlan(SourceAnalysis const& _source, solidity::frontend::ContractDefinition const& _contract,
		Code _code = Code::Whole, std::set<int64_t> const& _storedTargets = {});
	/// Every body the program can run (SourceAnalysis::forEachBody); runtime code has no creation roots.
	void forEachBody(std::function<void(solidity::frontend::ASTNode const&, bool _creationRoot)> const& _visit) const;
	/// Whether the program reaches any of `_ids`.
	bool reaches(std::set<int64_t> const& _ids) const;

	/// The source facts, and the contract whose program is being built. Asked outside a program's build, an
	/// internal error.
	SourceAnalysis const& source() const;
	solidity::frontend::ContractDefinition const& contract() const;

	/// How the program runs: set once per program, before anything else is decided for it
	/// (CompilationSession::beginProgram).
	enum class Role
	{
		/// As itself only: its context (storage, sender, value) is the transaction's.
		Deployed,
		/// As itself, and as a delegate copy made from the same full program: a delegatable contract that a
		/// compiled contract creates with `new` under --child-programs-via-box. A copy is marked when it is
		/// created and takes only delegated calls.
		PublishedFull,
		/// As a delegate copy only: the runtime-only program of a delegatable contract (EVM runtime code), what
		/// its "__cp_$delegate" box publishes. No constructor or creation path; its context is the call's envelope.
		RuntimeCopy,
		/// --creation-runtime-separation: the runtime-only program of a contract that makes no copies,
		/// what the creation program's `__postInit` call installs.
		RuntimeOnly,
		/// --creation-runtime-separation: the creation program of a contract whose construction is
		/// deferred. It answers creation and the deferred-constructor routes only, and those routes are
		/// UpdateApplication calls: the call that runs the constructor installs the contract's runtime-only program.
		Creation,
	};
	Role role = Role::Deployed;
	/// The program has no constructor or creation path.
	bool runtimeOnly() const { return role == Role::RuntimeCopy || role == Role::RuntimeOnly; }
	/// The program has no route but creation and the deferred constructor's.
	bool creationOnly() const { return role == Role::Creation; }
	/// The program can run as a delegate copy: its context (storage app, sender, value, ...) then comes from
	/// the call's envelope.
	bool runsAsCopy() const { return role == Role::PublishedFull || role == Role::RuntimeCopy; }
	/// The program is built delegatable, for either role below (the contracts it creates then decide for
	/// themselves): its context can come from a call's envelope, and its creator account is handed to it.
	bool delegatable = false;
	/// It can be the target of a delegatecall: --delegatable asked for it, or --self-calls did and the contract calls
	/// itself. It publishes its runtime program, which the copies its callers create run.
	bool published = false;
	/// It can make delegatecalls: --delegate-calls asked for it, or --self-calls did and the contract calls itself.
	bool delegateCalls = false;
	/// The delegatable program creates delegate copies, which work on its boxes: it delegates (a delegatecall, a
	/// linked library call, a self-call) or calls itself through an external function pointer. One that does not is
	/// only a delegatecall target: its copies work on their callers' boxes.
	bool createsCopies() const;
	/// --child-programs-via-box: the `new C()` sites read the child's program from this application's box. A
	/// contract another built program creates embeds its own children instead: only its creator can fill its boxes.
	bool childrenViaBox = false;
	/// The libraries whose application id this program keeps in a global (ExecutionContext::libraryIdKey): a contract
	/// another built program creates is assembled into its creator, where TMPL_LIB_<L> keeps its compile-time value,
	/// so its creator hands each id over at creation (SourceAnalysis::libraryIdsNeeded).
	std::set<std::string> libraryIdGlobals;
	/// The program also routes EVM calldata to each method: --evm-calldata-routes asked for it, or the ARC-4
	/// program runs as a copy of a contract whose call to itself carries data that names no method.
	bool evmCalldataRoutes = false;
	/// Memory promotion runs: asked for (TargetProfile::memoryPromotion), and the program uses no memory reference
	/// in a way the memory analysis has no rule for. Off, every memory object is held in memory.
	bool memoryPromotion = true;
	/// Every memory object stays in the arena outside the proofs of one body: promotion is off, or some Yul
	/// observes the memory layout, or a native scratch access or a forged pointer observes the arena.
	bool preserveMemoryObjects = true;

	/// The callables the program reaches, and the functions among them by solc id.
	std::set<int64_t> reachableCallableIds;
	std::map<int64_t, solidity::frontend::FunctionDefinition const*> functionDeclarations;
	/// Callable id → the callables of the program that call it by an internal call: the edges of the contract's
	/// own solc call graphs, and of the graphs of the libraries whose public functions the program runs in place
	/// (SourceAnalysis::internalCallersByContract). No other contract of the compile adds an edge.
	std::map<int64_t, std::set<int64_t>> internalCallers;
	/// Callable id → the callables of the program that call or name it: `internalCallers`, and the source
	/// references between two callables of the program (SourceAnalysis::callableReferences: a declaration a body
	/// names, a DELEGATECALL's `L.f`, a modifier invocation, a function taken as a pointer, what an initializer
	/// calls). No other contract of the compile adds an edge.
	std::map<int64_t, std::set<int64_t>> callers;
	/// The callables of the program that take the calldata frame: those whose own body does
	/// (SourceAnalysis::callablesWithOwnCalldata), their `callers`, and each caller of an internal function pointer
	/// with the signature of a function of the program that takes it. Under the EVM profile also the callables with
	/// lazily observable calldata (CompilationSession::beginProgram), whose callers do not take it for them.
	std::set<int64_t> callablesWithCalldata;
	/// The callables of the program that can reach a Yul `return` or `stop`, or a selfdestruct: those of
	/// SourceAnalysis::callablesWithRawReturn the program reaches, closed over `internalCallers` and over the
	/// references to free and library callables.
	std::set<int64_t> callablesReachingRawReturn;
	/// Whether a Yul `return` in `_function`'s own body can end that function's frame alone, the frame handing
	/// the returned bytes back as its results: the body holds a halt (SourceAnalysis::callablesWithRawReturn) and
	/// no internal call of the program reaches the function. The frame is then the function's own route, or a
	/// public library function's DELEGATECALL, and the function returns its memory results as values
	/// (TypeMapper::functionReturnPlan). A function an internal call reaches runs in its caller's frame, where
	/// the halt ends the whole call: it returns references like any other function, so its caller holds the
	/// object it returned.
	bool yulReturnEndsFrame(solidity::frontend::FunctionDefinition const& _function) const;
	/// Sharing fixed point over this program's reachable call graph.
	MemoryRepresentationPlan memoryRepresentation;
	/// Unnamed memory results overwritten by a sole explicit return, with no
	/// assembly memory observer in their caller/callee context.
	std::set<int64_t> elidedMemoryReturnInitializers;
	/// Parameter (or `_returns`: return) positions any signature-matching function
	/// passes as an arena pointer. The sharing analysis makes every candidate of
	/// an indirect call agree, so "any" is "all" for the dispatcher.
	std::set<size_t> pointerMemoryPositions(solidity::frontend::FunctionType const& type, bool _returns) const;
	/// The narrow value declarations (locals, parameters, results, modifier parameters) that hold the whole Yul
	/// word: each one inline assembly names, and each one a word assembly wrote reaches where solc moves it
	/// without cleaning it (analyzeAssemblyWords). A Solidity read of one cleans the word, as solc's use does.
	std::set<int64_t> assemblyWords;
	/// Of those, the parameters and results through which such a word crosses a call: they pass the word itself.
	std::set<int64_t> wordBoundaries;
	/// Parameter (or `_returns`: result) positions where a signature-matching function passes the whole word.
	std::set<size_t> pointerWordPositions(solidity::frontend::FunctionType const& type, bool _returns) const;
	/// Some Yul can learn where a memory object lies (an offset outside the
	/// literal scratch words, the free-memory pointer, msize, or a named memory
	/// aggregate): allocation must then follow solc's arithmetic exactly.
	bool yulObservesMemoryLayout = false;
	/// Some reachable raw memory write (Yul that writes outside the scratch words [0, 0x40), a native scratch
	/// store, a memory pointer assembly assigns) or temporary copy (a runtime signature's, or the source of a
	/// storage copy that goes through solc's overlap check, above the free-memory pointer), independent of
	/// whether the target retains every object in memory. Safe annotations alone do not
	/// prove future memory is pristine or that arbitrary word offsets align. The raw writers alone, by call
	/// context: memoryWritingCallables.
	bool hasRawOrTemporaryMemoryWrites = false;
	bool hasRawMemoryAccess = false;
	/// Some Yul mload/mstore takes an offset that is not a literal.
	bool hasYulDynamicMemoryWords = false;
	/// Some reachable Yul reads `msize()`: the program keeps the memory size (TypeMapper::scratchLayout).
	bool yulReadsMemorySize = false;
	/// A reachable callable of SourceAnalysis::callablesWithUnalignedAllocations, under legacy sequencing.
	bool hasUnalignedMemoryAllocations = false;
	/// A reachable callable of SourceAnalysis::callablesWithMemoryEncoding.
	bool hasMemoryEncoding = false;
	/// Connected call contexts containing a raw observer. Calls share a heap,
	/// including allocations made by a caller before/after an observed callee.
	std::set<int64_t> memoryObservingCallables;
	/// The same for a raw memory writer: no temporary copy puts a callable here.
	std::set<int64_t> memoryWritingCallables;
	/// This program's calldata coordinates are uint64 (no reachable Yul
	/// calldata access, EVM profile); otherwise 256-bit words.
	bool narrowCalldata = false;
	/// Whether a reachable function with the pointer's signature takes the calldata frame.
	bool pointerNeedsCalldata(solidity::frontend::FunctionType const& type) const;

	/// Whether the delegatable program reuses a self-call copy: it self-calls, or calls an external function
	/// pointer (may point at it).
	bool reusesCopies() const;
	/// Whether the program can touch transient storage: its contract (or a base) declares transient state, or it
	/// reaches Yul tload/tstore.
	bool usesTransient() const;

	/// Host-resolved calls and signature-compatible indirect targets. Parameter
	/// mutation, reference transfer and representation analysis share this cache.
	mutable std::map<std::pair<int64_t, int64_t>, CallSiteFacts> callSiteFacts;
	CallSiteFacts const& callSite(solidity::frontend::FunctionCall const& call,
		solidity::frontend::ContractDefinition const& host) const;
	/// Which of its contract's code the program holds.
	Code code = Code::Whole;

private:

	SourceAnalysis const* m_source = nullptr;
	solidity::frontend::ContractDefinition const* m_contract = nullptr;
};

/// Fixed point for one emitted program and its reachable function index.
MemoryRepresentationPlan analyzeMemoryRepresentation(ProgramPlan const& program, TypeMapper& types);

/// Whether `declaration` is a value whose Yul word can hold more than its type: a local, parameter or result of
/// an integer type narrower than 256 bits, bool, bytesN narrower than 32, an enum, an internal function pointer,
/// or an address under the EVM profile (an ARC-4 address is a whole 32-byte account).
bool keepsAssemblyWord(solidity::frontend::VariableDeclaration const& declaration, TypeMapper const& types);
/// ProgramPlan::assemblyWords and ProgramPlan::wordBoundaries of `program`, from the bodies it can run.
void analyzeAssemblyWords(ProgramPlan& program, TypeMapper const& types);

void closeOverEdges(std::set<int64_t>& ids, std::map<int64_t, std::set<int64_t>> const& edges);

} // namespace puyasol::builder
