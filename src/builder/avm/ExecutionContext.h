#pragma once

/// @file ExecutionContext.h
/// The identity a program executes as: `this` (storage app and its escrow),
/// the code app (immutables), msg.sender and msg.value.
///
/// Programs read the AVM globals directly, except one that runs as a delegate
/// copy (ProgramPlan::runsAsCopy): it reads scratch slots the entry prologue
/// fills from the globals or the caller's verified envelope. Every exit of a
/// delegated run hands the creator and escrow authority back (release()).

#include "awst/Node.h"
#include "builder/types/TargetProfile.h"
#include "AvmLimits.h"

#include <functional>
#include <memory>
#include <string>
#include <vector>

namespace puyasol::builder
{
class TypeMapper;
struct ProgramPlan;

class ExecutionContext
{
public:
	using Expr = std::shared_ptr<awst::Expression>;
	using Statements = std::vector<std::shared_ptr<awst::Statement>>;

	/// Artifact suffix of a delegatable contract's runtime-only program
	/// (ProgramPlan::runtimeOnly), the program its delegate box publishes.
	static constexpr char const* runtimeSuffix = "__runtime";
	/// Box holding the program's own bytes, read by delegate callers.
	static constexpr char const* delegateBoxName = "__cp_$delegate";
	/// Slot storage owns the 32-byte box keys (page boxes): child-program keys avoid that length.
	static constexpr bool isSlotKeyLength(std::size_t length) { return length == 32; }
	/// --delegate-routes: "__cp_r" ++ selector holds the name of the program
	/// box a delegate copy for that selector runs (one of the target's programs).
	static constexpr char const* routeBoxPrefix = "__cp_r";
	/// --reuse-delegate-copies: "__dlgc" ++ itob(code) ++ program box (in the
	/// storage app) holds the id of the copy kept for that target program.
	static constexpr char const* reusedCopyPrefix = "__dlgc";
	/// --reuse-delegate-copies: the number of copies recorded in those slots
	/// (kept in the storage family on purpose; the family check nets them out).
	static constexpr char const* reusedCopyCount = "__dlgcn";
	/// --reentrant-calls: while an app (A or one of its frames) calls out, its frame app of the next depth
	/// (re-entrant calls into it run there) is published in this global.
	static constexpr char const* reentryKey = "__reentry";
	/// --reentrant-calls: an app's call-out count (frames record the one they serve as their session)
	/// and a frame's session; the overlay index box; A's frame apps "__f1".."__f8".
	static constexpr char const* callOutKey = "__out";
	static constexpr char const* sessionKey = "__sess";
	static constexpr char const* overlayIndexBox = "__ovx";
	static constexpr char const* frameKeyPrefix = "__f";
	/// Frame apps per app (depths 1..8): the AVM nests app calls 8 levels below the top-level call, and an app
	/// calling itself (`address(this).call`) is re-entered at every level.
	static constexpr int maxFrameDepth = avm::maxAppCallDepth;
	/// --reentrant-calls: the reserved EVM router case creating the app's frame apps (once, before its
	/// first call-out).
	static inline std::vector<uint8_t> const frameSetupSelector{0xff, 0xff, 0xff, 0xfe};
	/// --reentrant-calls: A's box counting its delegate copies' call-outs (a DELEGATECALL's copy works on A's real
	/// boxes, so each of its call-outs is a session of A's serving frame too: A's session is "__out" + 2^32 x this)
	static constexpr char const* copySessionBox = "__ovsub";
	/// A re-entrant call into storage app A, sent to the frame app serving it: Note "prnt" ++ itob(A). A's
	/// escrow, lent to a frame for a call-out, comes back with Note "prnr" ++ itob(A).
	static constexpr char const* reentryNote = "prnt";
	static constexpr char const* reentryReleaseNote = "prnr";
	/// The delegated call that opens a frame app (DelegateCall::createCopy): the copy halts at once.
	static constexpr char const* reentryHoldArg = "__rent";
	/// Envelope in the delegated call's Note: magic(4) ++ storageApp(8) ++
	/// codeApp(8) ++ sender(32) ++ value(8) ++ callerApp(8) [++ callTag(32)].
	static constexpr char const* envelopeMagic = "pdlg";
	/// Where each field after the magic starts.
	static constexpr int envelopeStorageAppOffset = 4;
	static constexpr int envelopeCodeAppOffset = envelopeStorageAppOffset + 8;
	static constexpr int envelopeSenderOffset = envelopeCodeAppOffset + 8;
	static constexpr int envelopeValueOffset = envelopeSenderOffset + 32;
	static constexpr int envelopeCallerAppOffset = envelopeValueOffset + 8;
	static constexpr int envelopeSize = envelopeCallerAppOffset + 8;
	/// With the caller's transient tag: every DELEGATECALL, and self-calls of
	/// a program that uses transient storage.
	static constexpr int taggedEnvelopeSize = envelopeSize + 32;
	/// Note of the creating call of a delegate copy.
	static constexpr char const* createMagic = "pdlg:new";
	/// Global of a self-calling program (or copy): the copy its self-calls
	/// reuse in this transaction, deleted at its exit (DelegateCall.h).
	static constexpr char const* activeSelfCallKey = "__active_selfcall";
	/// Global marking a delegate copy (set when created with createMagic).
	static constexpr char const* delegateFlagKey = "__dlg";
	/// Bit of a delegate box's needs byte (beside the authorities, bits 0..1): the program derives hashed slots with
	/// sha256 (--storage-hash sha256), not keccak. A caller refuses a target whose bit differs from its own.
	static constexpr uint64_t sha256SlotsBit = 4;
	static constexpr char const* enterName = "__delegate_enter";
	static constexpr char const* releaseName = "__delegate_release";
	static constexpr char const* mainName = "__delegate_main";

	/// uint64 id of the storage (`this`) application.
	static Expr appId(ProgramPlan const&, awst::SourceLocation const&);
	/// uint64 `txn ApplicationID` of the transaction this code runs for (a LogicSig's: the one it approves). A
	/// delegate copy runs for the storage application's transaction.
	static Expr transactionAppId(ProgramPlan const&, awst::SourceLocation const&);
	/// uint64 id of the application whose code runs (immutables live there).
	static Expr codeAppId(ProgramPlan const&, awst::SourceLocation const&);
	/// Escrow of the storage application, typed `type` (account or bytes).
	static Expr appAddress(ProgramPlan const&, awst::WType const* type, awst::SourceLocation const&);
	/// The Solidity value `address(this)`: the storage app's address, 24 zero
	/// bytes ++ its id. Every application has this one Solidity address
	/// (`this`, contract values, an application msg.sender); accounts resolve
	/// it to the escrow (ApplicationTarget::account).
	static Expr thisAddress(ProgramPlan const&, awst::WType const* type, awst::SourceLocation const&);
	/// The native caller account (`txn Sender`; in a copy, the envelope's sender).
	static Expr sender(ProgramPlan const&, awst::SourceLocation const&);
	/// msg.sender before the EVM profile's projection: the caller account, or
	/// the address of the calling application (thisAddress() form). A copy
	/// reads the one its envelope carries.
	static Expr messageSender(TypeMapper&, awst::SourceLocation const&);
	/// uint64 msg.value.
	static Expr callValue(ProgramPlan const&, awst::SourceLocation const&);
	/// callValue as one shared subroutine (`__puyasol_msg_value`) for user code.
	static Expr callValue(TypeMapper&, awst::SourceLocation const&);
	/// uint64 id of the calling application (0 for an account); a copy reads
	/// the envelope's.
	static Expr callerAppId(ProgramPlan const&, awst::SourceLocation const&);
	/// The application call transient storage belongs to (32 bytes): `txn TxID`;
	/// a copy reads its caller's from the envelope in its own Note.
	static Expr callTag(TypeMapper const&, awst::SourceLocation const&);
	/// The call's index box (its tag ++ the word keys it created).
	static constexpr char const* transientIndexKey = "t";
	/// True when `expression` is one of the escrow reads above, or thisAddress().
	static bool isAppAddress(awst::Expression const* expression);

	/// `acct_params_get <field>` of `account`, as `type` (the exists flag dropped).
	static Expr acctParam(char const* field, Expr account, awst::WType const* type, awst::SourceLocation const&);
	/// `acct_params_get AcctAuthAddr` as bytes (zero when not rekeyed).
	static Expr authAddr(Expr account, awst::SourceLocation const&);
	/// app_global_get_ex(app, key) as (value, exists) -> the uint64 value, or 0.
	static Expr globalUintOr0(Expr app, Expr key, awst::SourceLocation const&);
	/// The call asking `app` (a frame app) to hand the escrow lent to it back, sent as `sender`.
	static std::shared_ptr<awst::Statement> releaseRequest(ProgramPlan const&, Expr app, Expr sender,
		awst::SourceLocation const&);
	/// The context envelope a delegate copy verifies (see envelopeMagic).
	/// `sender` is the copy's msg.sender; `value`/`callerApp` override the
	/// inherited msg context (a CALL frame from this contract passes this app).
	/// `tagged` appends callTag (taggedEnvelopeSize).
	static Expr envelope(TypeMapper const&, Expr codeApp, awst::SourceLocation const&, bool tagged,
		Expr sender, Expr value = nullptr, Expr callerApp = nullptr);
	/// True while this program's constructor runs (ScratchLayout::constructingSlot).
	static Expr constructing(TypeMapper&, awst::SourceLocation const&);
	/// Code shared with the constructor runs for it: at creation, or under
	/// constructing() (which __postInit sets when the constructor needs it).
	static Expr underConstruction(TypeMapper&, awst::SourceLocation const&);
	/// __postInit of a self-calling program: mark the constructor as running.
	static std::shared_ptr<awst::Statement> beginConstruction(TypeMapper&, awst::SourceLocation const&);
	/// Delete delegate copy `copy` as the family creator.
	static std::shared_ptr<awst::Statement> deleteCopy(Expr copy, awst::SourceLocation const&);
	/// `acct_params_get AcctTotalAppsCreated` (uint64).
	static Expr appsCreated(Expr account, awst::SourceLocation const&);
	/// `acct_params_get AcctBalance` (uint64): Solidity `address.balance`.
	static Expr balance(Expr account, awst::SourceLocation const&);
	/// The contract's own `address(this).balance` (the storage escrow's): what it can spend, its locked minimum
	/// balance excluded.
	static Expr selfBalance(TypeMapper&, awst::SourceLocation const&);
	/// `account.balance` however the account is spelled: selfBalance() when it
	/// is this contract's own, balance() otherwise.
	static Expr balanceOf(TypeMapper&, Expr account, awst::SourceLocation const&);

	/// Authorities a program's copies use; published before the program in
	/// its delegate box so callers hand over only what is used.
	enum DelegateNeed: unsigned
	{
		/// Sends inner transactions as the storage escrow.
		NeedsEscrow = 1,
		/// Delegates further: creates copies as the family creator.
		NeedsCreator = 2,
	};

	/// `assert(delegated)`: solc's guard on state-changing library functions.
	static std::shared_ptr<awst::Statement> requireDelegated(ProgramPlan const&, awst::SourceLocation const&);
	/// `address(L)` of a deployed library: its app id (libraryId) as an account.
	static Expr libraryAddress(TypeMapper&, std::string const& library, awst::SourceLocation const&);
	/// The app id of deployed library `library`: TMPL_LIB_<L>, linked at deploy time (solc links library addresses
	/// the same way), or, in a program that keeps it (ProgramPlan::libraryIdGlobals), the storage app's global its
	/// creation stored.
	static Expr libraryId(TypeMapper&, std::string const& library, awst::SourceLocation const&);
	/// The global holding a library's app id in a program another contract creates.
	static std::string libraryIdKey(std::string const& library);
	/// A global state key is at most 64 bytes: a longer name keeps its first 31 and takes a digest of the whole,
	/// after a mark no Solidity identifier contains.
	static std::string globalKey(std::string _key);

	/// Inner transactions act as the storage escrow. An application call from
	/// a copy names the storage app first in its Applications, so the callee's
	/// messageSender() can tell the app whose escrow sends.
	static void setSender(TypeMapper&, awst::CreateInnerTransaction&, awst::SourceLocation const&);
	/// --reentrant-calls (delegatable, not a copy): turn this app's AppFamilyBoxAccess on/off around a
	/// window in which a delegate copy works on its boxes (a DELEGATECALL); null otherwise.
	static std::shared_ptr<awst::Statement> familyAccess(TypeMapper&, bool on, awst::SourceLocation const&);
	/// A zero payment from `account()` to itself that rekeys it to `to`.
	static std::shared_ptr<awst::CreateInnerTransaction> rekeyPayment(
		std::function<Expr()> const& account, Expr to, awst::SourceLocation const&);
	/// The ≤4 KiB page at `offset` of the `length`-byte program stored from byte `start` of box `key`, in
	/// application `app`'s boxes (this application's when null).
	static Expr programPage(Expr app, Expr key, Expr offset, Expr length, awst::SourceLocation const&, uint64_t start = 0);
	/// Between itxn_begin and itxn_submit: a loop appending that program's pages to ApprovalProgramPages (the
	/// last one shorter); `each` sees every page first.
	static void appendProgramPages(Expr app, Expr key, Expr length, Statements& out, awst::SourceLocation const&,
		uint64_t start = 0, std::function<void(Expr const&, Statements&)> const& each = {});

	/// Halt successfully (`return 1`), releasing delegated authority first.
	static std::shared_ptr<awst::Statement> approve(TypeMapper&, awst::SourceLocation const&);

	/// --delegatable: move the approval body into `__delegate_main` and wrap
	/// it in the prologue (`__delegate_enter`) and the exit hook (release).
	static void wrapApprovalProgram(TypeMapper&, awst::Contract&);
};

/// msg.value on AVM: the Amount of the immediately preceding group transaction
/// when it is a payment to `_receiver` (default: this application), else 0.
/// Branchless: at group index 0 it reads the app call itself, which fails the
/// type check. uint64; the msg.value intrinsic promotes to biguint (uint256
/// view), the non-payable guards assert it is zero.
inline std::shared_ptr<awst::Expression> makeMsgValueAmount(
	awst::SourceLocation const& _loc, std::shared_ptr<awst::Expression> _receiver = nullptr)
{
	if (!_receiver) _receiver = awst::makeGlobal("CurrentApplicationAddress", awst::WType::bytesType(), _loc);
	auto groupIndex = [&] { return awst::makeTxn("GroupIndex", awst::WType::uint64Type(), _loc); };
	// GroupIndex - (GroupIndex != 0)
	auto previous = awst::makeEvalOnce(awst::makeUInt64BinOp(groupIndex(), awst::UInt64BinaryOperator::Sub,
		awst::makeAsUInt64(awst::makeNumericCompare(groupIndex(), awst::NumericComparison::Ne, awst::makeZero(_loc), _loc),
			_loc), _loc), _loc);
	auto paysReceiver = awst::makeAsUInt64(awst::makeBytesComparison(
		awst::makeGtxns("Receiver", previous, awst::WType::bytesType(), _loc),
		awst::EqualityComparison::Eq, std::move(_receiver), _loc), _loc);
	auto isPayment = awst::makeAsUInt64(awst::makeNumericCompare(
		awst::makeGtxns("TypeEnum", previous, awst::WType::uint64Type(), _loc),
		awst::NumericComparison::Eq, awst::makeOne(_loc), _loc), _loc);
	return awst::makeUInt64BinOp(awst::makeUInt64BinOp(
		awst::makeGtxns("Amount", previous, awst::WType::uint64Type(), _loc), awst::UInt64BinaryOperator::Mult,
		std::move(paysReceiver), _loc), awst::UInt64BinaryOperator::Mult, std::move(isPayment), _loc);
}

} // namespace puyasol::builder
