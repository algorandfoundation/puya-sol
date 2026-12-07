#pragma once

#include "builder/ast/SolExpression.h"

#include <libsolidity/ast/AST.h>
#include <functional>
#include <optional>
#include <unordered_map>

namespace puyasol::builder
{

class EvmSlotLowering;
class ResolvedLValue;
class ResolvedOperand;

/// Assignment expressions: =, +=, -=, *=, /=, etc.
/// Handles tuple decomposition, struct copy-on-write, bytes element assignment,
/// storage destinations (written as slot words), and compound assignment operators.
class SolAssignment: public SolExpression
{
public:
	SolAssignment(ContractContext& _ctx, solidity::frontend::Assignment const& _node,
		bool _resultUsed = true);
	std::shared_ptr<awst::Expression> toAwst();
	/// The result is consumed as a memory reference: a rebinding assignment
	/// yields the pointer it bound (chained `a = b = c`, `(a = b)[i]`), not
	/// a copy of the value.
	SolAssignment& asReference() { m_referenceResult = true; return *this; }
	/// Whether the assignment, consumed as a reference, gives the offset of the object its destination now
	/// refers to: a memory object's member or element that holds a reference, or a memory variable held by
	/// pointer. Found without lowering anything; toAwst checks it.
	bool yieldsReference() const;

private:
	solidity::frontend::Assignment const& m_assignment;
	bool m_resultUsed;
	bool m_referenceResult = false;
	std::unordered_map<int64_t, std::shared_ptr<ResolvedLValue>> m_tupleTargets;

	std::shared_ptr<awst::Expression> handleTupleAssignment(
		std::shared_ptr<awst::Expression> _target,
		std::shared_ptr<awst::Expression> _value,
		solidity::frontend::TupleExpression const* _sourceLhs,
		solidity::frontend::TupleType const* _sourceType = nullptr);

	// ── handleTupleAssignment pieces (SolAssignmentTuple.cpp) ───────────
	std::shared_ptr<awst::Expression> snapshotTupleCallRhs(
		std::shared_ptr<awst::Expression> _value);
	std::shared_ptr<awst::Expression> pinLiteralTupleRhs(
		std::shared_ptr<awst::Expression> _value);
	bool emitTupleComponentWrite(
		size_t i,
		std::shared_ptr<awst::Expression> const& itemIn,
		std::shared_ptr<awst::Expression> const& _value,
		solidity::frontend::TupleExpression const* _sourceLhs,
		solidity::frontend::TupleType const* _sourceType);

	/// The aggregate-root writers' shared VALUE pipeline: compound compute at
	/// the leaf's native type (current decoded when needed, RHS widened),
	/// then coerceForAssignment + the implicit convertInteger, which
	/// sign-extends a narrower signed RHS (`big[i] = int8(-5)` stores -5, not
	/// the raw 64-bit 2^64-5).
	std::shared_ptr<awst::Expression> computeAggregateStoreValue(
		solidity::frontend::Token _op,
		std::shared_ptr<awst::Expression> _current,
		std::shared_ptr<awst::Expression> _rhs,
		awst::WType const* _nativeW);

	/// Pre-buildExpr early-out handlers (each claims the shape or returns nullopt).

	/// A write to an aggregate rooted at a persistent state var (a value
	/// destination is an addressed write, taken before): a storage-reference
	/// rebind, an in-place copy, or the value written as slot words (EvmSlotLowering).
	std::optional<std::shared_ptr<awst::Expression>> tryHandleEvmStorageWrite();

	/// Runtime storage-reference rebinding; nullopt means this is not a rebind.
	std::optional<std::shared_ptr<awst::Expression>> tryEvmStoragePointerRebind(
		solidity::frontend::Expression const& _lhs, ResolvedOperand& _source);
	/// A copy that does not pass through one AVM value (ResolvedOperand::copySource, EvmSlotLowering::copyFrom),
	/// from a place in storage or an object in memory. nullopt leaves `_source` to be stored as a value. The
	/// destination slot is the assignment's value.
	std::optional<std::shared_ptr<awst::Expression>> tryEvmCopy(
		solidity::frontend::Expression const& _lhs, ResolvedOperand& _source);
	/// EVM arena memory: whole-variable assignment to an arena-backed memory
	/// local/param/named-return re-points the offset var at the RHS reference
	/// (aliased as on the EVM; only a fresh value is allocated).
	std::optional<std::shared_ptr<awst::Expression>> tryHandleArenaRespill();

	std::optional<std::shared_ptr<awst::Expression>> tryHandleAddressedWrite();

	/// The pinned slot of a storage source whose copy waits for the destination (null: no such source).
	std::shared_ptr<awst::Expression> heldStorageSource();

	/// `ref = rhs` for a memory reference of `_type`: the RHS reference (adopted,
	/// freshly allocated, or spilled) goes to `_bind`, which stores it and
	/// returns the offset now held. Yields the value when the result is used.
	std::shared_ptr<awst::Expression> rebindMemoryReference(
		solidity::frontend::Type const* _type,
		std::function<std::shared_ptr<awst::Expression>(std::shared_ptr<awst::Expression>)> const& _bind);

	/// `arr.push() = v`: scope RHS as the LHS push call's explicit value;
	/// SolArrayMethod folds it into ArrayExtend. Returns ArrayExtend or nullopt.
	std::optional<std::shared_ptr<awst::Expression>> tryHandlePushAssignRewrite(
		solidity::frontend::Token _op);


	/// Compound-assign RHS conversion to the TARGET type (`a op= b` == `a = a op T(b)`; not for a shift,
	/// whose amount keeps its own type): a string literal becomes the bytesN target (right-padded); a
	/// narrower SIGNED rhs is widened to the target's canonical form before the compound compute —
	/// else the target-typed signed-div/mod path sign-extends the divisor from the
	/// wrong (target) width. Shared by every compound site; no-op otherwise.
	std::shared_ptr<awst::Expression> convertCompoundRhs(
		std::shared_ptr<awst::Expression> _value);



};

} // namespace puyasol::builder
