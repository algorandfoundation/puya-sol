#pragma once

/// @file DelegateCall.h
/// `address.delegatecall(data)` under --delegatable: run the target's code
/// against this execution context (storage app, escrow, msg.sender,
/// msg.value) through a transient copy of the target's program.
///
///  1. Read the target's "__cp_$delegate" box (the needs byte, then its runtime-only program).
///  2. Create copy D from it, sent by the family creator, so D shares this
///     storage app's creator and reaches its boxes (AppFamilyBoxAccess).
///  3. The creator rekeys to D in an inner transaction of its own; then the
///     storage escrow calls D with RekeyTo = D and the context envelope in its
///     Note (each authority goes over only when the call can use it). D
///     verifies both authorities, runs, and rekeys both back to its caller on
///     every exit.
///  4. Assert both authorities came back, then delete D.

#include "awst/Node.h"

#include <optional>

namespace puyasol::builder
{
class TypeMapper;

class DelegateCall
{
public:
	using Expr = std::shared_ptr<awst::Expression>;
	using Statements = std::vector<std::shared_ptr<awst::Statement>>;

	/// The msg context of a CALL through a copy (an external self-call):
	/// msg.sender is this contract, msg.value the call's uint64 value.
	/// Without one the copy inherits the caller's (DELEGATECALL).
	struct Frame
	{
		Expr value;
		/// ExecutionContext::DelegateNeed bits this call can use (a typed
		/// self-call knows its callee); the copy is handed only these.
		unsigned needs = 3;
	};

	/// `target` is a uint64 application id, `arguments` the ApplicationArgs
	/// tuple. Returns the callee's return bytes (also published as return data).
	/// `sendArguments` (null: always) decides at run time whether the call
	/// carries its arguments or is bare.
	static Expr submit(TypeMapper& types, Expr target, Expr arguments,
		awst::SourceLocation const& loc, Statements& out, std::optional<Frame> frame = std::nullopt,
		Expr sendArguments = nullptr);
	/// submit() with raw calldata; empty at run time, a bare call.
	static Expr submitRaw(TypeMapper& types, Expr target, Expr payload,
		awst::SourceLocation const& loc, Statements& out, std::optional<Frame> frame = std::nullopt);
	/// A typed CALL to this contract: as on EVM, a value above the balance or
	/// no return data for declared results (the callee ended with Yul
	/// `return(0, 0)`) reverts.
	static Expr submitSelf(TypeMapper& types, Expr arguments, Frame frame, bool hasReturns,
		awst::SourceLocation const& loc, Statements& out);
	/// No value, or the constant 0: a CALL needing no balance check.
	static bool isZeroValue(Expr const& value);

	/// --reentrant-calls: a new delegate copy of this app's own code (created as for a DELEGATECALL, kept),
	/// which ReentryOverlay::setupFrames records as a frame app: its id.
	static Expr createCopy(TypeMapper& types, awst::SourceLocation const& loc, Statements& out);
};

} // namespace puyasol::builder
