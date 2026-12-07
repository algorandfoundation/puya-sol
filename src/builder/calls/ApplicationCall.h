#pragma once

#include "awst/Node.h"

#include <functional>
#include <utility>

namespace solidity::frontend { class Type; }

namespace puyasol::builder
{
class TypeMapper;

/// Transport after source operands are evaluated. Solidity and Yul share
/// application validation, submission, and the return-data lifetime.
class ApplicationCall
{
public:
	using Expr = std::shared_ptr<awst::Expression>;
	using Statements = std::vector<std::shared_ptr<awst::Statement>>;

	/// Encode already-evaluated, converted formal values for the selected wire.
	/// Source evaluation and implicit conversions belong to the caller.
	static Expr encodeArguments(TypeMapper& types, Expr selector,
		std::vector<solidity::frontend::Type const*> const& parameters,
		std::vector<Expr> values, awst::SourceLocation const& loc, Statements& out);
	/// Append `count` ARC-4 arguments, `item(i)` = (bytes, ARC-4 type; the type is
	/// read only for packed ones), as the router reads them: with more than 15,
	/// the 15th and later travel as one tuple in the last application argument.
	static void appendArc4Arguments(TypeMapper& types, std::vector<Expr>& items, size_t count,
		std::function<std::pair<Expr, awst::WType const*>(size_t)> const& item, awst::SourceLocation const& loc);
	/// `resultUsed` false: the call's return record is captured as a bare
	/// statement (dropUnreadCaptures may remove it) and an empty payload returned.
	/// `exists`: the receiver is an application ApplicationTarget::exists confirmed.
	static Expr submit(TypeMapper& types, Expr receiver, Expr arguments, Expr payment,
		awst::SourceLocation const& loc, Statements& out, bool resultUsed = true, bool exists = false);
	/// A call without arguments to the application `app`, which exists: the callee dispatches receive or
	/// fallback. Behind a payment of `amount` (uint64) to its escrow, none when null. The result is not used.
	static void submitBare(TypeMapper& types, Expr app, Expr amount, awst::SourceLocation const& loc, Statements& out);
	/// submit() behind a payment of `value` to the receiver's escrow (none when null).
	static Expr submitWithValue(TypeMapper& types, Expr receiver, Expr arguments, Expr value,
		awst::SourceLocation const& loc, Statements& out, bool resultUsed = true, bool exists = false);
	/// Program-level: with no root reading the return-data slot, the bare
	/// capture statements of unused results go (their helper with them).
	static void dropUnreadCaptures(std::vector<std::shared_ptr<awst::RootNode>>& roots);
	static Expr submitRaw(TypeMapper& types, Expr receiver, Expr bytes, Expr amount,
		awst::SourceLocation const& loc, Statements& out);
	/// A low-level call: `run(app, amount, body)` submits it to an existing
	/// application; an address without one (an ordinary account, or an
	/// application id with no application) only receives `amount`, as solc's
	/// CALL to an address without code succeeds with no return data. Returns
	/// the return data.
	static Expr submitLowLevel(TypeMapper& types, Expr receiver, Expr amount, awst::SourceLocation const& loc,
		Statements& out, std::function<void(Expr, Expr, Statements&)> const& run);
	/// A low-level call without arguments (`.call{value: amount}("")`, `transfer`, `send`): submitBare() to an
	/// existing application, a payment of `amount` to an address without one. Returns the return data.
	static Expr submitBareLowLevel(TypeMapper& types, Expr receiver, Expr amount, awst::SourceLocation const& loc,
		Statements& out);
	/// Capture an already submitted app call, before another inner transaction
	/// can replace its log. Returns a stable local snapshot of the payload.
	/// Only the ARC4-prefixed return record is data; ordinary events are not.
	static Expr capture(TypeMapper& types, awst::SourceLocation const& loc, Statements& out, bool resultUsed = true);
	static Expr setReturnData(TypeMapper& types, Expr bytes,
		awst::SourceLocation const& loc, Statements& out);
	static Expr returnData(TypeMapper& types, awst::SourceLocation const& loc);
	/// Whether the program reads return data, which only Yul `returndatasize` and `returndatacopy` do: a construct
	/// whose lowering needs no return data of its own (an unlinked library call, a builtin solc runs as a precompile
	/// call) sets it only then.
	static bool returnDataRead(TypeMapper& types);
	/// An application call this program sends, with its OnCompletion.
	static std::shared_ptr<awst::CreateInnerTransaction> callFields(TypeMapper& types, Expr onCompletion,
		awst::SourceLocation const& loc);
	/// Successful EVM termination (Yul return): log `bytes` and halt.
	static void returnRaw(TypeMapper& types, Expr bytes, awst::SourceLocation const& loc, Statements& out);
	/// Preserve short and empty payloads; do not read a fabricated selector.
	static Expr splitPayload(TypeMapper& types, Expr bytes, awst::SourceLocation const& loc);
};

} // namespace puyasol::builder
