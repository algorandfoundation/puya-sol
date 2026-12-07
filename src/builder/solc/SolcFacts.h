#pragma once

#include "builder/solc/NodeOrder.h"

#include <libsolidity/ast/ASTForward.h>
#include <libyul/ASTForward.h>
#include <libyul/SideEffects.h>

#include <cstdint>
#include <functional>
#include <libsolutil/Numeric.h>

#include <map>
#include <memory>
#include <optional>
#include <set>
#include <string>
#include <vector>

namespace solidity::frontend
{
class FunctionType;
class Type;
class FunctionCallOptions;
}

namespace solidity::yul
{
class Block;
class Dialect;
class FunctionDefinition;
}

namespace puyasol::builder
{

struct PreparedAssembly;

/// Resolved encodeCall target and arguments, shared by encoders/call adapters.
/// Inline arrays are one argument; only a TupleType splits into arguments.
struct AbiCall
{
	explicit AbiCall(solidity::frontend::FunctionCall const&);
	solidity::frontend::Expression const* target;
	solidity::frontend::FunctionType const* type;
	std::vector<std::shared_ptr<solidity::frontend::Expression const>> arguments;
};

/// Semantic facts supplied by the vendored solc, derived in one place.
///
/// Builder code should depend on these small, project-owned views instead of
/// reproducing solc AST walks or spreading optimiser-internal APIs throughout
/// the lowering pipeline. Most builder files still use solc's AST and type
/// headers directly, so a change of the vendored solc reaches beyond this class.
class SolcFacts
{
public:
	/// ABI encodings and byte/string concatenations that allocate a byte region.
	static bool isMemoryEncoding(solidity::frontend::FunctionCall const&);
	/// Static ABI types, literals and calldata bytes/strings prove that the
	/// entire encoded result fits one AVM value. A calldata bytes or string value
	/// may fill one (an application argument holds 4,096 bytes), so it fits only
	/// alone in a packed encoding. Mutable reference initializers are not a size proof.
	static bool isBoundedMemoryEncoding(solidity::frontend::FunctionCall const&);
	/// Parentheses are singleton tuples, but singleton inline arrays are values.
	static solidity::frontend::Expression const& unparenthesized(
		solidity::frontend::Expression const& _expression);
	/// Query an expression's shape, never its syntactic grouping wrapper. Use
	/// this instead of dynamic_cast at lowering/analysis boundaries. Real tuples
	/// and inline arrays remain intact; call options are not discarded.
	template<class T>
	static T const* expressionAs(solidity::frontend::Expression const* _expression)
	{
		return _expression ? dynamic_cast<T const*>(&unparenthesized(*_expression)) : nullptr;
	}
	/// The variable an identifier refers to, through parentheses; else null.
	static solidity::frontend::VariableDeclaration const* referencedVariable(
		solidity::frontend::Expression const* _expression);
	/// The free function a user-defined operator calls (`a + b`, `-a` on a user-defined value type), through
	/// parentheses; else null.
	static solidity::frontend::FunctionDefinition const* userDefinedOperator(
		solidity::frontend::Expression const& _expression);
	/// The initializer of the constant an expression names (`X`, `C.X`, `L.X`), through parentheses; else null.
	/// The lowering puts it wherever the constant is read (SolExpression::buildConstantValue).
	static solidity::frontend::Expression const* constantInitializer(
		solidity::frontend::Expression const& _expression);
	/// Strip call options and parenthesized singleton expressions.
	static solidity::frontend::Expression const& functionExpression(
		solidity::frontend::Expression const& _expression);
	/// Nested option groups in receiver-to-call evaluation order.
	static std::vector<solidity::frontend::FunctionCallOptions const*> callOptions(
		solidity::frontend::Expression const& _expression);
	/// A literal in `_expression` written in ether units (`ether`, `gwei`).
	static bool hasEtherUnit(solidity::frontend::Expression const& _expression);
	/// `x.push` as a callee: solc's ArrayPush member (arrays, bytes and strings).
	static bool isArrayPush(solidity::frontend::Expression const& _callee);
	/// The solc magic declaration `this`, through parentheses and identity casts.
	static bool isThis(solidity::frontend::Expression const& _expression);
	/// The Solidity signature call data names when built by abi.encodeCall,
	/// abi.encodeWithSelector(X.f.selector, ...) or
	/// abi.encodeWithSignature("literal", ...); nullopt otherwise.
	static std::optional<std::string> namedSignature(solidity::frontend::Expression const& _data);
	/// Evaluating the expression may run code that writes memory or state: a call
	/// (not a type conversion or struct constructor), an assignment, `++`/`--` or
	/// `delete`. Over-approximates; a false result proves the expression inert.
	static bool mayRunCode(solidity::frontend::Expression const& _expression);
	/// Formal-parameter order, including a using-for receiver at position zero.
	static std::vector<solidity::frontend::Expression const*> callArguments(
		solidity::frontend::FunctionCall const& _call);

	/// Whether solc can answer ABI questions about the type (isDynamicallyEncoded,
	/// calldataHeadSize, ...). A struct holding a mapping or an internal function
	/// pointer, or an array of one, has no ABI form, and solc asserts on those.
	static bool hasAbiForm(solidity::frontend::Type const* _type);
	/// solc's Type::isDynamicallyEncoded, total: a type without an ABI form is
	/// dynamic when its memory layout is (a dynamically sized array, or a member
	/// that is; mappings have no memory layout and function pointers are words).
	static bool isDynamicallyEncoded(solidity::frontend::Type const* _type);
	/// solc's ReferenceType::copyRequiresRuntimeOverlapGuard, asked of any two types: a value of `_from` in
	/// storage is stored to a storage place of `_to`, and its type has a cyclic definition (a struct that holds an
	/// array of itself), so the destination can hold the source. solc makes such a copy through a check at run
	/// time (0.8.39). False for a `_to` that is a storage pointer: a pointer is set, nothing is copied.
	static bool storageCopyChecksOverlap(solidity::frontend::Type const* _to, solidity::frontend::Type const* _from);

	/// Sources of an access/reference selection, excluding index and condition
	/// operands. Non-conversion calls remain terminals: callers decide whether
	/// a declared storage alias is known, or whether the result is a fresh value.
	/// `_selects`: when given, an expression of a type it rejects has no source and nothing below it is walked:
	/// what is read out of it is another kind of value (`a[i].code` reads an address out of `a`).
	static std::vector<solidity::frontend::Expression const*> referenceSources(
		solidity::frontend::Expression const& _expression,
		std::function<bool(solidity::frontend::Type const*)> const& _selects = {});
	/// Memory-reference children retained by a fresh struct/inline-array head.
	/// These are containment edges, not aliases of the enclosing object.
	static std::vector<solidity::frontend::Expression const*> retainedMemoryArguments(
		solidity::frontend::Expression const& expression);

	/// solc's FunctionDefinition::resolveVirtual for `_host` without its assertions: the
	/// override of `_function` that runs in `_host` (super lookup from `_searchStart`), or
	/// null when `_host` does not inherit it. solc asserts on legal inputs: fallback/receive
	/// (no name; the host's own is returned), and an override that differs only in data
	/// location (an external `f(bytes calldata)` implemented as a public `f(bytes memory)`),
	/// which is matched here by its externally callable parameter types, as solc's search
	/// itself does. The builder resolves virtual functions through this; only
	/// `SourceAnalysis::selfCallSiteNeeds`, which needs every candidate, matches by name.
	static solidity::frontend::FunctionDefinition const* resolveVirtualIn(
		solidity::frontend::FunctionDefinition const& _function,
		solidity::frontend::ContractDefinition const& _host,
		solidity::frontend::ContractDefinition const* _searchStart = nullptr);

	/// Concrete function denoted by a call/reference expression. Uses solc's
	/// requiredLookup and resolveVirtualIn; super's lexical owner comes from its
	/// annotated ContractType, not the function currently being translated.
	static solidity::frontend::FunctionDefinition const* resolveFunction(
		solidity::frontend::Expression const& _expression,
		solidity::frontend::ContractDefinition const* _mostDerived);

	/// A public or external function of a library named by --link-library (`_linked`): a call to it through the
	/// library runs in the library's own program, which holds the function.
	static bool runsInLinkedLibrary(solidity::frontend::FunctionDefinition const& _function,
		std::set<std::string> const& _linked);

	/// A call of a public library function that the program runs in place: on EVM a DELEGATECALL (`L.f()` or a
	/// bound call) to a library not named by --link-library (`_linked`).
	static bool runsLibraryInPlace(solidity::frontend::FunctionCall const& _call, std::set<std::string> const& _linked);

	/// The function a library call names (`L.f()` or a bound call), or null.
	static solidity::frontend::FunctionDefinition const* libraryCallee(solidity::frontend::FunctionCall const& _call);

	/// Same lookup, restricted to reference-preserving calls (including the
	/// library delegate calls this backend internalizes). Null for dynamic
	/// function pointers and ordinary external ABI calls.
	static solidity::frontend::FunctionDefinition const* resolveInternalCall(
		solidity::frontend::FunctionCall const& _call,
		solidity::frontend::ContractDefinition const* _mostDerived);

	/// Ordinary functions whose internal signature equals the pointer's type:
	/// solc's conservative target set for an indirect internal call.
	static bool internalSignatureMatches(
		solidity::frontend::FunctionDefinition const& _function,
		solidity::frontend::FunctionType const& _type);

	/// Each effective base-constructor call of `_host` (inheritance specifier or
	/// constructor header) with its argument expressions.
	static void forEachBaseConstructorCall(solidity::frontend::ContractDefinition const& _host,
		std::function<void(solidity::frontend::FunctionDefinition const&,
			std::vector<solidity::frontend::Expression const*> const&)> const& _visit);

	/// The initializer of every constant `_root` names (`X`, `C.X`, `L.X`, `M.X`), and of every constant such an
	/// initializer names in turn. The lowering puts a constant's initializer wherever the constant is read, so
	/// the code that names a constant runs the initializer too: every walk that collects facts about a body
	/// visits these with it. A constant already in `_seen` is skipped and each one visited is added, so one set
	/// kept over several roots gives each initializer once (solc rejects cyclic constants; the set ends one too).
	static void forEachConstantInitializer(solidity::frontend::ASTNode const& _root,
		NodeSet<solidity::frontend::VariableDeclaration>& _seen,
		std::function<void(solidity::frontend::Expression const&)> const& _visit);

	/// The bundled `LogicSig.logicsig` marker (libs/AVM.sol) `_contract` inherits, or nullptr.
	static solidity::frontend::ModifierDefinition const* logicSigMarker(
		solidity::frontend::ContractDefinition const& _contract);
	/// `_function` invokes `_host`'s LogicSig marker (resolved, not matched by name).
	static bool marksLogicSig(solidity::frontend::FunctionDefinition const& _function,
		solidity::frontend::ContractDefinition const& _host);

	/// Whether `_modifier` runs nothing after the function's body: it is implemented and its only placeholder
	/// is the last statement of its body. Any other shape (a statement after `_`, a placeholder inside a branch
	/// or a loop, several placeholders) may run code after the body returned.
	static bool endsAtPlaceholder(solidity::frontend::ModifierDefinition const& _modifier);

	/// Whether `_modifier` can run the function's body more than once: it has several placeholders, or one
	/// inside a loop. The runs then share the function's results (and, under legacy, its parameters).
	static bool repeatsPlaceholder(solidity::frontend::ModifierDefinition const& _modifier);
	/// Whether a modifier of `_function`, resolved in `_host`, can run its body more than once.
	static bool repeatsBody(solidity::frontend::FunctionDefinition const& _function,
		solidity::frontend::ContractDefinition const* _host);

	/// The parameters of `_function` that the arguments of a modifier invocation assign (`m(a = a + 1)`,
	/// `m(x = y)`): of `_invocation`, or of every invocation of the function. Such an assignment runs in the
	/// layer that evaluates the argument: the layers below it get the assigned value, under legacy so does every
	/// later run, and the function's caller never does.
	static NodeSet<solidity::frontend::VariableDeclaration> assignedInModifierArguments(
		solidity::frontend::FunctionDefinition const& _function,
		solidity::frontend::ModifierInvocation const* _invocation = nullptr);

	/// Match solc IRGenerator::generateModifier: declaration identity plus
	/// requiredLookup, followed by solc's own virtual override resolution.
	/// A constructor-base invocation is not a modifier and returns nullptr.
	static solidity::frontend::ModifierDefinition const* resolveModifier(
		solidity::frontend::ModifierInvocation const& _invocation,
		solidity::frontend::ContractDefinition const* _mostDerived);

	/// Inline assembly in `_contract`'s EVM creation frame: every block in a
	/// callable of solc's creation call graph (constructors, their modifiers,
	/// initializer calls and their internal callees, pointer targets through the
	/// dispatch hub). Self-calls and public library calls run in their own EVM
	/// frame, so they are not in this graph.
	static std::vector<solidity::frontend::InlineAssembly const*> creationAssemblies(
		solidity::frontend::ContractDefinition const& _contract);

	struct YulAnalysis
	{
		solidity::yul::SideEffects rootEffects;
		std::map<std::string, solidity::yul::FunctionDefinition const*> functions;
		std::set<std::string> reachableFunctions;
		/// Transitive requirements of reachable functions, from solc's call
		/// graph/dialect effects. Calldata needs an explicit hidden argument;
		/// successful EVM termination still needs the enclosing return frame.
		std::set<std::string> calldataFunctions;
		std::set<std::string> terminatingFunctions;
		std::set<std::string> memoryWritingFunctions;
		std::set<std::string> assignedVariables;
		/// Single-assignment locals whose defining expression is a NUMBER
		/// literal, as a full-width decimal string (solc's SSAValueTracker:
		/// a reassignment anywhere drops the entry).
		std::map<std::string, std::string> constantValues;
		bool usesStorage = false;  ///< Reachable storage builtins, not pure .slot metadata.
		bool usesCalldata = false;
		bool canTerminate = false;
		/// A `delegatecall` builtin anywhere in the block (--delegatable).
		bool usesDelegateCall = false;
		/// A `tload`/`tstore` builtin anywhere in the block.
		bool usesTransient = false;
		/// A call/create builtin (an inner transaction on AVM) anywhere in the block.
		bool usesExternalCalls = false;
		/// An `extcodesize` builtin anywhere in the block.
		bool usesExtCodeSize = false;
		/// A `returndatasize` or `returndatacopy` builtin anywhere in the block.
		bool readsReturnData = false;
		/// Some memory access can learn where an object lies: an offset that is not a
		/// literal inside the scratch words [0, 0x40) (the free-memory pointer, an
		/// object's pointer), msize, or a memory builtin without an instruction.
		bool observesMemoryLayout = false;
		bool writesOutsideScratch = false;  ///< A memory write not provably inside [0, 0x40).
		/// An mload/mstore at an offset that is not a literal. Looked for only until the block both observes the
		/// layout and writes outside [0, 0x40): its one use (EvmMemoryAccess) is decided by the writes then.
		bool dynamicMemoryWords = false;
		bool usesMSize = false;
		/// A storage slot not fixed at compile time reaches sload/sstore or a
		/// `.slot` assignment. Such a slot may name a word inside another
		/// storage object, so the program keeps one box per word.
		bool rawStorageSlots = false;
		/// Value parameters used as a slot (in sload/sstore or `.slot :=`): fixed only if every
		/// reachable call passes a constant.
		std::set<int64_t> slotParameters;
		/// The numbers the fixed slots are (a literal, a constant, a Yul parameter's at every call), and whether a
		/// fixed slot is not a number (a constant solc's evaluator does not fold): --storage-hash sha256 accepts
		/// only the slots of the declared state variables.
		std::set<solidity::u256> slotNumbers;
		bool unfoldedSlots = false;
	};

	/// Disambiguate once using solc's lexical scopes, remap external references,
	/// then run the Yul analyses against the exact tree lowering will consume.
	static std::shared_ptr<PreparedAssembly const> prepareAssembly(
		solidity::frontend::InlineAssembly const& _assembly);

	/// The unmodified Yul parameters that EVERY call passes the same constant, and that constant. solc owns
	/// scope, reachability, SSA definitions and constant reasoning.
	static std::map<std::string, std::string> yulConstantArguments(
		PreparedAssembly const& _assembly,
		std::map<std::string, std::string> const& _externalConstants);

	/// A movable Yul expression cannot observe mutable memory/storage or
	/// produce effects. Yul functions cannot capture their caller's locals.
	static bool yulExpressionIsMovable(
		solidity::yul::Expression const& _expression,
		solidity::yul::Dialect const& _dialect);

	/// Full-width constant folding by solc's EVM simplification rules. The
	/// callback supplies only values proven stable at this lowering point.
	static std::optional<std::string> yulConstantValue(
		solidity::yul::Expression const& _expression,
		solidity::yul::Dialect const& _dialect,
		std::function<std::optional<std::string>(solidity::yul::Identifier const&)> const& _value);

	/// Solidity's canonical four-byte function/error selector. The FunctionType
	/// overload delegates to solc's externalIdentifier(); the signature overload
	/// is for language constructs such as abi.encodeWithSignature.
	static std::vector<uint8_t> externalSelector(
		solidity::frontend::FunctionType const& _function);
	static std::vector<uint8_t> externalSelector(std::string const& _signature);
	/// A function's parameter or return types as they cross the ABI: a library storage reference
	/// (a parameter, or `returns (uint256[] storage)`) is its uint256 slot, as in solc's library ABI.
	static std::vector<solidity::frontend::Type const*> abiTypes(
		std::vector<solidity::frontend::Type const*> const& _types);

	/// Full keccak256 signature hash used by Solidity event selectors.
	static std::vector<uint8_t> signatureHash(std::string const& _signature);

	/// solc's EIP-165 interface ID for the exact interface declaration.
	static std::vector<uint8_t> interfaceId(
		solidity::frontend::ContractDefinition const& _contract);

private:
	static void analyzeYul(PreparedAssembly& _assembly);
};

} // namespace puyasol::builder
