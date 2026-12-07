#include "builder/calls/DelegateCall.h"
#include "builder/avm/ReentryOverlay.h"
#include "builder/avm/BuildArtifacts.h"
#include "builder/solc/SourceAnalysis.h"
#include <libsolidity/ast/AST.h>
#include "builder/calls/ApplicationCall.h"
#include "builder/calls/NativePayment.h"
#include "builder/types/ApplicationTarget.h"
#include "builder/avm/ExecutionContext.h"
#include "builder/avm/EvmFeaturePolicy.h"
#include "builder/types/TypeMapper.h"
#include "AvmLimits.h"

namespace puyasol::builder
{

namespace
{
using Expr = DelegateCall::Expr;

Expr u64(uint64_t value, awst::SourceLocation const& loc) { return awst::makeIntegerConstant(value, loc); }

Expr minU64(Expr a, Expr b, awst::SourceLocation const& loc)
{
	auto less = awst::makeNumericCompare(a, awst::NumericComparison::Lt, b, loc);
	return awst::makeConditional(std::move(less), a, b, awst::WType::uint64Type(), loc);
}

Expr creator(awst::SourceLocation const& loc)
{
	return awst::makeGlobal("CreatorAddress", awst::WType::accountType(), loc);
}

Expr selfBytes(awst::SourceLocation const& loc)
{
	return awst::makeGlobal("CurrentApplicationAddress", awst::WType::bytesType(), loc);
}
} // namespace

Expr DelegateCall::submitRaw(TypeMapper& types, Expr target, Expr payload,
	awst::SourceLocation const& loc, Statements& out, std::optional<Frame> frame)
{
	auto input = awst::makePinned(out, "__dlg_input_", "DelegateCall.local", std::move(payload), loc);
	// Calldata empty at run time: a bare call (receive(), else fallback()).
	auto nonEmpty = awst::makeNumericCompare(awst::makeLen(input, loc), awst::NumericComparison::Ne, u64(0, loc), loc);
	return submit(types, std::move(target), ApplicationCall::splitPayload(types, input, loc), loc, out, std::move(frame),
		std::move(nonEmpty));
}

bool DelegateCall::isZeroValue(Expr const& value)
{
	auto const* constant = dynamic_cast<awst::IntegerConstant const*>(value.get());
	return !value || (constant && constant->value == "0");
}

Expr DelegateCall::submitSelf(TypeMapper& types, Expr arguments, Frame frame, bool hasReturns,
	awst::SourceLocation const& loc, Statements& out)
{
	// A value to self moves nothing, but EVM's CALL still fails first when it
	// exceeds the balance: a typed call reverts.
	if (!isZeroValue(frame.value))
	{
		frame.value = awst::makePinned(out, "__self_value_", "DelegateCall.self", std::move(frame.value), loc);
		out.push_back(awst::makeAssertStatement(awst::makeNumericCompare(frame.value, awst::NumericComparison::Lte,
			ExecutionContext::selfBalance(types, loc), loc), loc, "call value exceeds balance"));
	}
	auto result = awst::makePinned(out, "__self_result_", "DelegateCall.self", submit(types,
		ExecutionContext::appId(types.program(), loc), std::move(arguments), loc, out, std::move(frame)), loc);
	if (hasReturns)
		out.push_back(awst::makeAssertStatement(awst::makeNumericCompare(awst::makeLen(result, loc),
			awst::NumericComparison::Ne, u64(0, loc), loc), loc, "empty return data"));
	return result;
}

namespace
{
using Statements = DelegateCall::Statements;

struct Emitter
{
	Statements& out;
	awst::SourceLocation const& loc;

	Expr pin(char const* tag, Expr value) const
	{
		return awst::makePinned(out, std::string("__dlg_") + tag + "_", "DelegateCall.local", std::move(value), loc);
	}
	void check(Expr condition, char const* message) const
	{
		out.push_back(awst::makeAssertStatement(std::move(condition), loc, message));
	}
	Expr needed(Expr needs, unsigned bit) const
	{
		return awst::makeNumericCompare(awst::makeUInt64BinOp(std::move(needs), awst::UInt64BinaryOperator::BitAnd,
			u64(bit, loc), loc), awst::NumericComparison::Ne, u64(0, loc), loc);
	}
};

awst::WTuple const* bytesResult() { return awst::withFlag(awst::WType::bytesType()); }

/// (copy, needs, family), plus the copy's slot key under --reuse-delegate-copies.
awst::WType const* openResultType(TypeMapper& types, bool slotted = false)
{
	std::vector<awst::WType const*> items(3, awst::WType::uint64Type());
	if (slotted) items.push_back(awst::WType::bytesType());
	return types.createType<awst::WTuple>(std::move(items), std::nullopt);
}

/// Raw itxn ops: the call transaction is begun in __dlg_open and submitted by the call site.
using awst::pushItxnField;
using awst::pushRawOp;

/// The authorities a copy can be handed: a self-call program's union of its
/// sites' masks (reuse), every authority for DELEGATECALL.
SourceAnalysis::CallNeeds programNeeds(TypeMapper& types, bool reuse)
{
	if (!reuse) return {true, true};
	return types.analysis().selfCallNeeds(types.program().contract());
}

Expr var(char const* name, awst::WType const* type, awst::SourceLocation const& loc)
{
	return awst::makeVarExpression(name, type, loc);
}

/// --reuse-delegate-copies: the number of copies recorded in the storage app's slots ("__dlgcn"), which stay in the
/// family on purpose; the family check counts the creator's apps net of them.
Expr recordedCopies(TypeMapper& types, awst::SourceLocation const& loc)
{
	auto got = awst::makeEvalOnce(awst::makeIntrinsicCall("app_box_get", bytesResult(), loc, {},
		{ExecutionContext::appId(types.program(), loc), awst::makeUtf8BytesConstant(ExecutionContext::reusedCopyCount, loc)}), loc);
	return awst::makeConditional(awst::makeTupleItem(got, 1, awst::WType::boolType(), loc),
		awst::makeBtoi(awst::makeTupleItem(got, 0, awst::WType::bytesType(), loc), loc), u64(0, loc),
		awst::WType::uint64Type(), loc);
}

Expr familyApps(TypeMapper& types, Expr creatorAccount, awst::SourceLocation const& loc)
{
	auto created = ExecutionContext::appsCreated(std::move(creatorAccount), loc);
	if (!types.profile().reuseDelegateCopies) return created;
	return awst::makeUInt64BinOp(std::move(created), awst::UInt64BinaryOperator::Sub, recordedCopies(types, loc), loc);
}

/// `__dlg_create(code, length)`: copy D of the published program (`length`
/// bytes after the needs byte), created by the family creator and marked by
/// its creation Note; one body for __dlg_open and __dlg_open_self.
/// --delegate-routes: `box` names the published program box.
std::string createHelper(TypeMapper& types, awst::SourceLocation const& loc, bool routed)
{
	std::vector<awst::SubroutineArgument> createArgs{{"code", awst::WType::uint64Type(), loc},
		{"length", awst::WType::uint64Type(), loc}};
	if (routed) createArgs.emplace_back("box", awst::WType::bytesType(), loc);
	return outlinedHelper(types.artifacts(), routed ? "delegate:create_routed" : "delegate:create",
		[routed] { return std::string(routed ? "__dlg_create_routed" : "__dlg_create"); }, createArgs,
		awst::WType::uint64Type(), false, loc, [&](awst::Block& body) {
		Emitter c{body.body, loc};
		auto code = var("code", awst::WType::uint64Type(), loc);
		auto length = var("length", awst::WType::uint64Type(), loc);
		auto clear = c.pin("clear", awst::makeTupleItem(awst::makeAppParamsGet("AppClearStateProgram", code, bytesResult(), loc),
			0, awst::WType::bytesType(), loc));

		auto programBytes = awst::makeUInt64BinOp(length, awst::UInt64BinaryOperator::Add, awst::makeLen(clear, loc), loc);
		// --reentrant-calls: a copy may serve as a frame app: the maximum (7 extra 2 KiB pages).
		auto extraPages = c.pin("pages", types.profile().reentrantCalls ? u64(avm::maxAbsoluteExtraProgramPages, loc)
			: Expr(awst::makeUInt64BinOp(awst::makeUInt64BinOp(awst::makeUInt64BinOp(std::move(programBytes),
				awst::UInt64BinaryOperator::Add, u64(avm::maxAppTotalProgramLen - 1, loc), loc),
				awst::UInt64BinaryOperator::FloorDiv, u64(avm::maxAppTotalProgramLen, loc), loc),
			awst::UInt64BinaryOperator::Sub, u64(1, loc), loc)));
		// --reentrant-calls: a copy may serve as a frame app, with its overlay keys besides its own two.
		uint64_t const globalUints = types.profile().reentrantCalls ? 6 : 2;
		// The creator pays D's minimum balance (program pages and its global
		// uints); a creator funded only for its own app (a parent-created child's
		// ghost creator) gets the shortfall from the storage escrow. D's deletion
		// frees it again, so later copies need nothing.
		{
			auto account = [&](char const* field) {
				return ExecutionContext::acctParam(field, creator(loc), awst::WType::uint64Type(), loc);
			};
			auto required = c.pin("required", awst::makeUInt64BinOp(account("AcctMinBalance"), awst::UInt64BinaryOperator::Add,
				awst::makeUInt64BinOp(awst::makeUInt64BinOp(u64(avm::appFlatParamsMinBalance, loc),
					awst::UInt64BinaryOperator::Mult,
					awst::makeUInt64BinOp(u64(1, loc), awst::UInt64BinaryOperator::Add, extraPages, loc), loc),
					awst::UInt64BinaryOperator::Add,
					u64(globalUints * (avm::schemaMinBalancePerEntry + avm::schemaUintMinBalance), loc), loc), loc));
			auto balance = c.pin("balance", account("AcctBalance"));
			auto topUp = awst::makeBlock(loc, {awst::makeSubmitStatement({paymentFields(types, creator(loc),
				awst::makeUInt64BinOp(required, awst::UInt64BinaryOperator::Sub, balance, loc), loc)}, loc)});
			body.body.push_back(awst::makeIfElse(awst::makeNumericCompare(required, awst::NumericComparison::Gt,
				balance, loc), std::move(topUp), nullptr, loc));
		}
		auto create = awst::makeInnerTxnFields(6, loc);
		create->fields["Sender"] = creator(loc);
		create->fields["OnCompletion"] = awst::makeOnCompletionConstant(awst::OnCompletionAction::NoOp, loc);
		create->fields["ClearStateProgram"] = clear;
		create->fields["ExtraProgramPages"] = extraPages;
		create->fields["GlobalNumUint"] = u64(globalUints, loc);
		create->fields["Note"] = awst::makeUtf8BytesConstant(ExecutionContext::createMagic, loc);
		// Raw itxn ops: the published program's pages (after its needs byte) go into ApprovalProgramPages
		// between itxn_begin and submit, as a box-provisioned child's create does.
		awst::pushRawOp(body.body, "itxn_begin", loc);
		for (auto const& [name, value]: create->fields)
			awst::pushItxnField(body.body, name, value, loc);
		ExecutionContext::appendProgramPages(code, routed ? var("box", awst::WType::bytesType(), loc)
			: awst::makeUtf8BytesConstant(ExecutionContext::delegateBoxName, loc), length, body.body, loc, 1);
		awst::pushRawOp(body.body, "itxn_submit", loc);
		body.body.push_back(awst::makeReturnStatement(awst::makeItxn("CreatedApplicationID", awst::WType::uint64Type(), loc), loc));
	}, /*_outline=*/false);
}

/// `__dlg_open(code, mask) -> (copy, needs, family)`: read the target's
/// published program, check its slot hash is this program's, create copy D as the family creator
/// and, when the call can delegate further, rekey the creator to it; then
/// begin the call to D, leaving its arguments and submit to the caller.
/// `reuse` (self-calls): D is created once per transaction, kept in the
/// running program's ExecutionContext::activeSelfCallKey global.
void fillOpen(TypeMapper& types, awst::Block& body, awst::SourceLocation const& loc, bool reuse, bool routed)
{
	auto const& profile = types.profile();
	Emitter e{body.body, loc};
	auto code = var("code", awst::WType::uint64Type(), loc);
	// A CALL to this contract under construction finds no code: a typed call reverts. The constructing flag is
	// set only when the constructor can self-call.
	if (reuse && types.analysis().constructorSelfCalls(types.program().contract().id()))
		e.check(awst::makeNot(ExecutionContext::constructing(types, loc), loc), "call to a contract under construction");
	auto activeKey = [&] { return awst::makeUtf8BytesConstant(ExecutionContext::activeSelfCallKey, loc); };
	std::function<Expr()> boxName = [&] { return Expr(awst::makeUtf8BytesConstant(ExecutionContext::delegateBoxName, loc)); };
	// --reuse-delegate-copies: a recorded copy already carries what the program box says (its needs), so the
	// program box is read only when a copy is created.
	bool const slotted = !reuse && profile.reuseDelegateCopies;
	auto copy = var("__dlg_copy", awst::WType::uint64Type(), loc);
	// Created in this block (once per transaction when reused).
	auto creation = awst::makeBlock(loc);
	Emitter c{creation->body, loc};
	auto mask = var("mask", awst::WType::uint64Type(), loc);
	auto const& programReader = slotted ? c : e;
	// --delegate-routes: the program box the target names for this call's
	// selector ("__cp_r" ++ route holds its name), else its delegate box.
	// The route is the call data's 4-byte selector (shorter data: no route box).
	Expr selector = awst::makeBytesConstant({}, loc);
	if (routed)
	{
		auto route = var("route", awst::WType::bytesType(), loc);
		selector = e.pin("selector", awst::makeExtract3(route, u64(0, loc),
			minU64(awst::makeLen(route, loc), u64(4, loc), loc), loc));
		auto routeBox = awst::makeConcat(awst::makeUtf8BytesConstant(ExecutionContext::routeBoxPrefix, loc), selector, loc);
		auto named = awst::makeEvalOnce(awst::makeIntrinsicCall("app_box_get", bytesResult(), loc, {}, {code, std::move(routeBox)}), loc);
		auto program = programReader.pin("program", awst::makeConditional(awst::makeTupleItem(named, 1, awst::WType::boolType(), loc),
			awst::makeTupleItem(named, 0, awst::WType::bytesType(), loc), boxName(), awst::WType::bytesType(), loc));
		boxName = [program] { return program; };
	}

	// 1. The target's own program, as published in its delegate box after
	// one byte of the authorities its copies use. A self-calling program
	// publishes them all (every delegation notes both), so a self-call's
	// needs are its mask.
	auto const& read = reuse || slotted ? c : e;
	auto boxLen = awst::makeEvalOnce(awst::makeIntrinsicCall("app_box_len", awst::withFlag(awst::WType::uint64Type()), loc, {},
		{code, boxName()}), loc);
	read.check(awst::makeTupleItem(boxLen, 1, awst::WType::boolType(), loc),
		"delegatecall target publishes no delegate program");
	auto length = read.pin("length", awst::makeUInt64BinOp(awst::makeTupleItem(boxLen, 0, awst::WType::uint64Type(), loc),
		awst::UInt64BinaryOperator::Sub, u64(1, loc), loc));
	// The needs byte: bits 0..1 the authorities, bit 2 the slot hash (checked below).
	auto publishedFlags = [&] { return awst::makeBtoi(awst::makeIntrinsicCall(
		"app_box_extract", awst::WType::bytesType(), loc, {}, {code, boxName(), u64(0, loc), u64(1, loc)}), loc); };
	Expr flags, needs;
	if (reuse) flags = needs = mask;
	else if (slotted)
	{
		// Recorded with the copy; read from the program box only when one is created.
		flags = var("__dlg_flags", awst::WType::uint64Type(), loc);
		needs = var("__dlg_needs", awst::WType::uint64Type(), loc);
		creation->body.push_back(awst::makeAssignmentStatement(flags, publishedFlags(), loc));
		creation->body.push_back(awst::makeAssignmentStatement(needs,
			awst::makeUInt64BinOp(flags, awst::UInt64BinaryOperator::BitAnd, mask, loc), loc));
	}
	else
	{
		flags = e.pin("flags", publishedFlags());
		needs = e.pin("needs", awst::makeUInt64BinOp(flags, awst::UInt64BinaryOperator::BitAnd, mask, loc));
	}
	auto create = createHelper(types, loc, routed);
	// The copy works on this program's storage, so the target must derive hashed slots with the same hash
	// (--storage-hash). A self-call runs this program itself. Whether the target's published program can still
	// change (its creator's key) is not checked here: its deployer rekeys the creator, and verifiers check that.
	if (!reuse)
		c.check(awst::makeNumericCompare(awst::makeUInt64BinOp(flags, awst::UInt64BinaryOperator::BitAnd,
			u64(ExecutionContext::sha256SlotsBit, loc), loc), awst::NumericComparison::Eq,
			u64(profile.storageHashSha256 ? ExecutionContext::sha256SlotsBit : 0, loc), loc),
			"delegatecall target was built with a different --storage-hash");

	std::vector<awst::CallArg> createValues{{std::nullopt, code}, {std::nullopt, length}};
	if (routed) createValues.push_back({std::nullopt, boxName()});
	creation->body.push_back(awst::makeAssignmentStatement(copy, awst::makeSubroutineCall(awst::SubroutineID{create},
		awst::WType::uint64Type(), loc, std::move(createValues)), loc));

	if (reuse)
	{
		creation->body.push_back(awst::makeExpressionStatement(awst::makeAppGlobalPut(activeKey(), copy, loc), loc));
		body.body.push_back(awst::makeAssignmentStatement(copy, awst::makeIntrinsicCall("app_global_get",
			awst::WType::uint64Type(), loc, {}, {activeKey()}), loc));
		body.body.push_back(awst::makeIfElse(awst::makeNumericCompare(copy, awst::NumericComparison::Eq, u64(0, loc), loc),
			std::move(creation), nullptr, loc));
	}
	else if (slotted)
	{
		// --reuse-delegate-copies: slots "__dlgc" ++ itob(code) ++ route ++ itob(slot) in the storage app hold
		// itob(copy) ++ needs ++ busy. One box read on the fast path: the first slot not running (a nested
		// delegatecall to the same program cannot re-enter its copy) gives the copy and its needs; an empty slot
		// gets a new copy (the program box is read only then). The slot is marked busy (__dlg_close frees it; a
		// revert rolls it back). Copies are kept: they hold no authority between calls.
		auto storage = [&] { return ExecutionContext::appId(types.program(), loc); };
		auto slot = var("__dlg_slot", awst::WType::uint64Type(), loc);
		auto key = var("__dlg_key", awst::WType::bytesType(), loc);
		auto value = var("__dlg_slotval", awst::WType::bytesType(), loc);
		auto found = var("__dlg_found", awst::WType::boolType(), loc);
		auto prefix = e.pin("slotprefix", awst::makeConcat(awst::makeConcat(
			awst::makeUtf8BytesConstant(ExecutionContext::reusedCopyPrefix, loc), awst::makeItob(code, loc), loc),
			selector, loc));
		body.body.push_back(awst::makeAssignmentStatement(slot, u64(0, loc), loc));
		body.body.push_back(awst::makeAssignmentStatement(copy, u64(0, loc), loc));
		auto loop = awst::makeBlock(loc, {awst::makeAssignmentStatement(key, awst::makeConcat(prefix, awst::makeItob(slot, loc), loc), loc)});
		auto got = awst::makeEvalOnce(awst::makeIntrinsicCall("app_box_get", bytesResult(), loc, {}, {storage(), key}), loc);
		loop->body.push_back(awst::makeAssignmentStatement(value, awst::makeTupleItem(got, 0, awst::WType::bytesType(), loc), loc));
		loop->body.push_back(awst::makeAssignmentStatement(found, awst::makeTupleItem(got, 1, awst::WType::boolType(), loc), loc));
		auto empty = awst::makeBlock(loc, {awst::makeLoopExit(loc)});
		loop->body.push_back(awst::makeIfElse(awst::makeNot(found, loc), std::move(empty), nullptr, loc));
		auto idle = awst::makeBlock(loc, {awst::makeAssignmentStatement(copy, awst::makeIntrinsicCall("extract_uint64",
			awst::WType::uint64Type(), loc, {}, {value, u64(0, loc)}), loc), awst::makeAssignmentStatement(needs,
			awst::makeIntrinsicCall("getbyte", awst::WType::uint64Type(), loc, {}, {value, u64(8, loc)}), loc), awst::makeLoopExit(loc)});
		loop->body.push_back(awst::makeIfElse(awst::makeNumericCompare(awst::makeIntrinsicCall("getbyte",
			awst::WType::uint64Type(), loc, {}, {value, u64(9, loc)}), awst::NumericComparison::Eq, u64(0, loc), loc),
			std::move(idle), nullptr, loc));
		loop->body.push_back(awst::makeAssignmentStatement(slot, awst::makeUInt64BinOp(slot,
			awst::UInt64BinaryOperator::Add, u64(1, loc), loc), loc));
		body.body.push_back(awst::makeWhileLoop(awst::makeTrue(loc), std::move(loop), loc));
		creation->body.push_back(awst::makeExpressionStatement(awst::makeIntrinsicCall("app_box_put", awst::WType::voidType(),
			loc, {}, {storage(), awst::makeUtf8BytesConstant(ExecutionContext::reusedCopyCount, loc),
				awst::makeItob(awst::makeUInt64BinOp(recordedCopies(types, loc), awst::UInt64BinaryOperator::Add,
					u64(1, loc), loc), loc)}), loc));
		body.body.push_back(awst::makeIfElse(awst::makeNumericCompare(copy, awst::NumericComparison::Eq, u64(0, loc), loc),
			std::move(creation), nullptr, loc));
		body.body.push_back(awst::makeExpressionStatement(awst::makeIntrinsicCall("app_box_put",
			awst::WType::voidType(), loc, {}, {storage(), key, awst::makeConcat(awst::makeConcat(awst::makeItob(copy, loc),
				awst::makeExtract(awst::makeItob(needs, loc), 7, 1, loc), loc), awst::makeBytesConstant({1}, loc), loc)}), loc));
	}
	else
		for (auto& statement: creation->body) body.body.push_back(std::move(statement));
	// What this program's self-calls can hand over at all (reuse): code for
	// an authority no site passes is left out.
	auto const program = programNeeds(types, reuse);
	// A copy handed the creator must not leave a family app behind (--reuse-delegate-copies:
	// snapshot only when it is handed, the recorded copies netted out).
	auto family = !program.creator ? u64(0, loc) : e.pin("family", !profile.reuseDelegateCopies
		? ExecutionContext::appsCreated(creator(loc), loc)
		: Expr(awst::makeConditional(e.needed(needs, ExecutionContext::NeedsCreator), familyApps(types, creator(loc), loc),
			u64(0, loc), awst::WType::uint64Type(), loc)));
	auto copyAddress = e.pin("address", ApplicationTarget::escrow(copy, "delegate copy has no address", loc));

	// 3a. The creator goes over before the call (the escrow goes with it).
	auto rekey = awst::makeBlock(loc, {awst::makeSubmitStatement({ExecutionContext::rekeyPayment(
		[&] { return creator(loc); }, copyAddress, loc)}, loc)});
	if (program.creator)
		body.body.push_back(awst::makeIfElse(e.needed(needs, ExecutionContext::NeedsCreator), std::move(rekey), nullptr, loc));
	// The context envelope: a CALL frame from this contract (self-calls), or
	// the inherited context (DELEGATECALL) with the resolved msg.sender (an
	// application's address; a verified xchain claim lives in the caller's
	// note, which the copy never sees: its own note is this envelope).
	// Every envelope carries the tag: foreign code may use transient storage, and a copy that serves a self-call
	// may itself DELEGATECALL (a linked library), which hands the tag on from its own envelope.
	auto note = reuse
		? ExecutionContext::envelope(types, code, loc, true,
			ExecutionContext::thisAddress(types.program(), awst::WType::bytesType(), loc),
			var("value", awst::WType::uint64Type(), loc), ExecutionContext::appId(types.program(), loc))
		: ExecutionContext::envelope(types, code, loc, true, awst::makeAsBytes(buildMessageSender(types, loc), loc));
	// 3b. The call, pending: the escrow goes over with the call itself
	// (RekeyTo is applied before the callee runs). Nothing may submit
	// another inner transaction before the caller's itxn_submit.
	pushRawOp(body.body, "itxn_begin", loc);
	pushItxnField(body.body, "TypeEnum", u64(6, loc), loc);
	pushItxnField(body.body, "Fee", u64(0, loc), loc);
	// Copies of this program send as the storage escrow they were handed.
	if (types.program().runsAsCopy())
		pushItxnField(body.body, "Sender", ExecutionContext::appAddress(types.program(), awst::WType::bytesType(), loc), loc);
	pushItxnField(body.body, "ApplicationID", copy, loc);
	if (program.escrow)
	{
		auto rekeyTo = awst::makeBlock(loc);
		pushItxnField(rekeyTo->body, "RekeyTo", copyAddress, loc);
		body.body.push_back(awst::makeIfElse(e.needed(needs, ExecutionContext::NeedsEscrow), std::move(rekeyTo), nullptr, loc));
	}
	pushItxnField(body.body, "Note", std::move(note), loc);
	// The copy reaches the storage app's boxes and the code app's immutables.
	pushItxnField(body.body, "Applications", ExecutionContext::appId(types.program(), loc), loc);
	pushItxnField(body.body, "Applications", code, loc);
	auto result = awst::makeTupleExpression(openResultType(types, slotted), loc);
	result->items = {copy, needs, family};
	if (slotted) result->items.push_back(var("__dlg_key", awst::WType::bytesType(), loc));
	body.body.push_back(awst::makeReturnStatement(std::move(result), loc));
}

/// The open helper for (code, mask[, route][, value]): __dlg_open, __dlg_open_routed or __dlg_open_self.
std::string openHelper(TypeMapper& types, awst::SourceLocation const& loc, bool reuse, bool routed, awst::WType const* openType)
{
	std::vector<awst::SubroutineArgument> args{{"code", awst::WType::uint64Type(), loc}, {"mask", awst::WType::uint64Type(), loc}};
	if (routed) args.emplace_back("route", awst::WType::bytesType(), loc);
	if (reuse) args.emplace_back("value", awst::WType::uint64Type(), loc);
	return outlinedHelper(types.artifacts(), reuse ? "delegate:open_self" : routed ? "delegate:open_routed" : "delegate:open",
		[&] { return std::string(reuse ? "__dlg_open_self" : routed ? "__dlg_open_routed" : "__dlg_open"); }, std::move(args),
		openType, false, loc, [&](awst::Block& body) { fillOpen(types, body, loc, reuse, routed); });
}

/// `__dlg_close(copy, needs, family)`: whatever went over is back (the creator
/// with us, the escrow with its own key at the top level or with us inside a
/// delegated run); delete D and check the family is as before.
void fillClose(TypeMapper& types, awst::Block& body, awst::SourceLocation const& loc, bool reuse)
{
	auto const& profile = types.profile();
	Emitter e{body.body, loc};
	// The call's return record, before any other inner transaction.
	auto result = ApplicationCall::capture(types, loc, body.body);
	auto copy = var("copy", awst::WType::uint64Type(), loc);
	auto needs = var("needs", awst::WType::uint64Type(), loc);
	auto const program = programNeeds(types, reuse);
	if (program.creator)
		e.check(awst::makeBoolBinOp(awst::makeNot(e.needed(needs, ExecutionContext::NeedsCreator), loc),
			awst::BinaryBooleanOperator::Or, awst::makeBytesComparison(ExecutionContext::authAddr(creator(loc), loc),
				awst::EqualityComparison::Eq, selfBytes(loc), loc), loc), "delegatecall did not return the creator");
	if (program.escrow)
	{
	auto escrow = ExecutionContext::appAddress(types.program(), awst::WType::bytesType(), loc);
	auto topLevel = awst::makeBytesComparison(escrow, awst::EqualityComparison::Eq, selfBytes(loc), loc);
	auto expected = awst::makeConditional(std::move(topLevel),
		awst::makeGlobal("ZeroAddress", awst::WType::bytesType(), loc), selfBytes(loc), awst::WType::bytesType(), loc);
	e.check(awst::makeBytesComparison(ExecutionContext::authAddr(
		ExecutionContext::appAddress(types.program(), awst::WType::bytesType(), loc), loc),
		awst::EqualityComparison::Eq, std::move(expected), loc), "delegatecall did not return the storage escrow");
	}
	// Only a copy holding the creator can create (or leave) a family app.
	if (program.creator)
	{
		Expr same = awst::makeNumericCompare(familyApps(types, creator(loc), loc), awst::NumericComparison::Eq,
			var("family", awst::WType::uint64Type(), loc), loc);
		if (profile.reuseDelegateCopies)
			same = awst::makeBoolBinOp(awst::makeNot(e.needed(needs, ExecutionContext::NeedsCreator), loc),
				awst::BinaryBooleanOperator::Or, std::move(same), loc);
		e.check(std::move(same), "delegatecall left an application in the storage family");
	}
	// A reused self-call copy is deleted at the program's exit.
	if (!reuse && profile.reuseDelegateCopies)
		// --reuse-delegate-copies: kept for the next call; its slot is free again.
		body.body.push_back(awst::makeExpressionStatement(awst::makeIntrinsicCall("app_box_put", awst::WType::voidType(),
			loc, {}, {ExecutionContext::appId(types.program(), loc), var("key", awst::WType::bytesType(), loc),
				awst::makeConcat(awst::makeConcat(awst::makeItob(copy, loc), awst::makeExtract(awst::makeItob(needs, loc), 7, 1, loc),
					loc), awst::makeBytesConstant({0}, loc), loc)}), loc));
	else if (!reuse) body.body.push_back(ExecutionContext::deleteCopy(copy, loc));
	body.body.push_back(awst::makeReturnStatement(std::move(result), loc));
}
} // namespace

Expr DelegateCall::submit(TypeMapper& types, Expr target, Expr arguments,
	awst::SourceLocation const& loc, Statements& out, std::optional<Frame> frame, Expr sendArguments)
{
	Emitter e{out, loc};
	// Copies of this program run DelegateCall themselves: the escrow sends,
	// the creator creates the nested copy.
	types.artifacts().noteDelegateNeed(ExecutionContext::NeedsEscrow | ExecutionContext::NeedsCreator);
	auto code = e.pin("target", awst::makeAsUInt64(std::move(target), loc));
	// No arguments: a bare call (receive/fallback).
	auto const* tuple = dynamic_cast<awst::TupleExpression const*>(arguments.get());
	auto args = tuple && tuple->items.empty() ? nullptr : e.pin("args", std::move(arguments));

	// --reentrant-calls: a delegatecall is a call-out too: a call back into this app while the copy runs
	// goes to the next frame, merged when the copy returns.
	Expr callOut;
	if (types.profile().reentrantCalls && types.program().delegatable)
		callOut = ReentryOverlay::beginCallOut(types, loc, out);
	if (auto on = ExecutionContext::familyAccess(types, true, loc)) out.push_back(std::move(on));
	// 1-2: __dlg_open (copy, authorities to hand over; the call begun).
	bool const reuse = frame.has_value();
	// Self CALL copies are reused per transaction: one program for all.
	bool const routed = types.profile().delegateRoutes && !reuse;
	std::vector<awst::CallArg> openValues{{std::nullopt, code}, {std::nullopt, u64(frame ? frame->needs : 3u, loc)}};
	if (routed)
	{
		// The selector: the first argument (a bare call has none).
		auto const* argTypes = args ? dynamic_cast<awst::WTuple const*>(args->wtype) : nullptr;
		auto route = !args ? Expr(awst::makeBytesConstant({}, loc))
			: argTypes ? awst::makeTupleItem(args, 0, argTypes->types().front(), loc) : args;
		openValues.push_back({std::nullopt, awst::makeAsBytes(std::move(route), loc)});
	}
	if (reuse)
		openValues.push_back({std::nullopt, frame->value});
	bool const slotted = !reuse && types.profile().reuseDelegateCopies;
	auto const* openType = openResultType(types, slotted);
	auto open = openHelper(types, loc, reuse, routed, openType);
	auto opened = e.pin("opened", awst::makeSubroutineCall(awst::SubroutineID{open}, openType, loc, std::move(openValues)));
	auto item = [&](int i, awst::WType const* type) { return awst::makeTupleItem(opened, i, type, loc); };
	auto copy = e.pin("copy", item(0, awst::WType::uint64Type()));

	// 3. Call: the arguments onto the transaction __dlg_open began. Only
	// pinned values: evaluating one here could submit inside the open group.
	solAssert(!args || dynamic_cast<awst::VarExpression const*>(args.get()), "delegate call arguments must be pinned");
	if (args)
	{
		auto guarded = awst::makeBlock(loc);
		auto& fields = sendArguments ? guarded->body : out;
		auto const* argTypes = dynamic_cast<awst::WTuple const*>(args->wtype);
		if (!argTypes) pushItxnField(fields, "ApplicationArgs", args, loc);
		else
			for (size_t i = 0; i < argTypes->types().size(); ++i)
				pushItxnField(fields, "ApplicationArgs", awst::makeTupleItem(args, static_cast<int>(i), argTypes->types()[i], loc), loc);
		if (sendArguments) out.push_back(awst::makeIfElse(std::move(sendArguments), std::move(guarded), nullptr, loc));
	}
	pushRawOp(out, "itxn_submit", loc);

	// 4. __dlg_close: the return record, authorities back, D gone (or kept).
	std::vector<awst::SubroutineArgument> closeArgs{{"copy", awst::WType::uint64Type(), loc},
		{"needs", awst::WType::uint64Type(), loc}, {"family", awst::WType::uint64Type(), loc}};
	std::vector<awst::CallArg> closeValues{{std::nullopt, copy}, {std::nullopt, item(1, awst::WType::uint64Type())},
		{std::nullopt, item(2, awst::WType::uint64Type())}};
	if (slotted)
	{
		closeArgs.emplace_back("key", awst::WType::bytesType(), loc);
		closeValues.push_back({std::nullopt, item(3, awst::WType::bytesType())});
	}
	auto close = outlinedHelper(types.artifacts(), reuse ? "delegate:close_self" : "delegate:close",
		[&] { return std::string(reuse ? "__dlg_close_self" : "__dlg_close"); }, closeArgs, awst::WType::bytesType(),
		false, loc, [&](awst::Block& body) { fillClose(types, body, loc, reuse); });
	auto result = e.pin("result", awst::makeSubroutineCall(awst::SubroutineID{close}, awst::WType::bytesType(), loc,
		std::move(closeValues)));
	if (auto off = ExecutionContext::familyAccess(types, false, loc)) out.push_back(std::move(off));
	if (callOut)
		ReentryOverlay::endCallOut(types, std::move(callOut), loc, out);
	return result;
}

Expr DelegateCall::createCopy(TypeMapper& types, awst::SourceLocation const& loc, Statements& out)
{
	// A delegate copy of this app's own code, opened like a DELEGATECALL's (its "__rent" hold call halting
	// at once) and never closed: kept by the caller (a frame app).
	Emitter c{out, loc};
	auto self = [&] { return ExecutionContext::appId(types.program(), loc); };
	bool const routed = types.profile().delegateRoutes;
	bool const slotted = types.profile().reuseDelegateCopies;
	std::vector<awst::CallArg> openValues{{std::nullopt, self()}, {std::nullopt, u64(0, loc)}};
	if (routed)
		openValues.push_back({std::nullopt, awst::makeUtf8BytesConstant(ExecutionContext::reentryHoldArg, loc)});
	auto const* openType = openResultType(types, slotted);
	auto open = openHelper(types, loc, false, routed, openType);
	auto opened = c.pin("rent", awst::makeSubroutineCall(awst::SubroutineID{open}, openType, loc, std::move(openValues)));
	pushItxnField(out, "ApplicationArgs", awst::makeUtf8BytesConstant(ExecutionContext::reentryHoldArg, loc), loc);
	pushRawOp(out, "itxn_submit", loc);
	return c.pin("copy", awst::makeTupleItem(opened, 0, awst::WType::uint64Type(), loc));
}

} // namespace puyasol::builder
