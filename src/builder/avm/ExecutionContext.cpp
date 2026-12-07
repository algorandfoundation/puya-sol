#include "builder/avm/ReentryOverlay.h"
#include "builder/avm/ExecutionContext.h"
#include "builder/avm/BuildArtifacts.h"
#include "builder/types/TypeMapper.h"
#include "builder/solc/SourceAnalysis.h"
#include "AvmLimits.h"

#include <libsolutil/picosha2.h>

#include <algorithm>

namespace puyasol::builder
{

namespace
{
using Expr = ExecutionContext::Expr;

Expr load(int slot, awst::WType const* type, awst::SourceLocation const& loc)
{
	return awst::makeIntrinsicCall("load", type, loc, {slot});
}

bool isLoad(awst::Expression const* expression, int slot)
{
	auto const* call = dynamic_cast<awst::IntrinsicCall const*>(expression);
	if (!call || call->opCode != "load" || call->immediates.empty()) return false;
	auto const* immediate = std::get_if<int>(&call->immediates.front());
	return immediate && *immediate == slot;
}

bool isGlobal(awst::Expression const* expression, std::string const& field)
{
	auto const* call = dynamic_cast<awst::IntrinsicCall const*>(expression);
	if (!call || call->opCode != "global" || call->immediates.empty()) return false;
	auto const* name = std::get_if<std::string>(&call->immediates.front());
	return name && *name == field;
}

bool isZero24(awst::Expression const* expression)
{
	if (auto const* constant = dynamic_cast<awst::BytesConstant const*>(expression))
		return constant->value == std::vector<uint8_t>(24, 0);
	auto const* call = dynamic_cast<awst::IntrinsicCall const*>(expression);
	if (!call || call->opCode != "bzero" || call->stackArgs.size() != 1) return false;
	auto const* count = dynamic_cast<awst::IntegerConstant const*>(call->stackArgs[0].get());
	return count && count->value == "24";
}

/// thisAddress()'s form: bytes(24) ++ itob(app id), the id read from the
/// context (a copy) or the global (the deployed program). Returns that id
/// expression.
awst::Expression const* thisApplicationAddressId(awst::Expression const* expression)
{
	if (auto const* cast = dynamic_cast<awst::ReinterpretCast const*>(expression)) expression = cast->expr.get();
	auto const* concat = dynamic_cast<awst::IntrinsicCall const*>(expression);
	if (!concat || concat->opCode != "concat" || concat->stackArgs.size() != 2
		|| !isZero24(concat->stackArgs[0].get())) return nullptr;
	auto const* id = dynamic_cast<awst::IntrinsicCall const*>(concat->stackArgs[1].get());
	if (!id || id->opCode != "itob" || id->stackArgs.size() != 1) return nullptr;
	auto const* value = id->stackArgs[0].get();
	return isLoad(value, ScratchLayout::contextAppSlot) || isGlobal(value, "CurrentApplicationID") ? value : nullptr;
}

Expr u64(uint64_t value, awst::SourceLocation const& loc) { return awst::makeIntegerConstant(value, loc); }

Expr globalBytes(char const* field, awst::SourceLocation const& loc)
{
	return awst::makeGlobal(field, awst::WType::bytesType(), loc);
}

/// `<opcode> <field>` of `operand`, as `type` (the exists flag dropped).
Expr paramsGet(char const* opcode, char const* field, Expr operand, awst::WType const* type, awst::SourceLocation const& loc)
{
	auto get = awst::makeIntrinsicCall(opcode, awst::withFlag(type == awst::WType::uint64Type() ? type : awst::WType::bytesType()), loc,
		{std::string(field)});
	get->stackArgs.push_back(std::move(operand));
	return awst::makeTupleItem(std::move(get), 0, type, loc);
}

Expr appParam(char const* field, Expr app, awst::SourceLocation const& loc)
{
	return paramsGet("app_params_get", field, std::move(app), awst::WType::bytesType(), loc);
}

Expr bytesEq(Expr a, Expr b, awst::SourceLocation const& loc)
{
	return awst::makeBytesComparison(std::move(a), awst::EqualityComparison::Eq, std::move(b), loc);
}

Expr u64Eq(Expr a, Expr b, awst::SourceLocation const& loc)
{
	return awst::makeNumericCompare(std::move(a), awst::NumericComparison::Eq, std::move(b), loc);
}

/// The Note is `magic` ++ an 8-byte app id (a re-entry protocol call).
Expr noteIs(char const* magic, awst::SourceLocation const& loc)
{
	auto note = [&] { return awst::makeTxn("Note", awst::WType::bytesType(), loc); };
	return awst::makeBoolBinOp(u64Eq(awst::makeLen(note(), loc), u64(12, loc), loc), awst::BinaryBooleanOperator::And,
		bytesEq(awst::makeExtract(note(), 0, 4, loc), awst::makeUtf8BytesConstant(magic, loc), loc), loc);
}

Expr delegateFlag(awst::SourceLocation const& loc)
{
	return awst::makeIntrinsicCall("app_global_get", awst::WType::uint64Type(), loc, {},
		{awst::makeUtf8BytesConstant(ExecutionContext::delegateFlagKey, loc)});
}

/// msg.sender of this app call (`__puyasol_msg_sender`): an app sends as its escrow; a delegate copy as its
/// storage app's escrow, naming that app first in Applications (setSender); else an account.
Expr callerIdentity(TypeMapper& types, awst::SourceLocation const& loc)
{
	auto const& profile = types.profile();
	auto const* account = awst::WType::accountType();
	auto id = outlinedHelper(types.artifacts(), "environment:msg.sender.app",
		[] { return std::string("__puyasol_msg_sender"); }, {}, account, false, loc, [&](awst::Block& body) {
			auto u64Var = [&](char const* name) { return awst::makeVarExpression(name, awst::WType::uint64Type(), loc); };
			auto set = [&](awst::Block& block, Expr target, Expr value) {
				block.body.push_back(awst::makeAssignmentStatement(std::move(target), std::move(value), loc));
			};
			auto txnSender = [&] { return awst::makeTxn("Sender", awst::WType::bytesType(), loc); };
			auto caller = [&] { return awst::makeGlobal("CallerApplicationID", awst::WType::uint64Type(), loc); };
			auto hasNamed = [&] { return awst::makeNumericCompare(awst::makeTxn("NumApplications", awst::WType::uint64Type(), loc),
				awst::NumericComparison::Ne, u64(0, loc), loc); };
			auto named = [&] { return awst::makeIntrinsicCall("txna", awst::WType::uint64Type(), loc, {std::string("Applications"), 1}); };
			auto address = [&](Expr id) { return awst::makeAsAccount(awst::makeUInt64Word(std::move(id), loc), loc); };
			auto give = [&](awst::Block& block, Expr value) {
				block.body.push_back(awst::makeReturnStatement(std::move(value), loc));
			};
			auto x = u64Var("__sender_app");
			// An app sends as its escrow ...
			auto own = awst::makeBlock(loc);
			// Whether the caller is a frame depends on how the caller was built, not this program: a program built
			// with --reentrant-calls is called by the frames of delegatable apps whatever its own build, so it checks.
			if (profile.reentrantCalls)
			{
				// ... a re-entry frame of X sends as itself and names X first in Applications: it is X when X
				// registered it ("__f1".."__f8", ReentryOverlay::setupFrames).
				auto frame = u64Var("__sender_frame");
				auto search = awst::makeBlock(loc);
				set(*search, x, named());
				set(*search, frame, u64('1', loc));
				auto key = awst::makeConcat(awst::makeUtf8BytesConstant(ExecutionContext::frameKeyPrefix, loc),
					awst::makeExtract(awst::makeItob(frame, loc), 7, 1, loc), loc);
				auto registered = awst::makeTupleItem(awst::makeIntrinsicCall("app_global_get_ex",
					awst::withFlag(awst::WType::uint64Type()), loc, {}, {x, std::move(key)}), 0, awst::WType::uint64Type(), loc);
				auto isX = awst::makeBlock(loc);
				give(*isX, address(x));
				auto step = awst::makeBlock(loc);
				step->body.push_back(awst::makeIfElse(u64Eq(std::move(registered), caller(), loc), std::move(isX), nullptr, loc));
				set(*step, frame, awst::makeUInt64BinOp(frame, awst::UInt64BinaryOperator::Add, u64(1, loc), loc));
				// An application that does not exist has no frames: skip the search.
				auto exists = awst::makeTupleItem(awst::makeAppParamsGet("AppCreator", x,
					awst::withFlag(awst::WType::bytesType()), loc), 1, awst::WType::boolType(), loc);
				search->body.push_back(awst::makeIfElse(std::move(exists), awst::makeBlock(loc, {awst::makeWhileLoop(
					awst::makeNumericCompare(frame, awst::NumericComparison::Lte,
						u64('0' + ExecutionContext::maxFrameDepth, loc), loc), std::move(step), loc)}), nullptr, loc));
				own->body.push_back(awst::makeIfElse(hasNamed(), std::move(search), nullptr, loc));
			}
			give(*own, address(caller()));
			auto fromApp = awst::makeBlock(loc);
			fromApp->body.push_back(awst::makeIfElse(bytesEq(txnSender(), globalBytes("CallerApplicationAddress", loc), loc),
				std::move(own), nullptr, loc));
			// ... or, from a delegate copy, as the storage app's escrow.
			auto escrow = awst::makeVarExpression(awst::generatedName("__sender_escrow"), awst::withFlag(awst::WType::bytesType()), loc);
			auto viaCopy = awst::makeBlock(loc);
			set(*viaCopy, x, named());
			set(*viaCopy, escrow, awst::makeAppParamsGet("AppAddress", x, escrow->wtype, loc));
			auto storage = awst::makeBlock(loc);
			give(*storage, address(x));
			viaCopy->body.push_back(awst::makeIfElse(awst::makeBoolBinOp(
				awst::makeTupleItem(escrow, 1, awst::WType::boolType(), loc), awst::BinaryBooleanOperator::And,
				bytesEq(awst::makeTupleItem(escrow, 0, awst::WType::bytesType(), loc), txnSender(), loc), loc),
				std::move(storage), nullptr, loc));
			fromApp->body.push_back(awst::makeIfElse(hasNamed(), std::move(viaCopy), nullptr, loc));
			body.body.push_back(awst::makeIfElse(awst::makeNumericCompare(caller(), awst::NumericComparison::Ne,
				u64(0, loc), loc), std::move(fromApp), nullptr, loc));
			give(body, awst::makeTxn("Sender", account, loc));
		});
	return awst::makeSubroutineCall(awst::SubroutineID{id}, account, loc);
}

std::shared_ptr<awst::Statement> store(int slot, Expr value, awst::SourceLocation const& loc)
{
	return awst::makeExpressionStatement(awst::makeStoreSlot(slot, std::move(value), loc), loc);
}

/// The prologue: a verified envelope in a delegate copy, a delegate copy's
/// own creation/deletion, or the ordinary context.
awst::ContractMethod enterMethod(std::string const& cref, bool runtimeOnly, bool asCopy, bool tagged,
	TypeMapper& types, awst::SourceLocation const& loc)
{
	bool const reentrant = types.profile().reentrantCalls;
	awst::ContractMethod method(cref, ExecutionContext::enterName, awst::WType::voidType(), {}, loc);
	auto& body = method.body->body;
	auto note = [&] { return awst::makeTxn("Note", awst::WType::bytesType(), loc); };
	auto field = [&](int offset, int length) { return awst::makeExtract(note(), offset, length, loc); };
	auto appId = [&] { return awst::makeTxn("ApplicationID", awst::WType::uint64Type(), loc); };
	auto onCompletionIs = [&](awst::OnCompletionAction action) {
		return u64Eq(awst::makeTxn("OnCompletion", awst::WType::uint64Type(), loc),
			awst::makeOnCompletionConstant(action, loc), loc);
	};
	auto senderBytes = [&] { return awst::makeTxn("Sender", awst::WType::bytesType(), loc); };
	auto self = [&] { return globalBytes("CurrentApplicationAddress", loc); };
	auto creator = [&] { return globalBytes("CreatorAddress", loc); };
	auto check = [&](awst::Block& block, Expr condition, char const* message) {
		block.body.push_back(awst::makeAssertStatement(std::move(condition), loc, message));
	};

	// A program that never runs as a copy (TargetProfile::runsAsCopy) reads
	// its context from the globals: only the creation setup remains.
	if (asCopy)
	{
	// Delegated call: storage/escrow/sender/value from the Note. Only the
	// storage app sends as its escrow, and only it can create a copy in its
	// family (the creator is rekeyed to it), so these two checks authenticate.
	// Authorities it handed over come back in __delegate_release.
	auto delegated = awst::makeBlock(loc);
	check(*delegated, onCompletionIs(awst::OnCompletionAction::NoOp), "delegated call must be NoOp");
	// The runtime-only program never runs deployed (its create path rejects):
	// every app running it is a copy. A full program marks its copies.
	if (!runtimeOnly)
		check(*delegated, u64Eq(delegateFlag(loc), u64(1, loc), loc), "not a delegate copy");
	auto storageApp = awst::makeBtoi(field(ExecutionContext::envelopeStorageAppOffset, 8), loc);
	delegated->body.push_back(store(ScratchLayout::contextAppSlot, storageApp, loc));
	auto stored = [&] { return load(ScratchLayout::contextAppSlot, awst::WType::uint64Type(), loc); };
	check(*delegated, bytesEq(appParam("AppAddress", stored(), loc), senderBytes(), loc),
		"delegated call must come from the storage app escrow");
	check(*delegated, bytesEq(appParam("AppCreator", stored(), loc), creator(), loc),
		"delegate copy is outside the storage app family");
	delegated->body.push_back(store(ScratchLayout::contextCodeAppSlot,
		awst::makeBtoi(field(ExecutionContext::envelopeCodeAppOffset, 8), loc), loc));
	delegated->body.push_back(store(ScratchLayout::contextAddressSlot, senderBytes(), loc));
	delegated->body.push_back(store(ScratchLayout::contextSenderSlot,
		field(ExecutionContext::envelopeSenderOffset, 32), loc));
	delegated->body.push_back(store(ScratchLayout::contextValueSlot,
		awst::makeBtoi(field(ExecutionContext::envelopeValueOffset, 8), loc), loc));
	delegated->body.push_back(store(ScratchLayout::contextCallerAppSlot,
		awst::makeBtoi(field(ExecutionContext::envelopeCallerAppOffset, 8), loc), loc));
	if (reentrant)
	{
		// --reentrant-calls: the hold call opening a frame app (DelegateCall::createCopy): it hands nothing over;
		// halt before the release.
		auto hold = awst::makeBlock(loc, {awst::makeReturnTrue(loc)});
		delegated->body.push_back(awst::makeIfElse(awst::makeBoolBinOp(
			u64Eq(awst::makeTxn("NumAppArgs", awst::WType::uint64Type(), loc), u64(1, loc), loc),
			awst::BinaryBooleanOperator::And,
			bytesEq(awst::makeAppArg(0, loc), awst::makeUtf8BytesConstant(ExecutionContext::reentryHoldArg, loc), loc),
			loc), std::move(hold), nullptr, loc));
	}
	delegated->body.push_back(awst::makeReturnStatement(nullptr, loc));
	// The sender and creator checks authenticate the envelope, not its length:
	// a copy of a transient-using program needs the tag (callTag); any other
	// takes a DELEGATECALL's tagged envelope too.
	auto isEnvelope = awst::makeBoolBinOp(tagged
		? u64Eq(awst::makeLen(note(), loc), u64(ExecutionContext::taggedEnvelopeSize, loc), loc)
		: Expr(awst::makeNumericCompare(awst::makeLen(note(), loc), awst::NumericComparison::Gte,
			u64(ExecutionContext::envelopeSize, loc), loc)),
		awst::BinaryBooleanOperator::And,
		bytesEq(field(0, 4), awst::makeUtf8BytesConstant(ExecutionContext::envelopeMagic, loc), loc), loc);
	body.push_back(awst::makeIfElse(awst::makeBoolBinOp(std::move(isEnvelope), awst::BinaryBooleanOperator::And,
		awst::makeNumericCompare(appId(), awst::NumericComparison::Ne, u64(0, loc), loc), loc),
		std::move(delegated), nullptr, loc));

	if (reentrant)
	{
		auto tagged = [&](char const* magic) {
			return awst::makeBoolBinOp(noteIs(magic, loc), awst::BinaryBooleanOperator::And,
				awst::makeNumericCompare(appId(), awst::NumericComparison::Ne, u64(0, loc), loc), loc);
		};
		auto target = [&] { return awst::makeBtoi(field(4, 8), loc); };
		// A re-entrant call: storage app A (or a frame of A) is calling out and this frame app serves the next
		// depth; anyone calling A meanwhile is routed here and runs A's code as A (an ordinary CALL: msg.sender is
		// the caller).
		auto reenter = awst::makeBlock(loc);
		check(*reenter, onCompletionIs(awst::OnCompletionAction::NoOp), "re-entrant call must be NoOp");
		reenter->body.push_back(store(ScratchLayout::contextAppSlot, target(), loc));
		auto stored = [&] { return load(ScratchLayout::contextAppSlot, awst::WType::uint64Type(), loc); };
		ReentryOverlay::enterFrame(types, stored(), loc, *reenter);
		check(*reenter, bytesEq(appParam("AppCreator", stored(), loc), creator(), loc),
			"re-entry copy is outside the app's family");
		reenter->body.push_back(store(ScratchLayout::contextCodeAppSlot, stored(), loc));
		reenter->body.push_back(store(ScratchLayout::contextAddressSlot, appParam("AppAddress", stored(), loc), loc));
		reenter->body.push_back(store(ScratchLayout::contextSenderSlot, callerIdentity(types, loc), loc));
		// msg.value: a payment to A's escrow right before the call (payments into A work at any depth)
		reenter->body.push_back(store(ScratchLayout::contextValueSlot,
			makeMsgValueAmount(loc, appParam("AppAddress", stored(), loc)), loc));
		reenter->body.push_back(store(ScratchLayout::contextCallerAppSlot,
			awst::makeGlobal("CallerApplicationID", awst::WType::uint64Type(), loc), loc));
		reenter->body.push_back(awst::makeReturnStatement(nullptr, loc));
		body.push_back(awst::makeIfElse(tagged(ExecutionContext::reentryNote), std::move(reenter), nullptr, loc));

		// The app (or a copy / frame of it) whose call-out returned asks for its escrow back
		auto release = awst::makeBlock(loc);
		check(*release, onCompletionIs(awst::OnCompletionAction::NoOp), "escrow release must be NoOp");
		ReentryOverlay::releaseEscrow(types, loc, *release);
		release->body.push_back(awst::makeReturnTrue(loc));
		body.push_back(awst::makeIfElse(tagged(ExecutionContext::reentryReleaseNote), std::move(release), nullptr, loc));
	}

	// A delegate copy's creation runs no constructor; it only marks itself.
	auto created = awst::makeBlock(loc);
	if (!runtimeOnly)
		created->body.push_back(awst::makeExpressionStatement(awst::makeAppGlobalPut(
			awst::makeUtf8BytesConstant(ExecutionContext::delegateFlagKey, loc), u64(1, loc), loc), loc));
	created->body.push_back(awst::makeReturnTrue(loc));
	body.push_back(awst::makeIfElse(awst::makeBoolBinOp(
		u64Eq(appId(), u64(0, loc), loc), awst::BinaryBooleanOperator::And,
		bytesEq(note(), awst::makeUtf8BytesConstant(ExecutionContext::createMagic, loc), loc), loc),
		std::move(created), nullptr, loc));

	// Only the family creator (i.e. the storage app acting for it) deletes a copy.
	auto deleted = awst::makeBlock(loc);
	check(*deleted, bytesEq(senderBytes(), creator(), loc), "only the creator deletes a delegate copy");
	deleted->body.push_back(awst::makeReturnTrue(loc));
	auto deleting = onCompletionIs(awst::OnCompletionAction::DeleteApplication);
	if (!runtimeOnly)
		deleting = awst::makeBoolBinOp(std::move(deleting), awst::BinaryBooleanOperator::And,
			u64Eq(delegateFlag(loc), u64(1, loc), loc), loc);
	body.push_back(awst::makeIfElse(std::move(deleting), std::move(deleted), nullptr, loc));

	}

	// Delegate callers read a target's program from its __cp_$delegate box; the copies a program creates (same
	// creator) reach its boxes. A program that creates none keeps family access off: no other application of its
	// creator can write its boxes, the program it publishes among them.
	auto creating = awst::makeBlock(loc);
	// --reentrant-calls: its frames are copies.
	bool const createsCopies = types.program().createsCopies() || reentrant;
	// Family box access covers every app of this creator, existing or future:
	// only a fresh creator (this app its first) keeps the family to this app.
	// The deployer then rekeys the creator to it, closing the family.
	// An app created by another app (`new C()`) has that app's escrow as its
	// creator; it cannot delegate (the creator is not its to rekey), so only
	// a top-level deployment needs the fresh creator.
	if (createsCopies)
		check(*creating, awst::makeBoolBinOp(
			awst::makeNumericCompare(awst::makeGlobal("CallerApplicationID", awst::WType::uint64Type(), loc),
				awst::NumericComparison::Ne, u64(0, loc), loc), awst::BinaryBooleanOperator::Or,
			u64Eq(ExecutionContext::appsCreated(senderBytes(), loc), u64(1, loc), loc), loc),
			"a delegatable app needs a fresh creator");
	// --reentrant-calls: family access stays off except while a delegate copy works on these boxes (see
	// ExecutionContext::familyAccess), so the app's own box accesses never mark it as relying on family
	// state and the copy may write while it calls out (the AVM's family reentrancy guard).
	for (char const* field: {"AppFamilyBoxAccess", "AppForeignBoxReads"})
		if (std::string(field) == "AppFamilyBoxAccess" ? createsCopies : types.program().published)
			creating->body.push_back(awst::makeExpressionStatement(awst::makeIntrinsicCall(
				"app_params_set", awst::WType::voidType(), loc, {std::string(field)},
				{reentrant && std::string(field) == "AppFamilyBoxAccess" ? awst::makeFalse(loc) : awst::makeTrue(loc)}),
				loc));
	// The runtime-only program never deploys itself (its create path rejects).
	if (!runtimeOnly)
		body.push_back(awst::makeIfElse(u64Eq(appId(), u64(0, loc), loc), std::move(creating), nullptr, loc));

	// A copy takes only its creation, delegated calls and its deletion.
	if (runtimeOnly)
		check(*method.body, awst::makeFalse(loc), "a delegate copy only takes delegated calls");
	else if (asCopy)
	{
		// A full program's copy is marked at creation (__dlg): it, too, only
		// takes delegated calls, never an ordinary call as an unconstructed app.
		check(*method.body, u64Eq(delegateFlag(loc), u64(0, loc), loc), "a delegate copy only takes delegated calls");
		auto currentId = [&] { return awst::makeGlobal("CurrentApplicationID", awst::WType::uint64Type(), loc); };
		body.push_back(store(ScratchLayout::contextAppSlot, currentId(), loc));
		body.push_back(store(ScratchLayout::contextCodeAppSlot, currentId(), loc));
		body.push_back(store(ScratchLayout::contextAddressSlot, self(), loc));
		// msg.sender, as in a copy: a calling application is its application address, not its escrow.
		body.push_back(store(ScratchLayout::contextSenderSlot, callerIdentity(types, loc), loc));
		body.push_back(store(ScratchLayout::contextValueSlot, makeMsgValueAmount(loc), loc));
		body.push_back(store(ScratchLayout::contextCallerAppSlot,
			awst::makeGlobal("CallerApplicationID", awst::WType::uint64Type(), loc), loc));
	}
	// (After the copy's reject nothing follows: puya rejects unreachable code.)
	if (!runtimeOnly) body.push_back(awst::makeReturnStatement(nullptr, loc));
	return method;
}

/// Hand the storage escrow and the creator back to the caller app. At the
/// top level the escrow returns to itself, which clears its AuthAddr. A root
/// subroutine: Yul `return` in library and free functions exits through it.
void fillRelease(awst::Block& body, bool reentrant, awst::SourceLocation const& loc)
{
	// Return exactly what the caller handed over.
	auto give = awst::makeBlock(loc);
	for (auto account: {load(ScratchLayout::contextAddressSlot, awst::WType::bytesType(), loc),
			globalBytes("CreatorAddress", loc)})
	{
		auto held = awst::makeBytesComparison(ExecutionContext::authAddr(account, loc), awst::EqualityComparison::Eq,
			globalBytes("CurrentApplicationAddress", loc), loc);
		auto back = awst::makeBlock(loc, {awst::makeSubmitStatement({ExecutionContext::rekeyPayment(
			[&] { return awst::makeAsAccount(account, loc); },
			awst::makeGlobal("CallerApplicationAddress", awst::WType::accountType(), loc), loc)}, loc)});
		give->body.push_back(awst::makeIfElse(std::move(held), std::move(back), nullptr, loc));
	}
	Expr lent = awst::makeBytesComparison(
		load(ScratchLayout::contextAddressSlot, awst::WType::bytesType(), loc), awst::EqualityComparison::Ne,
		globalBytes("CurrentApplicationAddress", loc), loc);
	if (reentrant)
	{
		// A re-entry frame keeps an escrow lent to it: its lender takes it back after the call-out
		// (ReentryOverlay::reclaimEscrow).
		lent = awst::makeBoolBinOp(std::move(lent), awst::BinaryBooleanOperator::And,
			awst::makeNot(noteIs(ExecutionContext::reentryNote, loc), loc), loc);
	}
	body.body.push_back(awst::makeIfElse(std::move(lent), std::move(give), nullptr, loc));
	body.body.push_back(awst::makeReturnStatement(nullptr, loc));
}

/// `__dlg_cleanup()`: delete the copy this program's self-calls reused.
void fillCleanup(awst::Block& body, awst::SourceLocation const& loc)
{
	auto key = [&] { return awst::makeUtf8BytesConstant(ExecutionContext::activeSelfCallKey, loc); };
	auto copy = awst::makeVarExpression(awst::generatedName("__dlg_active"), awst::WType::uint64Type(), loc);
	body.body.push_back(awst::makeAssignmentStatement(copy,
		awst::makeIntrinsicCall("app_global_get", awst::WType::uint64Type(), loc, {}, {key()}), loc));
	auto active = awst::makeBlock(loc, {ExecutionContext::deleteCopy(copy, loc)});
	active->body.push_back(awst::makeExpressionStatement(awst::makeIntrinsicCall(
		"app_global_del", awst::WType::voidType(), loc, {}, {key()}), loc));
	body.body.push_back(awst::makeIfElse(awst::makeNumericCompare(copy, awst::NumericComparison::Ne, u64(0, loc), loc),
		std::move(active), nullptr, loc));
	body.body.push_back(awst::makeReturnStatement(nullptr, loc));
}

/// The exit hook: delete the reused self-call copy, and (in a copy) hand the
/// authorities back. Null when there is nothing to do.
std::shared_ptr<awst::Statement> release(TypeMapper& types, awst::SourceLocation const& loc)
{
	bool const selfCalls = types.program().reusesCopies();
	bool const asCopy = types.program().runsAsCopy();
	if (!selfCalls && !asCopy) return nullptr;
	auto id = outlinedHelper(types.artifacts(), "delegate:release",
		[] { return std::string(ExecutionContext::releaseName); }, {}, awst::WType::voidType(), false, loc,
		[&](awst::Block& body) {
			// The reused self-call copy goes first: deleting it needs the creator.
			if (selfCalls)
			{
				auto cleanup = outlinedHelper(types.artifacts(), "delegate:cleanup",
					[] { return std::string("__dlg_cleanup"); }, {}, awst::WType::voidType(), false, loc,
					[&](awst::Block& inner) { fillCleanup(inner, loc); });
				body.body.push_back(awst::makeExpressionStatement(awst::makeSubroutineCall(
					awst::SubroutineID{cleanup}, awst::WType::voidType(), loc), loc));
			}
			if (asCopy) fillRelease(body, types.profile().reentrantCalls, loc);    // a frame keeps a lent escrow
			else body.body.push_back(awst::makeReturnStatement(nullptr, loc));
		});
	return awst::makeExpressionStatement(awst::makeSubroutineCall(
		awst::SubroutineID{id}, awst::WType::voidType(), loc), loc);
}
} // namespace

Expr ExecutionContext::constructing(TypeMapper& types, awst::SourceLocation const& loc)
{
	types.artifacts().noteScratchUse(ScratchLayout::constructingSlot);
	return awst::makeNumericCompare(load(ScratchLayout::constructingSlot, awst::WType::uint64Type(), loc),
		awst::NumericComparison::Ne, u64(0, loc), loc);
}

Expr ExecutionContext::underConstruction(TypeMapper& types, awst::SourceLocation const& loc)
{
	return awst::makeBoolBinOp(awst::makeNumericCompare(awst::makeTxn("ApplicationID", awst::WType::uint64Type(), loc),
		awst::NumericComparison::Eq, u64(0, loc), loc), awst::BinaryBooleanOperator::Or, constructing(types, loc), loc);
}

std::shared_ptr<awst::Statement> ExecutionContext::beginConstruction(TypeMapper& types, awst::SourceLocation const& loc)
{
	types.artifacts().noteScratchUse(ScratchLayout::constructingSlot);
	return store(ScratchLayout::constructingSlot, u64(1, loc), loc);
}

std::shared_ptr<awst::Statement> ExecutionContext::deleteCopy(Expr copy, awst::SourceLocation const& loc)
{
	auto remove = awst::makeInnerTxnFields(6, loc);
	remove->fields["Sender"] = awst::makeGlobal("CreatorAddress", awst::WType::accountType(), loc);
	remove->fields["ApplicationID"] = awst::makeAsApplication(std::move(copy), loc);
	remove->fields["OnCompletion"] = awst::makeOnCompletionConstant(awst::OnCompletionAction::DeleteApplication, loc);
	return awst::makeSubmitStatement({std::move(remove)}, loc);
}

Expr ExecutionContext::acctParam(char const* field, Expr account, awst::WType const* type, awst::SourceLocation const& loc)
{
	return paramsGet("acct_params_get", field, std::move(account), type, loc);
}

Expr ExecutionContext::appsCreated(Expr account, awst::SourceLocation const& loc)
{
	return acctParam("AcctTotalAppsCreated", std::move(account), awst::WType::uint64Type(), loc);
}

Expr ExecutionContext::balance(Expr account, awst::SourceLocation const& loc)
{
	return acctParam("AcctBalance", std::move(account), awst::WType::uint64Type(), loc);
}

Expr ExecutionContext::selfBalance(TypeMapper& types, awst::SourceLocation const& loc)
{
	// one shared subroutine per program (__selfbalance)
	auto id = outlinedHelper(types.artifacts(), "selfbalance", [] { return std::string("__selfbalance"); }, {},
		awst::WType::uint64Type(), false, loc, [&](awst::Block& body) {
			// what the escrow can send: the AVM locks its minimum balance (a fresh contract reads 0, as on the EVM);
			// 0 while a box created in this call is not yet covered (the AVM checks the minimum at the end of the call)
			auto once = awst::makeEvalOnce(appAddress(types.program(), awst::WType::accountType(), loc), loc);
			// --reentrant-calls: a frame's pending storage holds its deposit already (ReentryOverlay::frameSpendable)
			if (types.profile().reentrantCalls && types.program().runsAsCopy())
			{
				body.body.push_back(awst::makeReturnStatement(ReentryOverlay::frameSpendable(types, once, loc), loc));
				return;
			}
			auto bal = awst::makeEvalOnce(balance(once, loc), loc);
			auto min = awst::makeEvalOnce(acctParam("AcctMinBalance", once, awst::WType::uint64Type(), loc), loc);
			body.body.push_back(awst::makeReturnStatement(awst::makeConditional(
				awst::makeNumericCompare(bal, awst::NumericComparison::Gt, min, loc),
				awst::makeUInt64BinOp(bal, awst::UInt64BinaryOperator::Sub, min, loc), u64(0, loc),
				awst::WType::uint64Type(), loc), loc));
		});
	return awst::makeSubroutineCall(awst::SubroutineID{id}, awst::WType::uint64Type(), loc);
}

Expr ExecutionContext::balanceOf(TypeMapper& types, Expr account, awst::SourceLocation const& loc)
{
	auto const* acct = awst::WType::accountType();
	auto const* bytes = awst::WType::bytesType();
	auto id = outlinedHelper(types.artifacts(), "balanceof", [] { return std::string("__balanceof"); },
		{{"account", acct, loc}}, awst::WType::uint64Type(), false, loc, [&](awst::Block& body) {
			auto account = awst::makeVarExpression("account", acct, loc);
			auto self = awst::makeBytesComparison(awst::makeReinterpretCast(account, bytes, loc), awst::EqualityComparison::Eq,
				awst::makeReinterpretCast(appAddress(types.program(), acct, loc), bytes, loc), loc);
			body.body.push_back(awst::makeReturnStatement(awst::makeConditional(std::move(self),
				selfBalance(types, loc), balance(account, loc), awst::WType::uint64Type(), loc), loc));
		});
	return awst::makeSubroutineCall(awst::SubroutineID{id}, awst::WType::uint64Type(), loc, {{std::nullopt, std::move(account)}});
}

Expr ExecutionContext::authAddr(Expr account, awst::SourceLocation const& loc)
{
	return acctParam("AcctAuthAddr", std::move(account), awst::WType::bytesType(), loc);
}

Expr ExecutionContext::globalUintOr0(Expr app, Expr key, awst::SourceLocation const& loc)
{
	auto got = awst::makeEvalOnce(awst::makeIntrinsicCall("app_global_get_ex", awst::withFlag(awst::WType::uint64Type()), loc, {},
		{std::move(app), std::move(key)}), loc);
	return awst::makeConditional(awst::makeTupleItem(got, 1, awst::WType::boolType(), loc),
		awst::makeTupleItem(got, 0, awst::WType::uint64Type(), loc), awst::makeZero(loc), awst::WType::uint64Type(), loc);
}

std::shared_ptr<awst::Statement> ExecutionContext::releaseRequest(ProgramPlan const& program, Expr app, Expr sender,
	awst::SourceLocation const& loc)
{
	auto call = awst::makeInnerTxnFields(6, loc);
	call->fields["ApplicationID"] = awst::makeAsApplication(std::move(app), loc);
	call->fields["Sender"] = std::move(sender);
	call->fields["Note"] = awst::makeConcat(awst::makeUtf8BytesConstant(reentryReleaseNote, loc),
		awst::makeItob(appId(program, loc), loc), loc);
	return awst::makeSubmitStatement({std::move(call)}, loc);
}

Expr ExecutionContext::envelope(TypeMapper const& types, Expr codeApp, awst::SourceLocation const& loc, bool tagged,
	Expr senderOverride, Expr valueOverride, Expr callerOverride)
{
	auto const& program = types.program();
	Expr note = awst::makeUtf8BytesConstant(envelopeMagic, loc);
	auto caller = callerOverride ? std::move(callerOverride) : callerAppId(program, loc);
	for (auto& part: std::vector<Expr>{awst::makeItob(appId(program, loc), loc), awst::makeItob(std::move(codeApp), loc),
			std::move(senderOverride),
			awst::makeItob(valueOverride ? std::move(valueOverride) : callValue(program, loc), loc),
			awst::makeItob(std::move(caller), loc)})
		note = awst::makeConcat(std::move(note), std::move(part), loc);
	return tagged ? awst::makeConcat(std::move(note), callTag(types, loc), loc) : note;
}

Expr ExecutionContext::appId(ProgramPlan const& program, awst::SourceLocation const& loc)
{
	if (!program.runsAsCopy()) return awst::makeGlobal("CurrentApplicationID", awst::WType::uint64Type(), loc);
	return load(ScratchLayout::contextAppSlot, awst::WType::uint64Type(), loc);
}

Expr ExecutionContext::transactionAppId(ProgramPlan const& program, awst::SourceLocation const& loc)
{
	// Code that reads the transaction needs the application, so it never runs in a create transaction
	// (SourceAnalysis::needsPostInit): a copy's is the storage application's, whose ApplicationID is its id.
	if (program.runsAsCopy()) return appId(program, loc);
	return awst::makeTxn("ApplicationID", awst::WType::uint64Type(), loc);
}

Expr ExecutionContext::codeAppId(ProgramPlan const& program, awst::SourceLocation const& loc)
{
	if (!program.runsAsCopy()) return awst::makeGlobal("CurrentApplicationID", awst::WType::uint64Type(), loc);
	return load(ScratchLayout::contextCodeAppSlot, awst::WType::uint64Type(), loc);
}

Expr ExecutionContext::appAddress(ProgramPlan const& program, awst::WType const* type, awst::SourceLocation const& loc)
{
	if (!program.runsAsCopy()) return awst::makeGlobal("CurrentApplicationAddress", type, loc);
	return load(ScratchLayout::contextAddressSlot, type, loc);
}

Expr ExecutionContext::thisAddress(ProgramPlan const& program, awst::WType const* type, awst::SourceLocation const& loc)
{
	Expr address = awst::makeUInt64Word(appId(program, loc), loc);
	return type == awst::WType::bytesType() ? address : awst::makeReinterpretCast(std::move(address), type, loc);
}

Expr ExecutionContext::sender(ProgramPlan const& program, awst::SourceLocation const& loc)
{
	auto transaction = [&] { return awst::makeTxn("Sender", awst::WType::accountType(), loc); };
	if (!program.runsAsCopy()) return transaction();
	// A copy has the sender of the call it serves. A full program running as itself holds msg.sender there (a
	// calling application as its application address): the sender of its transaction is the field.
	Expr stored = load(ScratchLayout::contextSenderSlot, awst::WType::accountType(), loc);
	if (program.runtimeOnly()) return stored;
	return awst::makeConditional(u64Eq(load(ScratchLayout::contextAppSlot, awst::WType::uint64Type(), loc),
			awst::makeGlobal("CurrentApplicationID", awst::WType::uint64Type(), loc), loc),
		transaction(), std::move(stored), awst::WType::accountType(), loc);
}

Expr ExecutionContext::callValue(ProgramPlan const& program, awst::SourceLocation const& loc)
{
	if (!program.runsAsCopy()) return makeMsgValueAmount(loc);
	return load(ScratchLayout::contextValueSlot, awst::WType::uint64Type(), loc);
}

Expr ExecutionContext::callValue(TypeMapper& types, awst::SourceLocation const& loc)
{
	if (types.program().runsAsCopy()) return callValue(types.program(), loc);
	auto id = outlinedHelper(types.artifacts(), "environment:msg.value",
		[] { return std::string("__puyasol_msg_value"); }, {}, awst::WType::uint64Type(), false, loc,
		[&](awst::Block& body) { body.body.push_back(awst::makeReturnStatement(makeMsgValueAmount(loc), loc)); });
	return awst::makeSubroutineCall(awst::SubroutineID{id}, awst::WType::uint64Type(), loc);
}

Expr ExecutionContext::callerAppId(ProgramPlan const& program, awst::SourceLocation const& loc)
{
	if (!program.runsAsCopy()) return awst::makeGlobal("CallerApplicationID", awst::WType::uint64Type(), loc);
	return load(ScratchLayout::contextCallerAppSlot, awst::WType::uint64Type(), loc);
}

Expr ExecutionContext::callTag(TypeMapper const& types, awst::SourceLocation const& loc)
{
	auto txId = awst::makeTxn("TxID", awst::WType::bytesType(), loc);
	if (!types.program().runsAsCopy()) return txId;
	auto note = [&] { return awst::makeTxn("Note", awst::WType::bytesType(), loc); };
	Expr tag = awst::makeExtract(note(), envelopeSize, taggedEnvelopeSize - envelopeSize, loc);
	// --reentrant-calls: a re-entry frame (no envelope) runs as its app, whose call-out opened
	// the index first.
	if (types.profile().reentrantCalls)
		tag = awst::makeConditional(awst::makeNumericCompare(awst::makeLen(note(), loc), awst::NumericComparison::Gte,
				u64(taggedEnvelopeSize, loc), loc), std::move(tag),
			awst::makeIntrinsicCall("app_box_extract", awst::WType::bytesType(), loc, {},
				{load(ScratchLayout::contextAppSlot, awst::WType::uint64Type(), loc),
					awst::makeUtf8BytesConstant(transientIndexKey, loc), u64(0, loc), u64(32, loc)}),
			awst::WType::bytesType(), loc);
	if (types.program().runtimeOnly()) return tag;
	// A full program also runs as itself, where the Note is the caller's.
	return awst::makeConditional(u64Eq(load(ScratchLayout::contextAppSlot, awst::WType::uint64Type(), loc),
			awst::makeGlobal("CurrentApplicationID", awst::WType::uint64Type(), loc), loc),
		std::move(txId), std::move(tag), awst::WType::bytesType(), loc);
}

Expr ExecutionContext::messageSender(TypeMapper& types, awst::SourceLocation const& loc)
{
	if (types.program().runsAsCopy()) return load(ScratchLayout::contextSenderSlot, awst::WType::accountType(), loc);
	return callerIdentity(types, loc);
}

bool ExecutionContext::isAppAddress(awst::Expression const* expression)
{
	return isGlobal(expression, "CurrentApplicationAddress") || isLoad(expression, ScratchLayout::contextAddressSlot)
		|| thisApplicationAddressId(expression);
}

std::shared_ptr<awst::Statement> ExecutionContext::familyAccess(TypeMapper& types, bool on,
	awst::SourceLocation const& loc)
{
	if (!types.profile().reentrantCalls || !types.program().delegatable || types.program().runsAsCopy()) return nullptr;
	return awst::makeExpressionStatement(awst::makeIntrinsicCall("app_params_set", awst::WType::voidType(), loc,
		{std::string("AppFamilyBoxAccess")}, {on ? awst::makeTrue(loc) : awst::makeFalse(loc)}), loc);
}

std::shared_ptr<awst::CreateInnerTransaction> ExecutionContext::rekeyPayment(
	std::function<Expr()> const& account, Expr to, awst::SourceLocation const& loc)
{
	auto pay = awst::makeInnerTxnFields(1, loc);
	pay->fields["Sender"] = account();
	pay->fields["Receiver"] = account();
	pay->fields["Amount"] = u64(0, loc);
	pay->fields["RekeyTo"] = std::move(to);
	return pay;
}

Expr ExecutionContext::programPage(Expr app, Expr key, Expr offset, Expr length, awst::SourceLocation const& loc,
	uint64_t start)
{
	auto rest = awst::makeUInt64BinOp(std::move(length), awst::UInt64BinaryOperator::Sub, offset, loc);
	Expr size = awst::makeConditional(
		awst::makeNumericCompare(rest, awst::NumericComparison::Gt, u64(avm::maxAvmBytesSize, loc), loc),
		u64(avm::maxAvmBytesSize, loc), rest, awst::WType::uint64Type(), loc);
	if (start) offset = awst::makeUInt64BinOp(std::move(offset), awst::UInt64BinaryOperator::Add, u64(start, loc), loc);
	auto call = awst::makeIntrinsicCall(app ? "app_box_extract" : "box_extract", awst::WType::bytesType(), loc);
	if (app) call->stackArgs.push_back(std::move(app));
	call->stackArgs.insert(call->stackArgs.end(), {std::move(key), std::move(offset), std::move(size)});
	return call;
}

void ExecutionContext::appendProgramPages(Expr app, Expr key, Expr length, Statements& out,
	awst::SourceLocation const& loc, uint64_t start, std::function<void(Expr const&, Statements&)> const& each)
{
	auto offset = awst::makePinned(out, "__page_offset_", "ExecutionContext.programPages", u64(0, loc), loc);
	auto body = awst::makeBlock(loc);
	auto page = awst::makePinned(body->body, "__page_", "ExecutionContext.programPages",
		programPage(std::move(app), std::move(key), offset, length, loc, start), loc);
	if (each) each(page, body->body);
	awst::pushItxnField(body->body, "ApprovalProgramPages", page, loc);
	body->body.push_back(awst::makeAssignmentStatement(offset,
		awst::makeUInt64BinOp(offset, awst::UInt64BinaryOperator::Add, u64(avm::maxAvmBytesSize, loc), loc), loc));
	out.push_back(awst::makeWhileLoop(awst::makeNumericCompare(offset, awst::NumericComparison::Lt, std::move(length), loc),
		std::move(body), loc));
}

void ExecutionContext::setSender(TypeMapper& types, awst::CreateInnerTransaction& transaction,
	awst::SourceLocation const& loc)
{
	if (!types.program().delegatable) return;
	// Copies of this program send as the storage escrow they were handed.
	types.artifacts().noteDelegateNeed(NeedsEscrow);
	if (!types.program().runsAsCopy()) return;
	auto const* kind = dynamic_cast<awst::WInnerTransactionFields const*>(transaction.wtype);
	if (types.profile().reentrantCalls && !(kind && kind->transactionType() == 1))
	{
		// --reentrant-calls: a re-entry frame sends as itself (callees take it as A: it names A first);
		// a DELEGATECALL's copy as the escrow it holds. Payments (native value) leave A's escrow, which the
		// frame holds while it runs (ReentryOverlay::lendEscrow).
		auto depth = awst::makeIntrinsicCall("load", awst::WType::uint64Type(), loc, {ScratchLayout::frameDepthSlot});
		transaction.fields["Sender"] = awst::makeConditional(awst::makeNumericCompare(std::move(depth),
			awst::NumericComparison::Ne, u64(0, loc), loc), awst::makeGlobal("CurrentApplicationAddress", awst::WType::accountType(), loc),
			appAddress(types.program(), awst::WType::accountType(), loc), awst::WType::accountType(), loc);
	}
	else
		transaction.fields["Sender"] = appAddress(types.program(), awst::WType::accountType(), loc);
	if (!kind || kind->transactionType() != 6) return;
	static awst::WTuple s_applications({awst::WType::applicationType()});
	transaction.fields["Applications"] = awst::makeTupleExpression(&s_applications, loc,
		{awst::makeAsApplication(appId(types.program(), loc), loc)});
}

std::shared_ptr<awst::Statement> ExecutionContext::requireDelegated(ProgramPlan const& program,
	awst::SourceLocation const& loc)
{
	// The deployed program never runs delegated: an always-false check puya
	// cannot fold (a folded `assert false` turns the rest of the body dead).
	if (!program.runsAsCopy())
		return awst::makeAssertStatement(u64Eq(awst::makeGlobal("Round", awst::WType::uint64Type(), loc), u64(0, loc), loc),
			loc, "library function called without delegatecall");
	return awst::makeAssertStatement(awst::makeBytesComparison(
		load(ScratchLayout::contextAddressSlot, awst::WType::bytesType(), loc), awst::EqualityComparison::Ne,
		globalBytes("CurrentApplicationAddress", loc), loc), loc, "library function called without delegatecall");
}

Expr ExecutionContext::libraryAddress(TypeMapper& types, std::string const& library, awst::SourceLocation const& loc)
{
	return awst::makeAsAccount(awst::makeUInt64Word(libraryId(types, library, loc), loc), loc);
}

Expr ExecutionContext::libraryId(TypeMapper& types, std::string const& library, awst::SourceLocation const& loc)
{
	types.artifacts().linkedLibraries.insert(library);
	auto const& program = types.program();
	if (!program.libraryIdGlobals.contains(library))
		return awst::makeTemplateVar("TMPL_LIB_" + library, awst::WType::uint64Type(), loc);
	// The storage app's global: a delegate copy reads the app it acts for.
	return globalUintOr0(appId(program, loc), awst::makeUtf8BytesConstant(libraryIdKey(library), loc), loc);
}

std::string ExecutionContext::libraryIdKey(std::string const& library)
{
	return globalKey("__lib_" + library);
}

std::string ExecutionContext::globalKey(std::string _key)
{
	if (_key.size() > avm::maxAppKeyLen)
		_key = _key.substr(0, 31) + "~" + picosha2::hash256_hex_string(_key).substr(0, 32);
	return _key;
}

std::shared_ptr<awst::Statement> ExecutionContext::approve(TypeMapper& types, awst::SourceLocation const& loc)
{
	if (!types.program().delegatable) return awst::makeReturnTrue(loc);
	auto exit = release(types, loc);
	if (!exit) return awst::makeReturnTrue(loc);
	return awst::makeBlock(loc, {std::move(exit), awst::makeReturnTrue(loc)});
}

void ExecutionContext::wrapApprovalProgram(TypeMapper& types, awst::Contract& contract)
{
	if (!types.program().delegatable) return;
	auto const loc = contract.approvalProgram.sourceLocation;
	awst::ContractMethod main(contract.id, mainName, awst::WType::boolType(), {}, loc);
	main.body = std::move(contract.approvalProgram.body);
	contract.methods.push_back(std::move(main));
	bool const asCopy = types.program().runsAsCopy();
	contract.methods.push_back(enterMethod(contract.id, types.program().runtimeOnly(), asCopy,
		types.program().usesTransient(), types, loc));

	auto body = awst::makeBlock(loc, {awst::makeExpressionStatement(awst::makeSubroutineCall(
		awst::InstanceMethodTarget{enterName}, awst::WType::voidType(), loc), loc)});
	auto ok = awst::makeVarExpression(awst::generatedName("__delegate_ok"), awst::WType::boolType(), loc);
	body->body.push_back(awst::makeAssignmentStatement(ok, awst::makeSubroutineCall(
		awst::InstanceMethodTarget{mainName}, awst::WType::boolType(), loc), loc));
	if (auto exit = release(types, loc)) body->body.push_back(std::move(exit));
	body->body.push_back(awst::makeReturnStatement(ok, loc));
	contract.approvalProgram.body = std::move(body);

	if (asCopy && !types.program().runtimeOnly())
		contract.appState.push_back(awst::makeAppGlobalDefinition(delegateFlagKey, awst::WType::uint64Type(), loc));
	// --reentrant-calls: the frame app serving this app's call-out, its call-out count, its frame apps.
	if (types.profile().reentrantCalls && !types.program().runsAsCopy())
	{
		std::vector<std::string> keys{reentryKey, callOutKey};
		for (int d = 1; d <= maxFrameDepth; ++d) keys.push_back(std::string(frameKeyPrefix) + std::to_string(d));
		for (auto const& key: keys)
			contract.appState.push_back(awst::makeAppGlobalDefinition(key, awst::WType::uint64Type(), loc));
	}
	if (types.program().reusesCopies())
		contract.appState.push_back(awst::makeAppGlobalDefinition(activeSelfCallKey, awst::WType::uint64Type(), loc));
	if (asCopy)
		for (int slot: {ScratchLayout::contextAppSlot, ScratchLayout::contextCodeAppSlot,
				ScratchLayout::contextAddressSlot, ScratchLayout::contextSenderSlot, ScratchLayout::contextValueSlot,
				ScratchLayout::contextCallerAppSlot})
			contract.reservedScratchSpace.push_back(slot);
}

} // namespace puyasol::builder
