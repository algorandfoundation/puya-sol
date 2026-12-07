#pragma once

#include "awst/Node.h"

#include "builder/solc/SolcFwd.h"
#include <liblangutil/Token.h>
#include <libsolutil/Common.h>

#include <cstdint>
#include <functional>
#include <map>
#include <set>
#include <memory>
#include <optional>
#include <string>
#include <unordered_map>
#include <unordered_set>
#include <vector>

namespace solidity::frontend { class Conditional; class FunctionCall; }

namespace solidity::langutil { struct SourceLocation; }

namespace puyasol::builder
{
class TypeMapper;
class StorageMapper;
class StorageLayout;
class TransientStorage;
struct Context;
}

namespace puyasol::builder
{

struct FunctionPointerRegistry;

/// Central context for expression/statement builders: owns structurally scoped
/// effect frames and references compiler services (TypeMapper, StorageMapper).
/// Expression dispatch is ordinary methods; the ones that reach the
/// construct lowerings are defined in ast/ContractContext_Dispatch.cpp.
class ContractContext
{
public:
	struct OperandDeltas
	{
		std::vector<std::shared_ptr<awst::Statement>> pre, post;
		bool empty() const { return pre.empty() && post.empty(); }
	};

	template <typename Value>
	struct LoweredValue
	{
		Value value;
		OperandDeltas effects;
	};
	using LoweredExpression = LoweredValue<std::shared_ptr<awst::Expression>>;

	ContractContext(
		TypeMapper& _typeMapper,
		StorageMapper& _storageMapper,
		std::string const& _sourceFile,
		std::string const& _contractName,
		std::unordered_set<std::string> const& _overloadedNames,
		FunctionPointerRegistry& _functionPointers,
		solidity::frontend::ContractDefinition const& _currentContract,
		StorageLayout const& _storageLayout
	);

	~ContractContext();

	ContractContext(ContractContext const&) = delete;
	ContractContext& operator=(ContractContext const&) = delete;
	ContractContext(ContractContext&&) = delete;
	ContractContext& operator=(ContractContext&&) = delete;

	/// Lower one Solidity expression to a value plus structurally owned effects.
	LoweredExpression lower(solidity::frontend::Expression const& _expr);
	/// Hand the next lowering of `_expr` a value that is already lowered, with its effects. A form that lowers an
	/// operand to decide what it builds, and then builds something whose own lowering reaches the operand again,
	/// does not lower it twice.
	void handLowering(solidity::frontend::Expression const& _expr, LoweredExpression _lowered)
	{
		m_handed.emplace(&_expr, std::move(_lowered));
	}
	/// Whether a handed lowering was not taken (its expression was not lowered again); it is dropped.
	bool handedLoweringLeft()
	{
		bool const left = m_handed.has_value();
		m_handed.reset();
		return left;
	}

	/// How expression builders lower a child expression: lower it structurally
	/// (lower), then attach its effects to the active parent frame at the exact
	/// evaluation position.
	std::shared_ptr<awst::Expression> buildExpr(
		solidity::frontend::Expression const& _expr);
	/// A promotion proof belongs to every possible caller of this body.
	bool preserveMemoryObjects() const;
	/// A raw memory writer (Yul that writes outside the scratch words, a native scratch store, a memory pointer
	/// assembly assigns) shares this body's call context (ProgramPlan::memoryWritingCallables); outside a body,
	/// the program has a raw write or a temporary copy (ProgramPlan::hasRawOrTemporaryMemoryWrites).
	bool rawMemoryWriterInContext() const;

	/// Evaluate a Solidity expression whose value is intentionally discarded.
	/// This preserves the complete pre/value/post sequence at the current
	/// evaluation position; callers must not merely call buildExpr() and drop
	/// the returned AWST node, because the value node itself may carry effects.
	void evaluateForEffects(
		solidity::frontend::Expression const& _expr,
		awst::SourceLocation const& _loc);

	/// Consume effects that execute after the translated expression value.
	std::vector<std::shared_ptr<awst::Statement>> takePostEffects();

	/// Consume effects that must execute before the translated expression value.
	std::vector<std::shared_ptr<awst::Statement>> takePreEffects();

	/// Drain pre- then post-effects into `_out` in execution order.
	void appendEffectsTo(std::vector<std::shared_ptr<awst::Statement>>& _out);

	// ── Compiler services (external, by reference) ──
	TypeMapper& typeMapper;
	StorageMapper& storageMapper;
	/// Non-null when the contract has transient state vars.
	TransientStorage* transientStorage = nullptr;
	/// Canonical layout for the contract currently being translated. Both the
	/// EVM slot lowerer and inline-assembly routing consume the session-owned
	/// instance.
	StorageLayout const& storageLayout;
	std::string const& sourceFile;
	std::string const& contractName;
	/// The contract being built: every body is lowered as code of it.
	solidity::frontend::ContractDefinition const& currentContract;

	// ── Function resolution tables (external, by reference) ──
	std::unordered_set<std::string> const& overloadedNames;
	FunctionPointerRegistry& functionPointers;
	/// funcDef.id() → synthesized method name; CallResolver returns InstanceMethodTarget
	/// instead of SubroutineID when the funcDef appears here.
	std::unordered_map<int64_t, std::string> internalizedFunctionNames;
	/// Concrete super/explicit-base implementations requested while lowering.
	/// IDs deduplicate emission, including recursive and transitive requests.
	std::unordered_set<int64_t> baseImplementationIds;
	std::vector<solidity::frontend::FunctionDefinition const*> pendingBaseImplementations;

	// ── Structurally scoped expression effects ──
	using EffectStatements = std::vector<std::shared_ptr<awst::Statement>>;

	/// Direct access to the innermost structural frame. Helpers that need to
	/// receive a statement sink use these references; no context-wide adapter
	/// or implicit vector conversion remains.
	EffectStatements& preEffects() { return activeEffects().pre; }
	EffectStatements& postEffects() { return activeEffects().post; }

	/// Append a statement directly as a post-effect.
	void queuePostEffect(std::shared_ptr<awst::Statement> stmt)
	{
		postEffects().push_back(std::move(stmt));
	}

	/// Append an expression as a pre-effect (before the current value is consumed).
	void queuePreExpression(std::shared_ptr<awst::Expression> expr, awst::SourceLocation loc)
	{
		preEffects().push_back(awst::makeExpressionStatement(std::move(expr), std::move(loc)));
	}

	/// Append a statement directly as a pre-effect.
	void queuePreEffect(std::shared_ptr<awst::Statement> stmt)
	{
		preEffects().push_back(std::move(stmt));
	}

	// ── OperandPlan: scoped effect sequencing ──
	// Pre-statements (overflow/zero asserts, `**` loops, box materializations,
	// inner-txn side effects) are accumulated in the active structural frame.
	// Flushing them unconditionally before the current statement would be wrong
	// for an operand that only executes CONDITIONALLY — a ternary branch, a
	// short-circuit RHS — where its pre-statements must be gated behind the same
	// condition. These two primitives own that invariant in one place, so no site
	// hand-rolls a snapshot/extract/erase of the list.

	/// Solidity's two codegen pipelines disagree on intra-expression
	/// evaluation order (unspecified by the language): legacy evaluates a
	/// binop's RIGHT operand first, via-IR LEFT-to-right (the default).
	bool viaIRSequencing() const;

	/// Put a captured operand's deltas back exactly where they came from
	/// (pre → pre-effects, post → post-effects) — the no-reorder path.
	void restoreOperandDeltas(OperandDeltas&& _d)
	{
		awst::appendAll(preEffects(), _d.pre);
		awst::appendAll(postEffects(), _d.post);
	}

	/// Build an operand in its own effect frame, then return its value together
	/// with the pre/post statements it produced. The caller decides where they
	/// run: behind a condition (ternary branch, short-circuit RHS) or where the
	/// operand is evaluated (takeOperand).
	/// `effects` stays empty in the common effect-free case. Storage-pointer
	/// rebinds are runtime handle assignments, so conditional regions need no
	/// compile-time state.
	template <class BuildFn>
	auto lowerOperand(BuildFn&& _build) -> LoweredValue<decltype(_build())>
	{
		LoweredValue<decltype(_build())> result;
		solidity::ScopedSaveAndRestore frame(m_effectFrame, &result.effects);
		result.value = _build();
		return result;
	}

	/// Re-emit a captured operand at its evaluation position: its pre-effects,
	/// then (when `_pin`) a temp pinning the value, then its post-effects
	/// HOISTED to run before any later-evaluated sibling. Constants skip the
	/// pin. With empty deltas and no pin this is a byte-identical no-op.
	/// Returns the (possibly pinned) value. An operand that has a sibling goes
	/// through takeOperand, which always pins.
	std::shared_ptr<awst::Expression> emitSequencedOperand(
		OperandDeltas&& _d,
		std::shared_ptr<awst::Expression> _value,
		bool _pin,
		awst::SourceLocation const& _loc);

	/// Take one operand of a construct with several operands where it is evaluated: its statements, its value in
	/// a fresh local, then its write-backs, all ahead of whatever a later operand queues. Every such construct (a
	/// binary operation, an assignment, a tuple, an index access, a call, the condition of a conditional) lowers
	/// its operands in the order the selected pipeline evaluates them (viaIRSequencing) and passes each one
	/// through here, whatever the other operands do: nothing decides that an order cannot be observed. A constant
	/// needs no local and stays a constant; a local used once is the backend's to remove.
	/// The value is what the operand's lowering gives. For a value type or a temporary that is its value; for a
	/// reference it is the handle (a storage slot, a memory offset, calldata coordinates), and the construct reads
	/// the contents when it consumes the operand, as solc does.
	std::shared_ptr<awst::Expression> takeOperand(LoweredExpression&& _lowered, awst::SourceLocation const& _loc)
	{
		return emitSequencedOperand(std::move(_lowered.effects), std::move(_lowered.value), true, _loc);
	}

	/// One operand of a construct that consumes its operands together, once all of them ran: a component of a
	/// tuple.
	struct Operand
	{
		LoweredExpression lowered;
		/// Kept as lowered, with only its statements run where it is evaluated. A reference-typed lvalue lowered
		/// as its contents (a memory object held as one value, a storage aggregate read whole) is one: solc holds
		/// the reference and reads through it when the construct consumes the operand. What runs on the way to
		/// the place (an index, a key, a call that gives the base) was taken by the lowering of the path, so what
		/// is kept only reads. The placeholder of an omitted component has no value to take either.
		bool asLowered = false;
	};

	/// takeOperand for each operand in the order given, which is the order the selected pipeline evaluates them
	/// in; the values, in that order.
	std::vector<std::shared_ptr<awst::Expression>> takeOperands(
		std::vector<Operand> _operands,
		awst::SourceLocation const& _loc);

	/// Gate each branch's complete pre/value/post sequence behind the condition.
	/// Pure branches remain expressions; effectful branches share a result local.
	std::shared_ptr<awst::Expression> emitConditional(
		std::shared_ptr<awst::Expression> _condition,
		LoweredValue<std::shared_ptr<awst::Expression>> _true,
		LoweredValue<std::shared_ptr<awst::Expression>> _false,
		awst::WType const* _type,
		awst::SourceLocation const& _loc);

	/// `c ? t : f` lowered in source order: the condition, taken where it is
	/// evaluated (takeOperand), then each branch in its own effect region. The
	/// caller combines the three.
	struct Select
	{
		std::shared_ptr<awst::Expression> condition;
		LoweredExpression whenTrue, whenFalse;
	};
	Select lowerSelect(solidity::frontend::Conditional const& _conditional,
		std::function<std::shared_ptr<awst::Expression>(solidity::frontend::Expression const&)> const& _branch,
		awst::SourceLocation const& _loc);

	/// The Yul word solc holds for `_expression` moved into a value of `_type` (a biguint): the word a declaration
	/// of ProgramPlan::assemblyWords holds, through parentheses, same-type conversions, conditionals, assignments
	/// and the internal calls and user-defined operators whose result crosses as the word; any other value's clean
	/// word. `_raw` false: the clean word (solc cleans there). Defined in ast/AssemblyWord.cpp.
	std::shared_ptr<awst::Expression> assemblyWord(solidity::frontend::Type const* _type,
		solidity::frontend::Expression const& _expression, awst::SourceLocation const& _loc, bool _raw = true);
	/// The results of `_call` for tuple bindings to `_bindings`: a result that crosses as the whole word stays the
	/// word (an assemblyScalarCopy) for a binding that keeps it, and is cleaned for any other. Null when no binding
	/// keeps such a result.
	std::shared_ptr<awst::Expression> assemblyWordResults(solidity::frontend::FunctionCall const& _call,
		std::vector<solidity::frontend::VariableDeclaration const*> const& _bindings);

	/// The one operand of a consumer that reads it where it is evaluated, with nothing of another operand in
	/// between (the condition of a statement, an initial value, a value pinned by the caller right after):
	/// re-emit its effects, pinning the value only when it carried write-backs, so later reads observe them
	/// while the pinned value keeps its pre-write-back reads. An operand with a sibling goes through
	/// takeOperand.
	std::shared_ptr<awst::Expression> pinIfWriteBacks(
		LoweredExpression&& _low, awst::SourceLocation const& _loc)
	{
		bool const hadPost = !_low.effects.post.empty();
		return emitSequencedOperand(
			std::move(_low.effects), std::move(_low.value), hadPost, _loc);
	}

	/// A block that runs `_preStmts` (the operand's captured pre-statements),
	/// assigns `_value` to `_resultTarget`, then runs `_postStmts` (the
	/// operand's captured write-backs — gated WITH the operand, not left to
	/// leak to the statement boundary) — the shape both the ternary branches
	/// and the short-circuit RHS wrap their gated operand in.
	static std::shared_ptr<awst::Block> makeScopedResultBlock(
		std::vector<std::shared_ptr<awst::Statement>> _preStmts,
		std::shared_ptr<awst::Expression> _resultTarget,
		std::shared_ptr<awst::Expression> _value,
		awst::SourceLocation const& _loc,
		std::vector<std::shared_ptr<awst::Statement>> _postStmts = {})
	{
		auto block = awst::makeBlock(_loc);
		awst::appendAll(block->body, _preStmts);
		block->body.push_back(
			awst::makeAssignmentStatement(std::move(_resultTarget), std::move(_value), _loc));
		awst::appendAll(block->body, _postStmts);
		return block;
	}

	// ── Per-translation scope state (owned) ──

	/// Innermost active scope; null before the first pushScopeRaii.
	Context* currentScope = nullptr;

	/// Active scope for expression lowering; requires a pushed or root scope.
	Context& scope() const;

	/// RAII scope guard. Use: `auto guard = ctx.pushScopeRaii(&block.scope);`.
	[[nodiscard]] auto pushScopeRaii(Context* _scope)
	{
		return solidity::ScopedSaveAndRestore(currentScope, std::move(_scope));
	}

	awst::SourceLocation makeLoc(solidity::langutil::SourceLocation const& _location) const;

private:
	std::shared_ptr<awst::Expression> buildValue(
		solidity::frontend::Expression const& _expr);

	OperandDeltas& activeEffects() const
	{
		return m_effectFrame ? *m_effectFrame : m_rootEffects;
	}

	mutable OperandDeltas m_rootEffects;
	OperandDeltas* m_effectFrame = nullptr;
	/// The lowering handed to the next lower() of its expression (handLowering).
	std::optional<std::pair<solidity::frontend::Expression const*, LoweredExpression>> m_handed;

};

} // namespace puyasol::builder
