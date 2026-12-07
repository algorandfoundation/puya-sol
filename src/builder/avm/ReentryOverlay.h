#pragma once

/// @file ReentryOverlay.h
/// --reentrant-calls: re-entrant calls (A -> B -> A -> C -> A ...) without the AVM's re-entry ban or its
/// family-reentrancy guard on box writes.
///
/// A re-entered app A runs each nested frame in a frame app of its own code, one per depth: A itself is
/// depth 0, F1..F8 the deeper ones (created by A's frame-setup calls, ids in A's "__f1".."__f8"). An app
/// that calls out points its "__reentry" global at the frame app of the next depth and counts the call-out
/// in "__out"; a caller of A follows that chain to the first app not calling out.
///
/// A frame never writes another app's boxes. Its storage writes go to copies in its OWN boxes (copy on
/// first write, tombstones for deletions), listed in its "__ovx" index box (a 64-byte bit filter of the listed
/// names, then the entries: a lookup of a box the frame does not hold, the usual case, reads one bit); its
/// reads resolve each box through its own index, then the frames above it (nearest first), then A's real
/// boxes - reads of other apps' boxes need only AppForeignBoxReads. When an app's call-out returns it merges
/// the frame below it (A into its real boxes, a frame into its own overlay). A frame whose session ("__sess",
/// the call-out of the app above it that it serves) is stale drops its old copies on entry.
///
/// A DELEGATECALL's copy of A (multicall) works on A's real boxes and keeps no frame: calls back into A during
/// its call-out run in A's serving frame. Each call-out of the copy is a session of that frame too (A's box
/// "__ovsub" counts them; A's session is "__out" + 2^32 x "__ovsub"): the copy starts one before calling out
/// (the frame drops copies older than the copy's writes) and, when the call-out returns, merges the frame into A's
/// real boxes (the copy reads them next) and starts another (A's own merge must not apply them again).
///
/// Frames send as themselves and name A first in Applications; a callee takes such a caller in A's family
/// as A (ExecutionContext msg.sender). Native payments out of A from a frame leave A's escrow, lent to the
/// frame for the call-out (lendEscrow); into A, msg.value is a payment to A's escrow. Prototype limits:
/// depth 8 (the AVM's app-call nesting, maxFrameDepth), overlaid boxes up to 4096 bytes.

#include "awst/Node.h"

#include <string>
#include <vector>

namespace puyasol::builder
{
class TypeMapper;

class ReentryOverlay
{
public:
	using Expr = std::shared_ptr<awst::Expression>;
	using Statements = std::vector<std::shared_ptr<awst::Statement>>;

	/// A storage box operation (`box_<op>` name, the storage key first in `args`) inside a frame program:
	/// resolved through the overlay chain (reads) or copied on write into the frame's own boxes.
	static Expr boxOp(TypeMapper& types, std::string const& op, awst::WType const* type, std::vector<Expr> args,
		awst::SourceLocation const& loc);

	/// Before an app call: point "__reentry" at the next frame app and count the call-out. Returns the next
	/// frame's id for endCallOut.
	static Expr beginCallOut(TypeMapper& types, awst::SourceLocation const& loc, Statements& out);
	/// The frame setup (router case ExecutionContext::frameSetupSelector): A creates its next missing frame app
	/// (a delegate copy of its own code, funded for its overlay boxes), one per call; once all exist, nothing.
	static void setupFrames(TypeMapper& types, awst::SourceLocation const& loc, Statements& out);
	/// Native ETH in frames: whoever holds A's escrow (A, a delegate copy of A, a frame) lends it to the frame a
	/// call-out may re-enter (the next frame; for a copy, A's current one): the call-out of A or a copy rekeys the
	/// escrow on itself, a frame sends a rekey first. Returns the frame lent to (0: none).
	static Expr lendEscrow(TypeMapper& types, Expr next, awst::CreateInnerTransaction& callOut,
		awst::CreateInnerTransaction* payment, awst::SourceLocation const& loc, Statements& out);
	/// After the call-out: the frame lent to rekeys A's escrow back (A asks as its family creator, which it
	/// controls: it cannot send from the lent escrow; a copy or frame asks as itself).
	static void reclaimEscrow(TypeMapper& types, Expr lent, awst::SourceLocation const& loc, Statements& out);
	/// The frame side (Note "prnr" ++ itob(A)): rekey A's escrow to the calling app of A's family.
	static void releaseEscrow(TypeMapper& types, awst::SourceLocation const& loc, awst::Block& out);
	/// After it: merge that frame's overlay (when it served this call-out) and clear "__reentry".
	static void endCallOut(TypeMapper& types, Expr frame, awst::SourceLocation const& loc, Statements& out);


	/// The frame prologue (a re-entrant call, Note "prnt" ++ itob(A)): check the chain from A reaches this
	/// app, record the chain and depth, drop stale copies, open the overlay for reading.
	static void enterFrame(TypeMapper& types, Expr storageApp, awst::SourceLocation const& loc, awst::Block& body);

	/// What `account` (A's escrow) can send, as A running the call itself would read it: in a frame, the deposits
	/// of the storage this frame and the frames above it will merge into A are locked already (and those their
	/// deletions will free are not), and so is what their copies need above the frames' own balances (__ov_settle);
	/// outside a frame, ExecutionContext::spendableBalance.
	static Expr frameSpendable(TypeMapper& types, Expr account, awst::SourceLocation const& loc);

	/// A program whose frames hold copies (it has __ov_settle) settles their deposits at every successful exit: the
	/// approval program's returns, then each halt.
	static void finishProgram(std::vector<std::shared_ptr<awst::RootNode>>& roots);
};

} // namespace puyasol::builder
