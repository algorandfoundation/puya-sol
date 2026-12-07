#pragma once

/// @file TranslationContext.h
/// Solidity AST traversal state. Each scope is a flat view of its emitted
/// function's declaration bindings; block nesting carries the
/// effective unchecked flag, loop target, and modifier placeholder explicitly.

#include "awst/Node.h"
#include "builder/solc/SourceLocConvert.h"
#include "builder/solc/NodeOrder.h"
#include "builder/types/TypeMapper.h"
#include "builder/types/ReturnWirePlan.h"

#include "builder/solc/SolcFwd.h"

#include <map>
#include <set>
#include <functional>
#include <memory>
#include <string>
#include <unordered_map>
#include <vector>
#include <unordered_set>

namespace solidity::frontend
{
class Statement;
}

namespace puyasol::builder
{
class ContractContext;
}

namespace puyasol::builder
{

/// Builds one fresh modifier-placeholder replacement block. A modifier may
/// contain several `_;` statements, so each expansion owns independent AWST nodes.
using PlaceholderFactory = std::function<std::shared_ptr<awst::Block>()>;

/// Modifier-lowering param remap entry: when a modifier is applied
/// multiple times in a single function, each instance's locals get a
/// unique mangled name with their original AWST type.
struct ParamRemap
{
	std::string name;
	awst::WType const* type;
};

/// Declaration-ID bindings. Missing entries return a null pointer from find()
/// or a default value from get(); reads never insert into the table.
template<typename T>
class DeclBindings
{
public:
	T const* find(int64_t _id) const
	{
		auto it = m_values.find(_id);
		return it == m_values.end() ? nullptr : &it->second;
	}
	T get(int64_t _id) const
	{
		auto const* value = find(_id);
		return value ? *value : T{};
	}
	void set(int64_t _id, T _value) { m_values.insert_or_assign(_id, std::move(_value)); }
	void erase(int64_t _id) { m_values.erase(_id); }

private:
	std::unordered_map<int64_t, T> m_values;
};

/// Bindings for one emitted function frame (or the non-callable root scope).
/// Solc declaration IDs can recur when the same source body is lowered again;
/// only lexical blocks within a frame share these tables.
struct ScopeState
{
	/// Scalar declarations visible to Yul: canonical raw EVM-word locals. A declaration bound to heldWord() is its
	/// own word variable: a parameter that passes the whole word (CallParameterPlan::word).
	DeclBindings<std::string> assemblyWords;
	static std::string const& heldWord();

	/// Slot-based storage refs for local pointers (`T storage p = base[i]`).
	DeclBindings<std::shared_ptr<awst::Expression>> slotStorageRefs;

	/// Runtime bindings of planned scratch objects: declaration → offset local.
	DeclBindings<std::string> arenaAggregates;

	/// Modifier-lowering param remap: unique mangled names per invocation
	/// when the same modifier is applied multiple times. Set/erased by the
	/// modifier-chain builder.
	DeclBindings<ParamRemap> paramRemaps;

	/// Loop-invariant storage array bases (their index-access base nodes) →
	/// the data-region hash computed once before the enclosing loop.
	NodeMap<solidity::frontend::Expression, std::string> loopDataBases;
	/// The same bases' length words, read once in a view/pure function (solc's
	/// ViewPureChecker rules out any storage write during its execution).
	NodeMap<solidity::frontend::Expression, std::string> loopLengths;
};

struct FunctionContext;

/// Non-owning scope view. A null function denotes translation outside a callable
/// (for example a state initializer). No view refers to an enclosing block.
struct Context
{
	ScopeState& bindings;
	FunctionContext* function = nullptr;
	bool unchecked = false;

	bool isUnchecked() const { return unchecked; }
	bool isInConstructor() const;
	int64_t callableId() const;

	/// AWST local name: params keep bare name (ABI-facing); locals/catch params
	/// mangle to `name~<declId>` to prevent shadow collisions in the flat AWST frame.
	std::string awstVarName(solidity::frontend::VariableDeclaration const& _vd) const;
	void bindMemory(solidity::frontend::VariableDeclaration const& declaration,
		std::shared_ptr<awst::Expression> offset, awst::SourceLocation const& loc,
		std::vector<std::shared_ptr<awst::Statement>>& out);
};

/// Per-contract services and the non-callable root scope.
struct TranslationContext
{
	ContractContext& contractCtx;
	TypeMapper& typeMapper;
	std::string sourceFile;

	/// Initializers outside an emitted function have their own bindings.
	ScopeState scopeState_;
	Context scope{scopeState_};

	TranslationContext(
		ContractContext& _contractCtx,
		TypeMapper& _typeMapper,
		std::string _sourceFile
	)
		: contractCtx(_contractCtx),
		  typeMapper(_typeMapper),
		  sourceFile(std::move(_sourceFile))
	{}

	// The root view refers to this object's bindings; keep its address stable.
	TranslationContext(TranslationContext const&) = delete;
	TranslationContext(TranslationContext&&) = delete;
	TranslationContext& operator=(TranslationContext const&) = delete;
	TranslationContext& operator=(TranslationContext&&) = delete;

	awst::SourceLocation makeLoc(solidity::langutil::SourceLocation const& _sl) const
	{
		return typeMapper.sourceMap().toAwstLoc(sourceFile, _sl);
	}
};

/// Function-level context: signature info needed to translate the body.
struct FunctionContext
{
	TranslationContext& tr;
	ScopeState bindings;
	Context scope{bindings, this};
	std::vector<std::pair<std::string, awst::WType const*>> params;
	awst::WType const* returnType = nullptr;
	/// solc callable AST identity, used to scope synthesized helpers.
	int64_t callableId = 0;
	/// Null for synthetic frames. Source signature metadata is derived from
	/// this declaration at the Yul boundary, never mirrored in mutable maps.
	solidity::frontend::FunctionDefinition const* sourceFunction = nullptr;
	std::map<std::string, solidity::frontend::Type const*> parameterSolTypes() const;
	std::vector<solidity::frontend::Type const*> returnSolTypes() const;

	/// True while translating the constructor's own body. Constructor modifier
	/// methods configure their frame and return conventions independently.
	bool inConstructor = false;

	/// Internal/private, free or fallback/receive function: assembly `return(o,s)`
	/// ends the application call. A public function does so when reached
	/// internally or when it has a modifier (SolInlineAssembly haltPlan).
	bool frameIsProgram = false;
	/// Translating a modifier body: a Yul `return` there ends the call, never
	/// just the modifier's link in the chain.
	bool inModifierBody = false;

	/// Build-time ABI return encoding. When set, SolReturnStatement
	/// encodes each `return` value to its ABI wire type as it builds the statement —
	/// instead of walking the finished body after translation. The function builder
	/// populates these for non-modifier ABI-boundary methods before
	/// translating the body; `returnWirePlan` is per return element (see ReturnWirePlan.h),
	/// `returnAsmWrap` requests the `% 2^N` wrap asm bodies need (Yul is unchecked).
	bool encodeReturnsAtBuildTime = false;
	bool returnAsmWrap = false;
	std::vector<ReturnWireElem> returnWirePlan;

	/// Immutable calldata is established at function entry, before any branch
	/// or parameter assignment. Pointer locals follow solc's stackItems(), not
	/// its independent ABI head/tail classification.
	bool hasCalldataFrame = false;
	/// A fallback's calldata and the coordinates of its parameter are set by the chain's entry and handed to every
	/// layer, not set again by each (legacy, a body that can run more than once: buildModifierChain).
	bool fallbackCalldataHandedIn = false;
	/// The least length of the frame's calldata blob (AssemblyBuilder::prepareCalldata).
	uint64_t calldataMinBytes = 0;
	std::set<int64_t> calldataDeclarations;

	FunctionContext(
		TranslationContext& _tr,
		std::vector<std::pair<std::string, awst::WType const*>> _params,
		awst::WType const* _returnType
	)
		: tr(_tr),
		  params(std::move(_params)),
		  returnType(_returnType)
	{}

	/// Bind a source function using its solc declaration, physical boundary plan,
	/// and actual emitted arguments (wire-remapped for ABI methods).
	FunctionContext(TranslationContext& _tr,
		solidity::frontend::FunctionDefinition const& _function,
		std::vector<awst::SubroutineArgument> const& _args,
		awst::WType const* _returnType);

	// The scope view refers to this function; construct it in its final location.
	FunctionContext(FunctionContext const&) = delete;
	FunctionContext(FunctionContext&&) = delete;
	FunctionContext& operator=(FunctionContext const&) = delete;
	FunctionContext& operator=(FunctionContext&&) = delete;
};

/// Fresh lowering of the for-post or do/while test, before continue and at
/// fallthrough. Each expansion owns its AWST nodes and SingleEvaluation IDs.
struct LoopContext
{
	std::function<std::shared_ptr<awst::Statement>()> continuePrefix;
};

/// Block-local control flow and a flat view of the enclosing function.
struct BlockContext
{
	FunctionContext& fn;
	Context scope;
	LoopContext const* enclosingLoop = nullptr;
	PlaceholderFactory placeholderBody;

	BlockContext(
		FunctionContext& _fn,
		LoopContext const* _loop = nullptr,
		PlaceholderFactory _placeholderBody = {},
		bool _unchecked = false
	)
		: fn(_fn),
		  scope{_fn.scope.bindings, &_fn, _unchecked},
		  enclosingLoop(_loop),
		  placeholderBody(std::move(_placeholderBody))
	{}

	/// A child inherits lexical state and shares declaration-identity bindings.
	BlockContext nest() const
	{
		return {fn, enclosingLoop, placeholderBody, scope.unchecked};
	}

	BlockContext withLoop(LoopContext const& _loop) const
	{
		return {fn, &_loop, placeholderBody, scope.unchecked};
	}

	// ── Convenience accessors (bridge to underlying ContractContext) ──

	ContractContext& builderCtx() const { return fn.tr.contractCtx; }
	TypeMapper& typeMapper() const { return fn.tr.typeMapper; }
	std::string const& sourceFile() const { return fn.tr.sourceFile; }
	awst::SourceLocation makeLoc(solidity::langutil::SourceLocation const& _sl) const
	{
		return fn.tr.makeLoc(_sl);
	}
};

} // namespace puyasol::builder
