#pragma once

/// @file ResolvedOperand.h
/// A source operand, lowered once. solc's type says what the expression stands for; the consumer then asks for
/// what it needs: the same object, an address, a slot, coordinates, or the value. The counterpart of
/// ResolvedLValue, the destination.

#include "builder/context/ContractContext.h"
#include "builder/context/MemoryAddress.h"
#include "builder/memory/CalldataReference.h"
#include "builder/storage/slot/EvmSlotLowering.h"

#include <libsolidity/ast/AST.h>

#include <optional>

namespace puyasol::builder
{

class ResolvedOperand
{
public:
	using Expr = std::shared_ptr<awst::Expression>;
	/// What the expression stands for: a value, or a reference to a storage place, to an object in memory or
	/// to calldata.
	enum class Kind { Value, StorageReference, MemoryReference, CalldataReference };

	/// Classifies only: nothing of the operand runs until a request.
	ResolvedOperand(ContractContext& _ctx, Context& _scope, solidity::frontend::Expression const& _source,
		awst::SourceLocation const& _loc);

	Kind kind() const { return m_kind; }
	solidity::frontend::Type const* type() const;
	/// Whether an expression names a place in storage, a state variable or a path from one: not a storage
	/// pointer held in a local, nor a call's result.
	static bool namesStoragePlace(solidity::frontend::Expression const& _source);
	bool namesStoragePlace() const { return namesStoragePlace(m_source); }
	/// A storage aggregate given by its place. Where solc converts or copies an operand after the operands beside
	/// it ran, such an operand stays the slot it names until then (heldSlot).
	static bool namesStorageAggregate(solidity::frontend::Expression const& _source);

	// The requests. Each lowers the operand into the current effect frame (ContractContext::lowerOperand
	// captures the effects for a consumer that places them). An operand is lowered once: the requests that
	// always lower take it as an rvalue, and a second lowering is an internal error.

	/// Preserve identity: the address of the object in memory the operand refers to, held where the operand
	/// ran. nullopt when there is no such object (a memory aggregate carried as one AWST value, a fresh value,
	/// a source that is not in memory): nothing ran, and another request may follow.
	std::optional<MemoryAddress> sameObject();
	/// Obtain an address: of the same object when there is one, else of an object of type `_as` created in
	/// memory for the operand's value (MemoryOperand::buildMemoryReference). `_copy`: the consumer gets an
	/// object of its own (an ABI boundary). `_fresh`: receives the value instead when it is fresh and nothing
	/// was created for it.
	MemoryAddress address(solidity::frontend::Type const* _as, bool _copy = false, Expr* _fresh = nullptr) &&;
	/// A memory operand that its consumer reads once every operand beside it ran: its address, held. A
	/// `bytes`/`string` value without an object is given one; any other value without one is fresh, which no
	/// later operand can reach: null, nothing ran, and it is taken by value.
	Expr captured();
	/// The slot of the place in storage the operand names: resolving runs what the path runs and reads
	/// nothing. `_held`: in a local where the operand ran, for a consumer that reads the place later. null:
	/// already reported.
	Expr slot(bool _held) &&;
	/// The place in storage itself (EvmSlotLowering::Addr), its slot held as `_held` says. nullopt: already
	/// reported.
	std::optional<EvmSlotLowering::Addr> place(bool _held = true) &&;
	/// A storage aggregate names its slot where it is evaluated, and its contents are copied where solc
	/// converts the operand, which can be after the consumer's other operands ran. The slot, held, for a
	/// consumer that copies then; null when the operand does not name a storage aggregate: nothing ran.
	Expr heldSlot();
	/// The source of a copy into a storage destination of type `_target` that does not pass through one AVM
	/// value (EvmSlotLowering::copyFrom): the place a storage operand names when it is an aggregate, which is
	/// always copied in place; the object a memory operand refers to, or the object it is built as when it may
	/// not fit one value. nullopt: the operand is stored as a value, and nothing ran.
	std::optional<EvmSlotLowering::CopySource> copySource(solidity::frontend::Type const* _target);
	/// The coordinates of a calldata reference; nullopt when the operand kept none.
	std::optional<CalldataReference> coordinates() &&;
	/// Materialize: the value, in the native AWST type of the operand's solc type; of a storage reference,
	/// its slot handle.
	Expr value() &&;

private:
	ContractContext& m_ctx;
	Context& m_scope;
	solidity::frontend::Expression const& m_source;
	awst::SourceLocation m_loc;
	Kind m_kind;
	bool m_lowered = false;
};

} // namespace puyasol::builder
