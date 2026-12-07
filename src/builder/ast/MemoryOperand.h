#pragma once

/// @file MemoryOperand.h
/// An expression of a memory reference type as an operand: resolving an access chain to its arena offset,
/// preserving or allocating a reference. Shared by index/member access, assignment and call boundaries. The
/// copies and reads of an object by offset are memory/MemoryReference.

#include "builder/context/ContractContext.h"

#include <libsolidity/ast/AST.h>
#include <libsolidity/ast/Types.h>

namespace puyasol::builder
{

class MemoryOperand
{
public:
	/// The expression under conversions between reference types (`string(new bytes(n))`).
	static solidity::frontend::Expression const& unconverted(solidity::frontend::Expression const& _value);

	/// Whether `_node` refers to an object in the arena: an access chain (`a`, `a[i]`, `p.field[i][j]`, `p.f.x`)
	/// rooted at a memory variable held by pointer, or an expression that gives such an object's pointer (an
	/// allocation or construction built in the arena, a call whose function returns a reference, an assignment
	/// that rebinds one, a conditional of those). Decided from the expression, its types and the scope's
	/// bindings: nothing is lowered, so a consumer that gets `false` lowers the expression once, as a value.
	static bool refersToObject(ContractContext& _ctx, Context& _scope, solidity::frontend::Expression const& _node);

	/// The accumulated uint64 byte offset of the object `_node` refers to (base + Σ index*stride + field
	/// offsets); nullptr, with nothing lowered, when it refers to none (refersToObject).
	static std::shared_ptr<awst::Expression> resolveArenaOffset(
		ContractContext& _ctx, Context& _scope,
		solidity::frontend::Expression const& _node,
		awst::SourceLocation const& _loc, bool _followReference = true);

	/// Optional reference together with its scoped address-evaluation effects.
	/// Failure publishes no effects, so a fresh-value fallback evaluates the
	/// source only once. Modifier parameters use this same physical resolver.
	static std::optional<ContractContext::LoweredExpression> resolveArenaReference(
		ContractContext& _ctx, Context& _scope,
		solidity::frontend::Expression const& _node, awst::SourceLocation const& _loc);

	/// The pointer of the memory object `_node` refers to, held in a local where the expression ran: the
	/// consumer reads the object later, whatever is evaluated in between. nullptr when `_node` is not a
	/// reference to an object in the arena; nothing is emitted then.
	static std::shared_ptr<awst::Expression> holdReference(
		ContractContext& _ctx, Context& _scope,
		solidity::frontend::Expression const& _node, awst::SourceLocation const& _loc);

	/// Whether `source` is a struct constructor that is built in the arena where it stands: it keeps the
	/// references it is given, so a write through it reaches their objects (resolveArenaOffset gives its offset).
	static bool constructsObject(ContractContext& ctx, solidity::frontend::Expression const& source);

	/// The memory operand `source` as a reference: the one way a consumer gets it. An existing object is its
	/// pointer; an object that may not fit one AVM value (mayExceedOneValue) is created in the arena; any other
	/// is built as a value and copied there. ABI boundaries (`copy`) give the callee an object of its own.
	static std::shared_ptr<awst::Expression> buildMemoryReference(
		ContractContext& ctx, Context& scope, solidity::frontend::Expression const& source,
		solidity::frontend::Type const* type, awst::SourceLocation const& loc, bool copy = false,
		std::shared_ptr<awst::Expression>* freshValue = nullptr);

private:
	/// resolveArenaOffset of an expression that refers to an object.
	static std::shared_ptr<awst::Expression> objectOffset(
		ContractContext& _ctx, Context& _scope,
		solidity::frontend::Expression const& _node,
		awst::SourceLocation const& _loc, bool _followReference = true);
};

} // namespace puyasol::builder
