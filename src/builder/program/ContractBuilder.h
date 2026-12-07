#pragma once

#include <functional>

#include "awst/Node.h"
#include "builder/context/ContractContext.h"
#include "builder/solc/NodeOrder.h"
#include "builder/context/TranslationContext.h"
#include "builder/ast/SolStatement.h"
#include "builder/storage/StorageMapper.h"
#include "builder/storage/StorageLayout.h"
#include "builder/storage/TransientStorage.h"
#include "builder/types/TypeMapper.h"

#include <libsolidity/ast/ASTForward.h>
#include "builder/solc/SolcFwd.h"

#include <cstdint>
#include <map>
#include <memory>
#include <optional>
#include <set>
#include <string>
#include <unordered_set>
#include <vector>

namespace puyasol::builder
{

/// Set of function names that have overloads (multiple definitions with same name).
using OverloadedNamesSet = std::unordered_set<std::string>;

/// Translate a Solidity Block in the given function context.
///
/// If `placeholder` is set, each `_` (PlaceholderStatement) invokes it to
/// construct a fresh replacement block. Used by modifier-chain translation.
std::shared_ptr<awst::Block> buildBlock(
	FunctionContext& ctx,
	solidity::frontend::Block const& block,
	PlaceholderFactory placeholder = {});

/// Bind calldata return `_name`'s coordinate locals (offset, length when
/// `_withLength`, bytes) from the matching items of the reference tuple `_value`.
void appendCalldataReturnBindings(
	std::vector<std::shared_ptr<awst::Statement>>& _out,
	std::string const& _name,
	std::shared_ptr<awst::Expression> const& _value,
	bool _narrow,
	bool _withLength,
	awst::SourceLocation const& _loc);

/// The variable the links of modifier chain `_chain` thread unnamed result `_index` in.
std::string threadedResultName(int _chain, size_t _index);

/// Recipe for one ABI-to-native parameter assignment. The method's entry
/// materializes the statements from it once (makeParamDecodeStatements);
/// modifier chain links take the decoded values.
struct ParamDecode: CallParameterPlan
{
	awst::SourceLocation loc;
};

/// Rename each remapped argument of `method` to its wire name and type; the
/// decode statements (ContractBuilder::makeParamDecodeStatements) bind the
/// native names from them.
void applyParamDecodeNames(std::vector<ParamDecode> const& paramDecodes, awst::ContractMethod& method);

/// A NatSpec comment as the app spec's documentation, from the tags solc parsed (untagged text is @notice; an
/// override without a comment has its base's tags, DocStringAnalyser): the `described` tags, in order, make the
/// description, `@param` each argument's and `@return` the result's; `@custom` tags stay out. A tag that is not
/// UTF-8 is an error at `location` and is left out.
awst::MethodDocumentation natspecDocumentation(solidity::frontend::StructurallyDocumentedAnnotation const& annotation,
	std::vector<std::string> const& described, awst::SourceLocation const& location);

/// Whether an invocation names a modifier (not a base constructor).
bool hasModifierDefinition(solidity::frontend::FunctionDefinition const& function);
/// Constructor bodies are spliced into one program. One under a modifier is a link of its chain, and a `return`
/// in a spliced body would end the whole constructor sequence: both get a subroutine of their own.
bool constructorBodyIsSubroutine(solidity::frontend::FunctionDefinition const& constructor);

/// The parameters the body assigns: a value written, or a memory, calldata or
/// storage reference re-pointed. With `includeAssembly`, a Yul assignment to a
/// parameter (`a := b`, `x.offset := o`) counts too.
NodeSet<solidity::frontend::VariableDeclaration> assignedParameters(
	solidity::frontend::FunctionDefinition const& function, bool includeAssembly = true);

/// How the frame of a callable holds one of its parameters: the frame arguments its callers pass for it. Every
/// rule that has to know asks this one list: the body's locals for re-pointed parameters (buildCallableBody) and
/// the parameters a legacy modifier chain hands from one run of the body to the next (buildModifierChain).
struct ParameterHolding
{
	/// One frame argument, and the value the body leaves for it.
	struct Argument
	{
		std::string name;
		awst::WType const* type;
		/// `bodyName`: the variable the body reads the parameter under.
		std::function<std::shared_ptr<awst::Expression>(std::string const& bodyName, awst::SourceLocation const&)> current;
	};
	/// - a calldata parameter of a calldata frame: its coordinates (offset, length when it has one, data);
	/// - a parameter decoded at an ABI entry: the still-encoded wire argument;
	/// - a memory parameter held by pointer: its offset;
	/// - otherwise the argument that is the parameter's value.
	std::vector<Argument> arguments;
	/// The variable the body reads the parameter under.
	std::string bodyName;
	/// The parameter's type when the body holds it as one value that Puya treats as mutable (an ARC4 array or
	/// struct); null for coordinates, an offset and an immutable value.
	awst::WType const* mutableValue = nullptr;
	/// A calldata coordinate that the frame sets itself: its callers cannot pass it.
	std::string unpassed;
};
ParameterHolding parameterHolding(FunctionContext const& context,
	solidity::frontend::VariableDeclaration const& parameter,
	std::vector<awst::SubroutineArgument> const& frameArguments,
	std::vector<ParamDecode> const& decodes, awst::SourceLocation const& loc);

/// The body of a callable whose frame is a subroutine: a function's, a free or library function's, and a
/// constructor's when it is one (constructorBodyIsSubroutine).
/// Puya makes a parameter held as one mutable value (ParameterHolding::mutableValue) an implicit return of every
/// subroutine and returns the live parameter: a body that re-points it (`a = new uint256[](7)`, `a = b`) would
/// hand the new reference back to the caller. Such a body reads the parameter through a local of its own,
/// `name~<declId>` like any user local (the parameter's own declaration id, which no local has), set from the
/// argument at the start of the body. Only a Solidity assignment writes the parameter's value; Yul assigns
/// coordinates (`x.offset :=`, `s := s2` on a calldata struct).
/// The locals are the body's: what runs outside it (a modifier's arguments) reads the parameters themselves.
struct CallableBody
{
	std::shared_ptr<awst::Block> body;
	/// The local each re-pointed parameter is read through.
	NodeMap<solidity::frontend::VariableDeclaration, std::string> shadows;
};
CallableBody buildCallableBody(FunctionContext& context,
	solidity::frontend::FunctionDefinition const& function,
	std::vector<awst::SubroutineArgument> const& frameArguments, std::vector<ParamDecode> const& decodes = {});

/// Prepend ensure_budget for the `--ensure-budget` entry of an overload: exact signature, then bare name.
void prependEnsureBudget(awst::Block& body, std::map<std::string, uint64_t> const& ensureBudget,
	std::string const& name, std::vector<solidity::frontend::Type const*> const& parameterTypes, awst::SourceLocation const& loc);

/// Builds an AWST Contract from a Solidity ContractDefinition (approval/clear programs,
/// ARC4 methods, modifier lowering, super-call resolution, __postInit generation).
class ContractBuilder
{
public:
	ContractBuilder(
		TypeMapper& _typeMapper,
		StorageMapper& _storageMapper,
		FunctionPointerRegistry& _functionPointers,
		std::string const& _sourceFile,
		std::map<std::string, uint64_t> const& _ensureBudget = {},
		std::vector<solidity::frontend::FunctionDefinition const*> const& _hostBoundFunctions = {}
	);

	/// The contract compiles to a LogicSig, which has no application to pay.
	void setLogicSig(bool _logicSig) { m_logicSig = _logicSig; }

	/// Build AWST from a full contract definition.
	std::shared_ptr<awst::Contract> build(
		solidity::frontend::ContractDefinition const& _contract,
		StorageLayout const& _layout,
		bool _emitEvmStorageRuntime
	);

	/// Take the root subroutines build() generated: the storage runtime and the subroutines of Yul functions.
	std::vector<std::shared_ptr<awst::Subroutine>> takeDispatchSubroutines()
	{
		return std::move(m_dispatchSubroutines);
	}

private:
	std::vector<std::shared_ptr<awst::Subroutine>> m_dispatchSubroutines;
	TypeMapper& m_typeMapper;
	StorageMapper& m_storageMapper;
	FunctionPointerRegistry& m_functionPointers;
	std::string m_sourceFile;
	/// The emitted contract's name, fixed by build() for the whole contract.
	std::string m_contractName;
	/// solc source-unit-qualified declaration identity, independent of display paths.
	std::string m_contractId;
public:
	/// `--ensure-budget` key selecting one overload: name(canonical parameter types).
	static std::string budgetSignature(std::string const& _name,
		std::vector<solidity::frontend::Type const*> const& _parameterTypes);
	/// A function's `--ensure-budget` name: its own, or `fallback` and `receive` for those two (solc names them "").
	static std::string budgetName(solidity::frontend::FunctionDefinition const& _function);
private:
	std::map<std::string, uint64_t> m_ensureBudget;
	/// The free and library functions built as methods of the contract.
	std::vector<solidity::frontend::FunctionDefinition const*> m_hostBoundFunctions;
	bool m_logicSig = false;
	/// ARC-4 profile: one non-payable guard before the router replaces the
	/// per-method ones (hoistableNonPayable).
	bool m_hoistNonPayable = false;
	/// The current contract defers its constructor (SourceAnalysis::needsPostInit, once).
	bool m_needsPostInit = false;

	std::unique_ptr<ContractContext> m_exprBuilder;

	/// Per-contract translation context; constructed in build() once m_exprBuilder exists.
	std::optional<TranslationContext> m_tr;

	/// The sole owner of per-function translation and lexical function state.
	std::optional<FunctionContext> m_functionCtx;

	/// Start a fresh function frame, retaining the contract's declaration bindings.
	void setFunctionContext(
		std::vector<std::pair<std::string, awst::WType const*>> const& _params,
		awst::WType const* _returnType);


	/// Native ARC4 non-payable body guard; EVM entries are checked by their router.
	bool hoistableNonPayable(solidity::frontend::ContractDefinition const& _contract) const;
	/// `_routed`: the method has no ARC4 config but the approval program's own
	/// routes call it (a fallback), so it is externally reachable all the same.
	void prependNonPayableCheck(awst::ContractMethod& _method, bool _routed = false);
	OverloadedNamesSet m_overloadedNames;

	/// Transient storage manager (word boxes, cleared at call exit)
	TransientStorage m_transientStorage;

	awst::SourceLocation makeLoc(solidity::langutil::SourceLocation const& _solLoc);

	/// Build the approval program for the contract.
	awst::ContractMethod buildApprovalProgram(
		solidity::frontend::ContractDefinition const& _contract
	);

	/// Build a contract method from a function definition.
	/// _asInternalCopy: build as a plain INTERNAL subroutine even for a
	/// public/external _func — no ARC4 config, and therefore no ABI entry
	/// checks, no not-payable group assert, no ARC4 param remap/decodes, no
	/// wire-return encoding, no opup budget. Used for super/Base.f() impl
	/// copies: they are direct callsub targets, and baking in the callee's
	/// entry semantics would make a payable caller inherit the base's
	/// not-payable assert (false revert when grouped with a payment).
	awst::ContractMethod buildFunction(
		solidity::frontend::FunctionDefinition const& _func,
		std::string const& _nameOverride = "",
		bool _asInternalCopy = false
	);

	// ── buildFunction phases (ContractBuilder_Function.cpp) ──────────────────────
	void buildMethodSignature(
		awst::ContractMethod& method,
		solidity::frontend::FunctionDefinition const& _func,
		std::string const& _nameOverride);
	/// Wraps `method` in a router-only `__puyasol_abi_entry_<id>` when its arguments need checks.
	void prependAbiEntryChecks(
		awst::ContractMethod& method,
		solidity::frontend::FunctionDefinition const& _func);
	void maybePrependNonPayable(
		awst::ContractMethod& method,
		solidity::frontend::FunctionDefinition const& _func);
	void finishAbiEntry(
		awst::ContractMethod& method,
		solidity::frontend::FunctionDefinition const& _func,
		bool _ensureBudget);
	void buildForwardingEntry(
		awst::ContractMethod& method,
		solidity::frontend::FunctionDefinition const& _func,
		std::vector<ParamDecode> const& paramDecodes,
		bool funcHasInlineAssembly,
		bool arc4Returns);

	/// Build an ARC4 method config for a public/external function.
	std::optional<awst::ARC4MethodConfig> buildARC4Config(
		solidity::frontend::FunctionDefinition const& _func,
		awst::SourceLocation const& _loc
	);

	/// Lower a constructor's modifiers through the same subroutine chain used
	/// by regular functions, replacing `body` with a call to the outer chain.
	/// `_frameArguments`: constructorFrameArguments; `_shadows`: CallableBody::shadows.
	void buildConstructorModifierChain(
		solidity::frontend::FunctionDefinition const& _func,
		std::shared_ptr<awst::Block>& _body,
		std::vector<awst::SubroutineArgument> const& _frameArguments,
		NodeMap<solidity::frontend::VariableDeclaration, std::string> const& _shadows
	);
	/// The arguments of a constructor body that is a subroutine: each named parameter's value, or its offset
	/// when the parameter is held by pointer (spillPointerConstructorParameters).
	std::vector<awst::SubroutineArgument> constructorFrameArguments(
		solidity::frontend::FunctionDefinition const& _constructor);

	/// Build modifier chain as separate subroutines; adds to m_modifierSubroutines.
	/// `_shadows`: the locals the body reads its re-pointed parameters through (CallableBody::shadows).
	/// `_chain`: the chain's number when the body was built knowing it (emitImplicitReturn).
	void buildModifierChain(
		solidity::frontend::FunctionDefinition const& _func,
		awst::ContractMethod& _method,
		std::vector<ParamDecode> const& _paramDecodes = {},
		NodeMap<solidity::frontend::VariableDeclaration, std::string> const& _shadows = {},
		std::optional<int> _chain = std::nullopt);
	std::vector<std::shared_ptr<awst::Statement>> makeParamDecodeStatements(
		std::vector<ParamDecode> const& _paramDecodes);
	/// A constructor parameter the sharing analysis made pointer-backed arrives
	/// as a decoded value: spill it into the arena and bind the pointer before
	/// the body and its modifier chain run.
	void spillPointerConstructorParameters(
		solidity::frontend::FunctionDefinition const& _constructor,
		std::vector<std::shared_ptr<awst::Statement>>& _out);
	/// A pure guard (checks then a final `_`, value-typed parameters, no
	/// return or assembly) runs as ONE subroutine per definition, called before
	/// the next chain link instead of being re-translated into every function.
	/// The subroutine is built once the contract's functions are done, in a
	/// synthetic frame whose arguments are the modifier's parameters.
	std::string const& guardSubroutineFor(solidity::frontend::ModifierDefinition const& _modifier);
	std::vector<std::shared_ptr<awst::Statement>> buildGuardCall(
		solidity::frontend::ModifierInvocation const& _invocation,
		solidity::frontend::ModifierDefinition const& _modifier);
	void buildPendingGuardSubroutines();
	void storeLibraryIds(awst::Block& _createBlock, awst::SourceLocation const& _loc);
	unsigned guardUseCount(solidity::frontend::ModifierDefinition const& _modifier);
	std::map<int64_t, std::string> m_guardNames;
	std::vector<solidity::frontend::ModifierDefinition const*> m_pendingGuards;
	/// Invocations of each resolved modifier across the contract's functions, counted on first use.
	std::optional<std::map<int64_t, unsigned>> m_guardUses;
	/// Bind one modifier invocation's arguments for the chain link being built:
	/// binding statements go to `_modBody`; the caller scopes every local binding.
	void bindModifierArguments(
		solidity::frontend::ModifierInvocation const& _invocation,
		solidity::frontend::ModifierDefinition const& _modifier,
		awst::Block& _modBody);

	/// Pending modifier links and ABI-wrapper targets emitted with a method.
	std::vector<awst::ContractMethod> m_modifierSubroutines;

	/// __storage_read/__storage_write over the flat slot space: 64-word page
	/// boxes named by the page's first slot (storage-format.md).
	void buildEvmSlotStorageDispatch(
		StorageLayout const& _layout
	);

	/// Emit ARC4 getters for public state vars (mappings+key params, arrays+idx params,
	/// structs sans mapping/dyn-array fields). Explicit functions take precedence.
	void buildPublicStateVariableGetters(
		solidity::frontend::ContractDefinition const& _contract,
		awst::Contract& _contractNode,
		std::set<std::string>& _translatedFunctions);

	/// Replace public ARC4 exposure with a deterministic Solidity-selector
	/// adapter. ApplicationArgs[1] is decoded as one canonical EVM ABI tuple;
	/// method bodies retain their existing native/ARC4-backed representation.
	void emitEvmEntryDispatch(
		solidity::frontend::ContractDefinition const& _contract,
		awst::Contract& _contractNode);

	/// ARC-4 profile: mount the EVM route arms as a compatibility alias ahead
	/// of the native ARC-4 router, so canonical EVM calldata (abi.encode* over
	/// a low-level .call) dispatches. Does not touch arc4MethodConfigs.
	/// `_guardRan`: the router's hoisted non-payable guard precedes them, so
	/// they check nothing of their own.
	void emitEvmCompatRoutes(
		solidity::frontend::ContractDefinition const& _contract,
		awst::Contract& _awstContract,
		bool _guardRan = false);

	// ── build phases (ContractBuilder.cpp), invoked in this order ───────
	/// Set the contract's own facts (deferred construction, the hoisted
	/// non-payable guard, immutable keys, transient variables); returns the
	/// artifact (AWST) contract name.
	std::string beginContract(solidity::frontend::ContractDefinition const& _contract);
	/// Fill m_overloadedNames; returns the ids of every function that a
	/// more-derived definition overrides.
	std::set<int64_t> collectOverloadedNames(
		solidity::frontend::ContractDefinition const& _contract);
	/// Names the methods of the free and library functions.
	void registerHostBoundFunctionNames();
	void createFunctionContexts();
	std::shared_ptr<awst::Contract> makeContractNode(
		solidity::frontend::ContractDefinition const& _contract);
	/// Approval/clear programs, the deferred-constructor __postInit method and
	/// the constructor's modifier subroutines.
	void buildPrograms(
		solidity::frontend::ContractDefinition const& _contract,
		awst::Contract& _contractNode);
	void buildFunctions(
		solidity::frontend::ContractDefinition const& _contract,
		awst::Contract& _contractNode,
		std::set<int64_t> const& _overriddenIds,
		std::set<std::string>& _translatedFunctions,
		bool _inherited);
	/// Child-program provisioning, EVM entry / compat routes, ARC-4 selector
	/// dispatch and the router-memoized struct decoders.
	void buildRouters(
		solidity::frontend::ContractDefinition const& _contract,
		awst::Contract& _contractNode);
	void buildHostBoundFunctions(awst::Contract& _contractNode);
	/// Function-pointer dispatch tables plus the recursive-Yul subroutine drain.
	void emitFunctionPointerDispatch(awst::Contract& _contractNode);
	void rejectCreationHalts(solidity::frontend::ContractDefinition const& _contract);
	/// ARC-4 profile: two routed methods whose ARC-4 signatures coincide
	/// (widths <= 64 bits, signedness, UDVTs) get a frontend diagnostic.
	void rejectArc4SignatureCollisions(solidity::frontend::ContractDefinition const& _contract);
	/// The same for ARC-28 event signatures: two events that log one selector.
	void rejectArc28EventCollisions(solidity::frontend::ContractDefinition const& _contract);
	/// While a deferred constructor is pending, admit only the creator-only
	/// construction routes (ContractBuilder_PostInit.cpp).
	void emitConstructionGate(solidity::frontend::ContractDefinition const& _contract, awst::Contract& _contractNode);
	/// Dedup key of a translated function: name, or name#id for true overloads.
	std::string translationKey(
		solidity::frontend::FunctionDefinition const& _func) const;
	/// Append `_method` followed by the modifier subroutines its build produced.
	void appendMethodWithModifierSubs(
		awst::Contract& _contractNode, awst::ContractMethod _method);

	/// Emit each demanded concrete base implementation once, closing over
	/// transitive requests discovered while translating its body.
	void emitSuperSubroutines(awst::Contract& _contractNode);

	// ── buildApprovalProgram phases (ContractBuilder_ApprovalProgram.cpp) ────────
	std::shared_ptr<awst::Expression> lowerStateInitializer(
		solidity::frontend::VariableDeclaration const& _var,
		awst::WType const* _target,
		awst::SourceLocation const& _loc);
	void emitStorageStateVarInit(
		solidity::frontend::VariableDeclaration const& _var,
		std::vector<std::shared_ptr<awst::Statement>>& targetBody,
		awst::SourceLocation const& loc);
	void emitStateVarInitFor(
		solidity::frontend::ContractDefinition const& base,
		std::vector<std::shared_ptr<awst::Statement>>& targetBody,
		awst::SourceLocation const& loc);
	void bindBaseCtorArgs(
		solidity::frontend::FunctionDefinition const& baseCtor,
		std::vector<solidity::frontend::ASTPointer<solidity::frontend::Expression>> const& args,
		std::shared_ptr<awst::Block> const& createBlock);
	void emitConstructorPlan(
		solidity::frontend::ContractDefinition const& _contract,
		std::shared_ptr<awst::Block> const& createBlock, awst::SourceLocation const& initLoc);
	void emitMemoryArenaInit(
		awst::Block& body, awst::SourceLocation const& loc);

	/// Synthesise the deferred-constructor `__postInit` method (ContractBuilder_PostInit.cpp).
	void buildPostInitMethod(
		solidity::frontend::ContractDefinition const& _contract,
		awst::ContractMethod& method,
		std::shared_ptr<awst::Block> const& createBlock);

	/// `__postInit` when the constructor is deferred.
	std::vector<awst::ContractMethod> m_deferredConstruction;
	/// Entry initialization of EVM memory, inserted only if the program uses
	/// it (AWSTBuilder).
	std::vector<std::shared_ptr<awst::Statement>> m_memoryInit;
	/// --delegatable: the published authority byte, set once every body lowered.
	std::shared_ptr<awst::IntegerConstant> m_delegateNeeds;
};

} // namespace puyasol::builder
