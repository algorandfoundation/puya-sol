#pragma once

#include "builder/ast/SolFunctionCall.h"
#include "builder/storage/slot/EvmSlotLowering.h"

#include <functional>

namespace puyasol::builder
{

/// array.push(val), array.push(), and array.pop().
/// Solc storage arrays lowered through slot, box or mutable-value carriers.
class SolArrayMethod: public SolFunctionCall
{
public:
	using SolFunctionCall::SolFunctionCall;
	std::shared_ptr<awst::Expression> toAwst();
	/// `arr.push() = v`: the push of `_value` (converted by the assignment's solc types), as `arr.push(v)`.
	std::shared_ptr<awst::Expression> toAwstAssigning(std::shared_ptr<awst::Expression> _value)
	{
		m_assigned = std::move(_value);
		return toAwst();
	}

	/// Take the next element of the dynamic storage array whose length is at `_root` (a pinned slot): read the
	/// length into the temporary `_hold` makes, state solc's bound (the IR pipeline panics 0x41 from 2^64
	/// elements, the legacy one has none), address the element, store the length + 1, then let `_write` queue
	/// the element's first write (solc's order). Every `push` form takes its element here. Null when `_write`
	/// failed.
	using Expr = std::shared_ptr<awst::Expression>;
	static std::optional<EvmSlotLowering::Addr> takeNextElement(
		ContractContext& _ctx, EvmSlotLowering& _low, Expr const& _root,
		solidity::frontend::Type const* _elementType, awst::SourceLocation const& _loc,
		std::function<Expr(Expr)> const& _hold, std::function<bool(EvmSlotLowering::Addr&)> const& _write = {});

	/// The storage bytes a `push` / `pop` acts on: `_base`, or the state variable under a `bytes(...)` conversion.
	static solidity::frontend::Expression const& bytesBase(solidity::frontend::Expression const& _base);

private:
	/// The value of `push() = v`, taken by the push before its base lowers.
	std::shared_ptr<awst::Expression> m_assigned;
	/// Typed source conversion followed by the selected element encoding.
	/// `assigned` is the `push() = v` value, taken before the base lowers.
	std::shared_ptr<awst::Expression> buildPushValue(
		solidity::frontend::Type const* elementType, std::shared_ptr<awst::Expression> assigned);
	/// Takes `push() = v`'s value before the base lowers: a nested
	/// `a.push().push() = v` must not hand it to the inner push.
	std::shared_ptr<awst::Expression> takeAssignedPushValue(bool push);
	// ── toAwst base-shape rungs (SolArrayMethod.cpp) ────────────────────
	std::shared_ptr<awst::Expression> buildBytesPushPop(
		bool push,
		solidity::frontend::Expression const& baseExpr,
		solidity::frontend::ArrayType const& array);
	std::shared_ptr<awst::Expression> buildStorageArrayPushPop(
		bool push,
		solidity::frontend::Expression const& baseExpr,
		solidity::frontend::ArrayType const* arrT);
};

} // namespace puyasol::builder
