#include "builder/avm/ReentryOverlay.h"

#include "awst/StatementWalk.h"

#include "builder/avm/BuildArtifacts.h"
#include "builder/calls/DelegateCall.h"
#include "builder/storage/TransientStorage.h"
#include "builder/storage/slot/SlotHandleAccess.h"
#include "builder/solc/SourceAnalysis.h"
#include "builder/types/ApplicationTarget.h"
#include "builder/avm/ExecutionContext.h"
#include "builder/types/ScratchLayout.h"
#include "builder/types/TypeMapper.h"

#include <functional>

namespace puyasol::builder
{

namespace
{
using Expr = ReentryOverlay::Expr;
using Statements = ReentryOverlay::Statements;
using Block = std::shared_ptr<awst::Block>;

/// The overlay index box "__ovx": a bit filter of this many bytes, then the entries (name length, name, state).
/// A read in a frame asks every frame above it whether it holds the box; nearly every answer is no, and the
/// filter gives it without walking the entries (a box's bit is set when its entry is added, never cleared).
constexpr uint64_t filterBytes = 64;
/// What A pays a frame app when it creates it: the frame's own minimum balance and the deposits of the copies it holds.
/// A frame whose copies need more takes the rest from A's escrow while it runs (__ov_settle) and gives back what it
/// holds above this when it drops its old copies (ReentryOverlay::enterFrame).
constexpr uint64_t frameFunding = 1'000'000;

awst::WType const* U64() { return awst::WType::uint64Type(); }
awst::WType const* BYTES() { return awst::WType::bytesType(); }
awst::WType const* BOOL() { return awst::WType::boolType(); }
awst::WTuple const* bytesFound() { return awst::withFlag(BYTES()); }
awst::WTuple const* u64Found() { return awst::withFlag(U64()); }

/// AWST shorthand at one location.
struct A
{
	awst::SourceLocation const& loc;

	Expr u64(uint64_t v) const { return awst::makeIntegerConstant(std::to_string(v), loc); }
	Expr str(char const* s) const { return awst::makeUtf8BytesConstant(s, loc); }
	Expr u(char const* n) const { return awst::makeVarExpression(n, U64(), loc); }
	Expr b(char const* n) const { return awst::makeVarExpression(n, BYTES(), loc); }
	Expr op(char const* name, awst::WType const* type, std::vector<Expr> args) const
	{
		auto call = awst::makeIntrinsicCall(name, type, loc);
		for (auto& a: args) call->stackArgs.push_back(std::move(a));
		return call;
	}
	Expr item(Expr tuple, int i, awst::WType const* type) const { return awst::makeTupleItem(std::move(tuple), i, type, loc); }
	Expr once(Expr e) const { return awst::makeEvalOnce(std::move(e), loc); }
	Expr add(Expr a, Expr b) const { return awst::makeUInt64BinOp(std::move(a), awst::UInt64BinaryOperator::Add, std::move(b), loc); }
	Expr sub(Expr a, Expr b) const { return awst::makeUInt64BinOp(std::move(a), awst::UInt64BinaryOperator::Sub, std::move(b), loc); }
	Expr mul(Expr a, Expr b) const { return awst::makeUInt64BinOp(std::move(a), awst::UInt64BinaryOperator::Mult, std::move(b), loc); }
	Expr div(Expr a, Expr b) const { return awst::makeUInt64BinOp(std::move(a), awst::UInt64BinaryOperator::FloorDiv, std::move(b), loc); }
	Expr cmp(Expr a, awst::NumericComparison c, Expr b) const { return awst::makeNumericCompare(std::move(a), c, std::move(b), loc); }
	Expr eq(Expr a, Expr b) const { return cmp(std::move(a), awst::NumericComparison::Eq, std::move(b)); }
	Expr ne(Expr a, Expr b) const { return cmp(std::move(a), awst::NumericComparison::Ne, std::move(b)); }
	Expr beq(Expr a, Expr b) const { return awst::makeBytesComparison(std::move(a), awst::EqualityComparison::Eq, std::move(b), loc); }
	Expr band(Expr a, Expr b) const { return awst::makeBoolBinOp(std::move(a), awst::BinaryBooleanOperator::And, std::move(b), loc); }
	Expr byte1(Expr v) const { return awst::makeExtract(awst::makeItob(std::move(v), loc), 7, 1, loc); }
	Expr self() const { return awst::makeGlobal("CurrentApplicationID", U64(), loc); }
	Expr call(std::string const& id, awst::WType const* type, std::vector<Expr> args) const
	{
		auto c = awst::makeSubroutineCall(awst::SubroutineID{id}, type, loc);
		for (auto& a: args) c->args.push_back({std::nullopt, std::move(a)});
		return c;
	}

	std::shared_ptr<awst::Statement> set(Expr target, Expr value) const { return awst::makeAssignmentStatement(std::move(target), std::move(value), loc); }
	std::shared_ptr<awst::Statement> stmt(Expr e) const { return awst::makeExpressionStatement(std::move(e), loc); }
	std::shared_ptr<awst::Statement> ret(Expr e = nullptr) const { return awst::makeReturnStatement(std::move(e), loc); }
	std::shared_ptr<awst::Statement> when(Expr c, Block then, Block otherwise = nullptr) const
	{
		return awst::makeIfElse(std::move(c), std::move(then), std::move(otherwise), loc);
	}
	Block block(std::vector<std::shared_ptr<awst::Statement>> statements) const { return awst::makeBlock(loc, std::move(statements)); }
	/// app_global_get_ex(app, key) as (value, exists) -> value or 0.
	Expr globalOr0(Expr app, Expr key) const { return ExecutionContext::globalUintOr0(std::move(app), std::move(key), loc); }
	/// A key's bit in the filter, from its last two bytes x: a storage page is named by its first slot, a multiple of
	/// kEvmSlotsPerPage (64), so x ^ (x >> 6) brings the page number into the bits kept, modulo the filter's bits;
	/// a one-byte key (the transient index) its byte.
	Expr filterBit(Expr key) const
	{
		auto len = [&] { return awst::makeLen(key, loc); };
		auto last = once(op("extract_uint16", U64(), {key, sub(len(), u64(2))}));
		auto mixed = awst::makeUInt64BinOp(last, awst::UInt64BinaryOperator::BitXor,
			awst::makeUInt64BinOp(last, awst::UInt64BinaryOperator::RShift, u64(6), loc), loc);
		return awst::makeConditional(cmp(len(), awst::NumericComparison::Gte, u64(2)),
			awst::makeUInt64BinOp(std::move(mixed), awst::UInt64BinaryOperator::BitAnd, u64(filterBytes * 8 - 1), loc),
			op("getbyte", U64(), {key, u64(0)}), U64(), loc);
	}
	Expr chain() const { return awst::makeIntrinsicCall("load", BYTES(), loc, {ScratchLayout::frameChainSlot}); }
	Expr depth() const { return awst::makeIntrinsicCall("load", U64(), loc, {ScratchLayout::frameDepthSlot}); }
	/// for each "__ovx" entry of `index` (a bytes variable): `visit(name, state)`.
	std::shared_ptr<awst::Statement> forEachEntry(char const* index, std::function<void(Statements&, Expr, Expr)> const& visit) const
	{
		Statements outer;
		outer.push_back(set(u("__ovi"), u64(filterBytes)));
		auto bodyBlock = awst::makeBlock(loc);
		auto& body = bodyBlock->body;
		body.push_back(set(u("__ovl"), op("getbyte", U64(), {b(index), u("__ovi")})));
		body.push_back(set(b("__ovn"), awst::makeExtract3(b(index), add(u("__ovi"), u64(1)), u("__ovl"), loc)));
		body.push_back(set(u("__ovs"), op("getbyte", U64(), {b(index), add(add(u("__ovi"), u64(1)), u("__ovl"))})));
		visit(body, b("__ovn"), u("__ovs"));
		body.push_back(set(u("__ovi"), add(add(u("__ovi"), u64(2)), u("__ovl"))));
		outer.push_back(awst::makeWhileLoop(cmp(u("__ovi"), awst::NumericComparison::Lt, awst::makeLen(b(index), loc)),
			std::move(bodyBlock), loc));
		return block(std::move(outer));
	}
};

std::string helper(TypeMapper& types, std::string const& name, std::vector<awst::SubroutineArgument> args,
	awst::WType const* ret, awst::SourceLocation const& loc, std::function<void(awst::Block&)> const& fill)
{
	return outlinedHelper(types.artifacts(), "overlay:" + name, [&] { return name; }, std::move(args), ret, false, loc, fill);
}

awst::SubroutineArgument arg(char const* n, awst::WType const* t, awst::SourceLocation const& loc) { return {n, t, loc}; }

/// __ov_find(app, key) -> position of the entry's state byte + 1 in app's "__ovx", 0 when absent.
std::string findHelper(TypeMapper& types, awst::SourceLocation const& loc)
{
	return helper(types, "__ov_find", {arg("app", U64(), loc), arg("key", BYTES(), loc)}, U64(), loc, [&](awst::Block& body) {
		A a{loc};
		auto got = a.once(a.op("app_box_get", bytesFound(), {a.u("app"), a.str(ExecutionContext::overlayIndexBox)}));
		body.body.push_back(a.when(awst::makeNot(a.item(got, 1, BOOL()), loc), a.block({a.ret(a.u64(0))})));
		body.body.push_back(a.set(a.b("__ovx_"), a.item(got, 0, BYTES())));
		// the filter: a box whose bit is clear has no entry
		body.body.push_back(a.when(a.eq(a.op("getbit", U64(), {a.b("__ovx_"), a.filterBit(a.b("key"))}), a.u64(0)),
			a.block({a.ret(a.u64(0))})));
		body.body.push_back(a.forEachEntry("__ovx_", [&](Statements& s, Expr name, Expr) {
			s.push_back(a.when(a.beq(name, a.b("key")),
				a.block({a.ret(a.add(a.add(a.add(a.u("__ovi"), a.u64(1)), a.u("__ovl")), a.u64(1)))})));
		}));
		body.body.push_back(a.ret(a.u64(0)));
	});
}

/// __ov_state(app, key) -> what frame `app`'s overlay holds for box `key`: 0 nothing, 1 a copy, 2 deleted there.
/// The filter answers "nothing" for most boxes; a listed box that exists in the frame is its copy (a frame's
/// boxes are its copies and its index, and a frame drops stale ones when it is entered); only a box that is listed
/// and does not exist (deleted in the frame, or one that shares its bit with another) walks the entries.
std::string stateHelper(TypeMapper& types, awst::SourceLocation const& loc)
{
	return helper(types, "__ov_state", {arg("app", U64(), loc), arg("key", BYTES(), loc)}, U64(), loc, [&](awst::Block& body) {
		A a{loc};
		auto got = a.once(a.op("app_box_get", bytesFound(), {a.u("app"), a.str(ExecutionContext::overlayIndexBox)}));
		body.body.push_back(a.when(awst::makeNot(a.item(got, 1, BOOL()), loc), a.block({a.ret(a.u64(0))})));
		body.body.push_back(a.set(a.b("__ovx_"), a.item(got, 0, BYTES())));
		body.body.push_back(a.when(a.eq(a.op("getbit", U64(), {a.b("__ovx_"), a.filterBit(a.b("key"))}), a.u64(0)),
			a.block({a.ret(a.u64(0))})));
		body.body.push_back(a.when(a.item(a.op("app_box_len", u64Found(), {a.u("app"), a.b("key")}), 1, BOOL()),
			a.block({a.ret(a.u64(1))})));
		body.body.push_back(a.forEachEntry("__ovx_", [&](Statements& s, Expr name, Expr state) {
			s.push_back(a.when(a.beq(name, a.b("key")), a.block({a.ret(state)})));
		}));
		body.body.push_back(a.ret(a.u64(0)));
	});
}

/// __ov_owner(key) -> the app holding the current version of box `key`: this frame, the nearest frame above
/// it with an entry for it (copy or tombstone), else A.
std::string ownerHelper(TypeMapper& types, awst::SourceLocation const& loc)
{
	auto find = stateHelper(types, loc);
	return helper(types, "__ov_owner", {arg("key", BYTES(), loc)}, U64(), loc, [&](awst::Block& body) {
		A a{loc};
		body.body.push_back(a.when(a.ne(a.call(find, U64(), {a.self(), a.b("key")}), a.u64(0)), a.block({a.ret(a.self())})));
		body.body.push_back(a.set(a.b("__ovc"), a.chain()));
		body.body.push_back(a.set(a.u("__ovj"), a.sub(a.div(awst::makeLen(a.b("__ovc"), loc), a.u64(8)), a.u64(1))));
		auto step = a.block({});
		step->body.push_back(a.set(a.u("__ova"), a.op("extract_uint64", U64(), {a.b("__ovc"), a.mul(a.u("__ovj"), a.u64(8))})));
		step->body.push_back(a.when(a.ne(a.call(find, U64(), {a.u("__ova"), a.b("key")}), a.u64(0)), a.block({a.ret(a.u("__ova"))})));
		step->body.push_back(a.set(a.u("__ovj"), a.sub(a.u("__ovj"), a.u64(1))));
		body.body.push_back(awst::makeWhileLoop(a.cmp(a.u("__ovj"), awst::NumericComparison::Gt, a.u64(0)), std::move(step), loc));
		body.body.push_back(a.ret(a.op("extract_uint64", U64(), {a.b("__ovc"), a.u64(0)})));
	});
}

Expr contextEscrow(TypeMapper& types, awst::SourceLocation const& loc);

/// __ov_settle(): what this frame's copies need above its balance, paid from A's escrow, which the frame holds while
/// it runs (the AVM checks an account's minimum balance at the end of the call). Called at every exit
/// (ReentryOverlay::finishProgram); nothing outside a frame.
std::string settleHelper(TypeMapper& types, awst::SourceLocation const& loc)
{
	return helper(types, "__ov_settle", {}, awst::WType::voidType(), loc, [&](awst::Block& body) {
		A a{loc};
		auto self = [&] { return awst::makeGlobal("CurrentApplicationAddress", awst::WType::accountType(), loc); };
		auto pay = awst::makeInnerTxnFields(1, loc);
		pay->fields["Sender"] = contextEscrow(types, loc);
		pay->fields["Receiver"] = self();
		pay->fields["Amount"] = a.sub(a.u("__ovneed"), a.u("__ovhave"));
		auto settle = a.block({
			a.set(a.u("__ovneed"), ExecutionContext::acctParam("AcctMinBalance", self(), U64(), loc)),
			a.set(a.u("__ovhave"), ExecutionContext::balance(self(), loc)),
			a.when(a.cmp(a.u("__ovneed"), awst::NumericComparison::Gt, a.u("__ovhave")),
				a.block({awst::makeSubmitStatement({std::move(pay)}, loc)}))});
		body.body.push_back(a.when(a.ne(a.depth(), a.u64(0)), std::move(settle)));
		body.body.push_back(a.ret());
	});
}

/// __ov_mark(key, state): record box `key` in this frame's index (1 = a copy here, 2 = deleted here). Every copy and
/// entry a frame creates is recorded here, so a program with it settles its deposits at its exits.
std::string markHelper(TypeMapper& types, awst::SourceLocation const& loc)
{
	settleHelper(types, loc);
	auto find = findHelper(types, loc);
	return helper(types, "__ov_mark", {arg("key", BYTES(), loc), arg("state", U64(), loc)}, awst::WType::voidType(), loc,
		[&](awst::Block& body) {
			A a{loc};
			auto idx = [&] { return a.str(ExecutionContext::overlayIndexBox); };
			// already so (the usual case: one more write to a box the frame copied): nothing to record
			body.body.push_back(a.set(a.u("__ovst"), a.call(stateHelper(types, loc), U64(), {a.self(), a.b("key")})));
			body.body.push_back(a.when(a.eq(a.u("__ovst"), a.u("state")), a.block({a.ret()})));
			// listed with the other state: its entry's state byte
			body.body.push_back(a.when(a.ne(a.u("__ovst"), a.u64(0)), a.block({
				a.set(a.u("__ovp"), a.call(find, U64(), {a.self(), a.b("key")})),
				a.stmt(a.op("box_replace", awst::WType::voidType(), {idx(), a.sub(a.u("__ovp"), a.u64(1)), a.byte1(a.u("state"))})),
				a.ret()})));
			body.body.push_back(a.set(a.b("__ove"), awst::makeConcat(awst::makeConcat(
				a.byte1(awst::makeLen(a.b("key"), loc)), a.b("key"), loc), a.byte1(a.u("state")), loc)));
			auto len = a.once(a.op("box_len", u64Found(), {idx()}));
			body.body.push_back(a.set(a.u("__ovbit"), a.filterBit(a.b("key"))));
			auto byteAt = [&] { return a.div(a.u("__ovbit"), a.u64(8)); };
			body.body.push_back(a.when(a.item(len, 1, BOOL()), a.block({
				a.set(a.u("__ovn_"), a.item(len, 0, U64())),
				a.stmt(a.op("box_resize", awst::WType::voidType(), {idx(), a.add(a.u("__ovn_"), awst::makeLen(a.b("__ove"), loc))})),
				a.stmt(a.op("box_replace", awst::WType::voidType(), {idx(), a.u("__ovn_"), a.b("__ove")})),
				a.stmt(a.op("box_replace", awst::WType::voidType(), {idx(), byteAt(), a.op("setbit", BYTES(),
					{a.op("box_extract", BYTES(), {idx(), byteAt(), a.u64(1)}),
						awst::makeUInt64BinOp(a.u("__ovbit"), awst::UInt64BinaryOperator::Mod, a.u64(8), loc), a.u64(1)})}))}),
				a.block({a.stmt(a.op("box_put", awst::WType::voidType(), {idx(), awst::makeConcat(a.op("setbit", BYTES(),
					{awst::makeBzero(filterBytes, loc), a.u("__ovbit"), a.u64(1)}), a.b("__ove"), loc)}))})));
			body.body.push_back(a.ret());
		});
}

/// __ov_cow(key): this frame's own copy of box `key` (copied from its current owner on first write).
std::string cowHelper(TypeMapper& types, awst::SourceLocation const& loc)
{
	auto find = stateHelper(types, loc);
	auto owner = ownerHelper(types, loc);
	auto mark = markHelper(types, loc);
	return helper(types, "__ov_cow", {arg("key", BYTES(), loc)}, awst::WType::voidType(), loc, [&](awst::Block& body) {
		A a{loc};
		// A copy already (state 1): nothing to do. Deleted in this frame (state 2): the frame is the owner and holds
		// no box, so nothing is copied and the entry becomes a copy again, as a deleted box is created anew.
		body.body.push_back(a.when(a.eq(a.call(find, U64(), {a.self(), a.b("key")}), a.u64(1)), a.block({a.ret()})));
		// The owner's version first (this frame has none yet), then the entry, then the copy: __ov_state takes a
		// listed box that exists for a copy, so the box must not exist before its entry does.
		auto got = a.once(a.op("app_box_get", bytesFound(), {a.call(owner, U64(), {a.b("key")}), a.b("key")}));
		body.body.push_back(a.set(awst::makeVarExpression("__ovc_has", BOOL(), loc), a.item(got, 1, BOOL())));
		body.body.push_back(a.set(a.b("__ovc_val"), a.item(got, 0, BYTES())));
		body.body.push_back(a.stmt(a.call(mark, awst::WType::voidType(), {a.b("key"), a.u64(1)})));
		body.body.push_back(a.when(awst::makeVarExpression("__ovc_has", BOOL(), loc),
			a.block({a.stmt(a.op("box_put", awst::WType::voidType(), {a.b("key"), a.b("__ovc_val")}))})));
		body.body.push_back(a.ret());
	});
}

/// put / delete into this frame's own overlay (used by the overlay ops and by a frame's merge).
std::string putHelper(TypeMapper& types, awst::SourceLocation const& loc)
{
	auto mark = markHelper(types, loc);
	return helper(types, "__ov_put", {arg("key", BYTES(), loc), arg("value", BYTES(), loc)}, awst::WType::voidType(), loc,
		[&](awst::Block& body) {
			A a{loc};
			body.body.push_back(a.stmt(a.call(mark, awst::WType::voidType(), {a.b("key"), a.u64(1)})));
			auto len = a.once(a.op("box_len", u64Found(), {a.b("key")}));
			body.body.push_back(a.when(a.band(a.item(len, 1, BOOL()), a.ne(a.item(len, 0, U64()), awst::makeLen(a.b("value"), loc))),
				a.block({a.stmt(a.op("box_del", BOOL(), {a.b("key")}))})));
			body.body.push_back(a.stmt(a.op("box_put", awst::WType::voidType(), {a.b("key"), a.b("value")})));
			body.body.push_back(a.ret());
		});
}

std::string delHelper(TypeMapper& types, awst::SourceLocation const& loc)
{
	auto owner = ownerHelper(types, loc);
	auto mark = markHelper(types, loc);
	return helper(types, "__ov_del", {arg("key", BYTES(), loc)}, BOOL(), loc, [&](awst::Block& body) {
		A a{loc};
		body.body.push_back(a.set(a.u("__ovo"), a.call(owner, U64(), {a.b("key")})));
		auto len = a.once(a.op("app_box_len", u64Found(), {a.u("__ovo"), a.b("key")}));
		body.body.push_back(a.set(awst::makeVarExpression("__ovx_had", BOOL(), loc), a.item(len, 1, BOOL())));
		body.body.push_back(a.stmt(a.call(mark, awst::WType::voidType(), {a.b("key"), a.u64(2)})));
		body.body.push_back(a.stmt(a.op("box_del", BOOL(), {a.b("key")})));
		body.body.push_back(a.ret(awst::makeVarExpression("__ovx_had", BOOL(), loc)));
	});
}

/// The storage app of the program running (A itself, or the app a copy / frame runs for).
Expr contextApp(A const& a)
{
	return awst::makeIntrinsicCall("load", U64(), a.loc, {ScratchLayout::contextAppSlot});
}

/// __ov_sess(app, of_a) -> the session a frame serving `app` records: app's call-out count, for A (`of_a`) plus
/// 2^32 x its delegate copies' call-outs (ExecutionContext::copySessionBox).
std::string sessionHelper(TypeMapper& types, awst::SourceLocation const& loc)
{
	return helper(types, "__ov_sess", {arg("app", U64(), loc), arg("of_a", BOOL(), loc)}, U64(), loc, [&](awst::Block& body) {
		A a{loc};
		body.body.push_back(a.set(a.u("__ovss"), a.globalOr0(a.u("app"), a.str(ExecutionContext::callOutKey))));
		auto sub = a.once(a.op("app_box_get", bytesFound(), {a.u("app"), a.str(ExecutionContext::copySessionBox)}));
		body.body.push_back(a.when(awst::makeVarExpression("of_a", BOOL(), loc), a.block({
			a.when(a.item(sub, 1, BOOL()), a.block({a.set(a.u("__ovss"), a.add(a.u("__ovss"),
				a.mul(a.op("btoi", U64(), {a.item(sub, 0, BYTES())}), a.u64(1ull << 32))))}))})));
		body.body.push_back(a.ret(a.u("__ovss")));
	});
}

/// __ov_bump(): a DELEGATECALL's copy starts a new session of A's frames (its call-out begins, or its merge of
/// the frame that served the call-out is done: A's own merge must not apply those copies again).
std::string bumpHelper(TypeMapper& types, awst::SourceLocation const& loc)
{
	return helper(types, "__ov_bump", {}, awst::WType::voidType(), loc, [&](awst::Block& body) {
		A a{loc};
		auto got = a.once(SlotHandleAccess::boxOp("box_get", bytesFound(),
			{a.str(ExecutionContext::copySessionBox)}, true, loc));
		body.body.push_back(a.set(a.u("__ovbn"), a.u64(1)));
		body.body.push_back(a.when(a.item(got, 1, BOOL()),
			a.block({a.set(a.u("__ovbn"), a.add(a.op("btoi", U64(), {a.item(got, 0, BYTES())}), a.u64(1)))})));
		body.body.push_back(a.stmt(SlotHandleAccess::boxOp("box_put", awst::WType::voidType(),
			{a.str(ExecutionContext::copySessionBox), awst::makeItob(a.u("__ovbn"), loc)}, true, loc)));
		body.body.push_back(a.ret());
	});
}

/// The key of A's frame app at `depth` ("__f" ++ digit).
Expr frameKey(A const& a, Expr depth)
{
	return awst::makeConcat(a.str(ExecutionContext::frameKeyPrefix), a.byte1(a.add(std::move(depth), a.u64('0'))), a.loc);
}

Expr escrowOf(A const& a, Expr app)
{
	return ApplicationTarget::existingEscrow(std::move(app), a.loc);
}

Expr contextEscrow(TypeMapper& types, awst::SourceLocation const& loc)
{
	return ExecutionContext::appAddress(types.program(), awst::WType::accountType(), loc);
}

} // namespace

ReentryOverlay::Expr ReentryOverlay::boxOp(TypeMapper& types, std::string const& op, awst::WType const* type,
	std::vector<Expr> args, awst::SourceLocation const& loc)
{
	A a{loc};
	auto const* VOID = awst::WType::voidType();
	// parameters after the key, per op
	std::vector<awst::SubroutineArgument> params{arg("key", BYTES(), loc)};
	std::vector<Expr> rest;
	auto param = [&](char const* name, awst::WType const* type) {
		params.push_back(arg(name, type, loc));
		rest.push_back(type == U64() ? a.u(name) : a.b(name));
	};
	if (op == "box_extract") { param("offset", U64()); param("length", U64()); }
	else if (op == "box_create" || op == "box_resize") param("size", U64());
	else if (op == "box_replace") { param("offset", U64()); param("bytes", BYTES()); }
	else if (op == "box_splice") { param("offset", U64()); param("length", U64()); param("bytes", BYTES()); }
	else if (op == "box_put") param("value", BYTES());
	else if (op != "box_len" && op != "box_get" && op != "box_del")
		throw std::logic_error("--reentrant-calls: unsupported storage box op " + op);
	auto keyed = [&](std::vector<Expr> all) {
		all.push_back(a.b("key"));
		for (auto const& r: rest) all.push_back(r);
		return all;
	};
	auto forward = [&](Expr app) { return a.op(("app_" + op).c_str(), type, keyed({std::move(app)})); };
	auto finish = [&](awst::Block& body, Expr result) {
		if (type == VOID) { body.body.push_back(a.stmt(std::move(result))); body.body.push_back(a.ret()); }
		else body.body.push_back(a.ret(std::move(result)));
	};
	auto id = helper(types, "__ovb_" + op, params, type, loc, [&](awst::Block& body) {
		// a copy not running as a re-entry frame (a DELEGATECALL's): the storage app's boxes directly
		auto direct = awst::makeBlock(loc);
		finish(*direct, SlotHandleAccess::boxOp(op, type, keyed({}), true, loc));
		body.body.push_back(a.when(a.eq(a.depth(), a.u64(0)), std::move(direct)));
		if (op == "box_len" || op == "box_get" || op == "box_extract")
			finish(body, forward(a.call(ownerHelper(types, loc), U64(), {a.b("key")})));       // read: its current owner
		else if (op == "box_put")
			finish(body, a.call(putHelper(types, loc), VOID, {a.b("key"), a.b("value")}));
		else if (op == "box_del")
			finish(body, a.call(delHelper(types, loc), BOOL(), {a.b("key")}));
		else
		{
			// create / resize / replace / splice: on this frame's own copy
			body.body.push_back(a.stmt(a.call(cowHelper(types, loc), VOID, {a.b("key")})));
			finish(body, a.op(op.c_str(), type, keyed({})));
		}
	});
	return a.call(id, type, std::move(args));
}

ReentryOverlay::Expr ReentryOverlay::beginCallOut(TypeMapper& types, awst::SourceLocation const& loc, Statements& out)
{
	A a{loc};
	auto const& program = types.program();
	auto next = awst::makeVarExpression(awst::generatedName("__ov_next"), U64(), loc);
	auto key = [&](char const* k) { return a.str(k); };
	// one shared helper per program (__ov_begin): the next frame, made the target of re-entrant calls
	auto begin = helper(types, "__ov_begin", {}, U64(), loc, [&](awst::Block& block) {
	auto& out = block.body;
	if (!program.runsAsCopy())
	{
		// A: its frame apps (setupFrames). Until they exist (in its constructor, for one) A calls out as the deepest
		// frame does, with no frame to serve a call back into it: such a call reaches an app on the call stack,
		// which the AVM rejects.
		auto id = helper(types, "__ov_frames", {}, U64(), loc, [&](awst::Block& body) {
			body.body.push_back(a.ret(a.globalOr0(a.self(), key("__f1"))));
		});
		out.push_back(a.set(next, a.call(id, U64(), {})));
	}
	else
	{
		// A frame calls out: the frame app one level deeper (a copy not running as a frame keeps none). The
		// deepest frame calls out without one: a call back into the app then reaches an app on the call stack,
		// which the AVM rejects.
		auto nested = a.block({});
		nested->body.push_back(a.set(next, a.globalOr0(a.op("extract_uint64", U64(), {a.chain(), a.u64(0)}),
			frameKey(a, a.add(a.depth(), a.u64(1))))));
		out.push_back(a.set(next, a.u64(0)));
		// a DELEGATECALL's copy: calls back into A during this call-out run in A's serving frame, on A's real
		// boxes as the copy left them: a new session (the frame drops older copies on entry)
		out.push_back(a.when(a.band(a.eq(a.depth(), a.u64(0)),
			a.ne(a.globalOr0(contextApp(a), a.str(ExecutionContext::reentryKey)), a.u64(0))),
			a.block({a.stmt(a.call(bumpHelper(types, loc), awst::WType::voidType(), {}))})));
		out.push_back(a.when(a.band(a.ne(a.depth(), a.u64(0)),
			a.cmp(a.depth(), awst::NumericComparison::Lt, a.u64(ExecutionContext::maxFrameDepth))), std::move(nested)));
	}
	auto active = a.block({
		a.stmt(awst::makeAppGlobalPut(key(ExecutionContext::reentryKey), next, loc)),
		a.stmt(awst::makeAppGlobalPut(key(ExecutionContext::callOutKey),
			a.add(a.globalOr0(a.self(), key(ExecutionContext::callOutKey)), a.u64(1)), loc))});
	if (types.program().usesTransient())
		active->body.push_back(TransientStorage::openIndex(types, loc));
	out.push_back(a.when(a.ne(next, a.u64(0)), std::move(active)));
	out.push_back(a.ret(next));
	});
	return awst::makePinned(out, "__ov_frame_", "ReentryOverlay.frame", a.call(begin, U64(), {}), loc);
}

void ReentryOverlay::setupFrames(TypeMapper& types, awst::SourceLocation const& loc, Statements& out)
{
	// one frame per call (a creation reads the whole program from boxes: the group's box I/O allows few):
	// the next missing one, none once all exist
	A a{loc};
	out.push_back(a.set(a.u("__ovsd"), a.u64(1)));
	auto next = a.block({a.set(a.u("__ovsd"), a.add(a.u("__ovsd"), a.u64(1)))});
	out.push_back(awst::makeWhileLoop(a.band(
		a.cmp(a.u("__ovsd"), awst::NumericComparison::Lte, a.u64(ExecutionContext::maxFrameDepth)),
		a.ne(a.globalOr0(a.self(), frameKey(a, a.u("__ovsd"))), a.u64(0))), std::move(next), loc));
	out.push_back(a.when(a.cmp(a.u("__ovsd"), awst::NumericComparison::Gt, a.u64(ExecutionContext::maxFrameDepth)),
		a.block({awst::makeReturnTrue(loc)})));
	auto copy = DelegateCall::createCopy(types, loc, out);
	out.push_back(a.stmt(awst::makeAppGlobalPut(frameKey(a, a.u("__ovsd")), copy, loc)));
	auto fund = awst::makeInnerTxnFields(1, loc);
	fund->fields["Amount"] = a.u64(frameFunding);
	fund->fields["Receiver"] = escrowOf(a, copy);
	out.push_back(awst::makeSubmitStatement({std::move(fund)}, loc));
	out.push_back(awst::makeReturnTrue(loc));
}

void ReentryOverlay::endCallOut(TypeMapper& types, Expr frame, awst::SourceLocation const& loc, Statements& out)
{
	A a{loc};
	bool const asFrame = types.program().runsAsCopy();
	auto sess = sessionHelper(types, loc);
	auto intoA = awst::makeVarExpression("into_a", BOOL(), loc);
	// __ov_merge(frame, into_a): the frame's overlay into A's real boxes (A; a DELEGATECALL's copy: into_a) or
	// into this frame's own overlay
	auto id = helper(types, "__ov_merge", {arg("frame", U64(), loc), arg("into_a", BOOL(), loc)}, awst::WType::voidType(),
		loc, [&](awst::Block& body) {
		// the frame served this call-out only if its session is the current one of the app it serves
		Expr served = asFrame
			? awst::makeConditional(intoA, a.call(sess, U64(), {contextApp(a), awst::makeTrue(loc)}),
				a.call(sess, U64(), {a.self(), awst::makeFalse(loc)}), U64(), loc)
			: a.call(sess, U64(), {a.self(), awst::makeTrue(loc)});
		body.body.push_back(a.when(a.ne(a.globalOr0(a.u("frame"), a.str(ExecutionContext::sessionKey)), std::move(served)),
			a.block({a.ret()})));
		auto got = a.once(a.op("app_box_get", bytesFound(), {a.u("frame"), a.str(ExecutionContext::overlayIndexBox)}));
		body.body.push_back(a.when(awst::makeNot(a.item(got, 1, BOOL()), loc), a.block({a.ret()})));
		body.body.push_back(a.set(a.b("__ovm"), a.item(got, 0, BYTES())));
		auto put = asFrame ? putHelper(types, loc) : std::string();
		auto del = asFrame ? delHelper(types, loc) : std::string();
		body.body.push_back(a.forEachEntry("__ovm", [&](Statements& s, Expr name, Expr state) {
			auto value = a.once(a.op("app_box_get", bytesFound(), {a.u("frame"), name}));
			auto present = a.band(a.eq(state, a.u64(1)), a.item(value, 1, BOOL()));
			// into A's real boxes (a size change replaces the box): A's own, or (a DELEGATECALL's copy) A's remotely
			Block keep, drop;
			auto box = [&](char const* o, awst::WType const* t, std::vector<Expr> args) {
				return SlotHandleAccess::boxOp(o, t, std::move(args), asFrame, loc);
			};
			auto len = a.once(box("box_len", u64Found(), {name}));
			keep = a.block({
				a.when(a.band(a.item(len, 1, BOOL()), a.ne(a.item(len, 0, U64()), awst::makeLen(a.item(value, 0, BYTES()), loc))),
					a.block({a.stmt(box("box_del", BOOL(), {name}))})),
				a.stmt(box("box_put", awst::WType::voidType(), {name, a.item(value, 0, BYTES())}))});
			drop = a.block({a.stmt(box("box_del", BOOL(), {name}))});
			if (asFrame)
			{
				// a DELEGATECALL's copy: those (into_a); a frame: its overlay
				keep = a.block({a.when(intoA, std::move(keep),
					a.block({a.stmt(a.call(put, awst::WType::voidType(), {name, a.item(value, 0, BYTES())}))}))});
				drop = a.block({a.when(intoA, std::move(drop), a.block({a.stmt(a.call(del, BOOL(), {name}))}))});
			}
			s.push_back(a.when(std::move(present), std::move(keep), std::move(drop)));
		}));
		body.body.push_back(a.ret());
	});
	auto end = helper(types, "__ov_end", {arg("frame", U64(), loc)}, awst::WType::voidType(), loc, [&](awst::Block& body) {
		auto none = a.block({});
		if (asFrame)
		{
			// a DELEGATECALL's copy keeps no frame: A's serving frame ran the calls back into A during this call-out,
			// on A's real boxes as the copy left them; its copies go into A's real boxes now (the copy reads them
			// next), then a new session (A's own merge, when the DELEGATECALL returns, must not apply them again)
			auto f = a.globalOr0(contextApp(a), a.str(ExecutionContext::reentryKey));
			none->body.push_back(a.when(a.eq(a.depth(), a.u64(0)), a.block({
				a.set(a.u("__ovsf"), std::move(f)),
				a.when(a.ne(a.u("__ovsf"), a.u64(0)), a.block({
					a.stmt(a.call(id, awst::WType::voidType(), {a.u("__ovsf"), awst::makeTrue(loc)})),
					a.stmt(a.call(bumpHelper(types, loc), awst::WType::voidType(), {}))}))})));
		}
		none->body.push_back(a.ret());
		body.body.push_back(a.when(a.eq(a.u("frame"), a.u64(0)), std::move(none)));
		body.body.push_back(a.stmt(a.call(id, awst::WType::voidType(), {a.u("frame"), awst::makeFalse(loc)})));
		body.body.push_back(a.stmt(a.op("app_global_del", awst::WType::voidType(), {a.str(ExecutionContext::reentryKey)})));
		body.body.push_back(a.ret());
	});
	out.push_back(a.stmt(a.call(end, awst::WType::voidType(), {std::move(frame)})));
}

Expr ReentryOverlay::lendEscrow(TypeMapper& types, Expr next, awst::CreateInnerTransaction& callOut,
	awst::CreateInnerTransaction* payment, awst::SourceLocation const& loc, Statements& out)
{
	A a{loc};
	auto const& program = types.program();
	auto* account = awst::WType::accountType();
	static awst::WTuple lendType({awst::WType::uint64Type(), awst::WType::accountType(), awst::WType::accountType()});
	bool const viaPayment = payment != nullptr;
	// one shared helper per program and shape (__ov_lend / __ov_lend_pay): (frame lent to, the call-out's RekeyTo,
	// the payment's RekeyTo)
	auto id = helper(types, viaPayment ? "__ov_lend_pay" : "__ov_lend", {arg("next", U64(), loc)}, &lendType, loc,
		[&](awst::Block& body) {
			auto zero = [&] { return awst::makeGlobal("ZeroAddress", account, loc); };
			auto result = [&](Expr target, Expr call, Expr pay) {
				return awst::makeTupleExpression(&lendType, loc, {std::move(target), std::move(call), std::move(pay)});
			};
			if (!program.runsAsCopy())
			{
				// A: its next frame; the call-out (sent as A's escrow) rekeys it
				body.body.push_back(a.when(a.eq(a.u("next"), a.u64(0)), a.block({a.ret(result(a.u64(0), zero(), zero()))})));
				body.body.push_back(a.ret(result(a.u("next"), escrowOf(a, a.u("next")), zero())));
				return;
			}
			// a frame lends to its next frame; a delegate copy (depth 0, no frames of its own) to A's current one
			body.body.push_back(a.set(a.u("__ovl_t"), awst::makeConditional(a.ne(a.depth(), a.u64(0)), a.u("next"),
				a.globalOr0(ExecutionContext::appId(program, loc), a.str(ExecutionContext::reentryKey)), U64(), loc)));
			body.body.push_back(a.when(a.eq(a.u("__ovl_t"), a.u64(0)), a.block({a.ret(result(a.u64(0), zero(), zero()))})));
			// a copy sends the call-out as A's escrow: the call-out rekeys it
			body.body.push_back(a.when(a.eq(a.depth(), a.u64(0)),
				a.block({a.ret(result(a.u("__ovl_t"), escrowOf(a, a.u("__ovl_t")), zero()))})));
			// a frame sends as itself: the escrow's last use before the call rekeys it (the call's payment, which
			// leaves A's escrow, else a rekey of its own)
			if (viaPayment)
			{
				body.body.push_back(a.ret(result(a.u("__ovl_t"), zero(), escrowOf(a, a.u("__ovl_t")))));
				return;
			}
			body.body.push_back(awst::makeSubmitStatement({ExecutionContext::rekeyPayment(
				[&] { return contextEscrow(types, loc); }, escrowOf(a, a.u("__ovl_t")), loc)}, loc));
			body.body.push_back(a.ret(result(a.u("__ovl_t"), zero(), zero())));
		});
	auto lent = awst::makePinned(out, "__ov_lent_", "ReentryOverlay.lent",
		a.call(id, &lendType, {std::move(next)}), loc);
	callOut.fields["RekeyTo"] = a.item(lent, 1, account);
	if (payment) payment->fields["RekeyTo"] = a.item(lent, 2, account);
	return a.item(lent, 0, U64());
}

void ReentryOverlay::reclaimEscrow(TypeMapper& types, Expr lent, awst::SourceLocation const& loc, Statements& out)
{
	A a{loc};
	auto const& program = types.program();
	auto id = helper(types, "__ov_reclaim", {arg("frame", U64(), loc)}, awst::WType::voidType(), loc, [&](awst::Block& body) {
		body.body.push_back(a.when(a.eq(a.u("frame"), a.u64(0)), a.block({a.ret()})));
		body.body.push_back(ExecutionContext::releaseRequest(program, a.u("frame"), awst::makeGlobal(
			program.runsAsCopy() ? "CurrentApplicationAddress" : "CreatorAddress", awst::WType::accountType(), loc), loc));
		// the escrow is back: A's own again (no auth), or this copy's / frame's
		auto holder = program.runsAsCopy() ? Expr(awst::makeGlobal("CurrentApplicationAddress", BYTES(), loc))
			: Expr(awst::makeGlobal("ZeroAddress", BYTES(), loc));
		body.body.push_back(awst::makeAssertStatement(a.beq(ExecutionContext::authAddr(
			awst::makeAsBytes(contextEscrow(types, loc), loc), loc), std::move(holder)), loc, "the frame did not return the escrow"));
		body.body.push_back(a.ret());
	});
	out.push_back(a.stmt(a.call(id, awst::WType::voidType(), {std::move(lent)})));
}

void ReentryOverlay::releaseEscrow(TypeMapper& types, awst::SourceLocation const& loc, awst::Block& out)
{
	A a{loc};
	auto id = helper(types, "__ov_release", {}, awst::WType::voidType(), loc, [&](awst::Block& body) {
		auto note = [&] { return awst::makeTxn("Note", BYTES(), loc); };
		body.body.push_back(a.set(a.u("__ova"), a.op("extract_uint64", U64(), {note(), a.u64(4)})));
		auto creator = [&](Expr app) { return a.item(awst::makeAppParamsGet("AppCreator", std::move(app), bytesFound(), loc), 0, BYTES()); };
		auto caller = [&] { return awst::makeGlobal("CallerApplicationID", U64(), loc); };
		body.body.push_back(awst::makeAssertStatement(a.beq(creator(caller()), creator(a.u("__ova"))), loc,
			"escrow release requested from outside the app's family"));
		body.body.push_back(awst::makeAssertStatement(a.beq(ExecutionContext::authAddr(
			awst::makeAsBytes(escrowOf(a, a.u("__ova")), loc), loc), awst::makeGlobal("CurrentApplicationAddress", BYTES(), loc)),
			loc, "this frame does not hold the escrow"));
		body.body.push_back(awst::makeSubmitStatement({ExecutionContext::rekeyPayment([&] { return escrowOf(a, a.u("__ova")); },
			awst::makeGlobal("CallerApplicationAddress", awst::WType::accountType(), loc), loc)}, loc));
		body.body.push_back(a.ret());
	});
	out.body.push_back(a.stmt(a.call(id, awst::WType::voidType(), {})));
}

void ReentryOverlay::enterFrame(TypeMapper& types, Expr storageApp, awst::SourceLocation const& loc, awst::Block& out)
{
	A a{loc};
	auto id = helper(types, "__ov_enter", {arg("app", U64(), loc)}, awst::WType::voidType(), loc, [&](awst::Block& body) {
		// the chain from A must reach this app: A -> F1 -> ... -> this
		body.body.push_back(a.set(a.b("__ovc"), awst::makeItob(a.u("app"), loc)));
		body.body.push_back(a.set(a.u("__ovp"), a.u("app")));
		auto step = a.block({});
		step->body.push_back(a.set(a.u("__ovq"), a.globalOr0(a.u("__ovp"), a.str(ExecutionContext::reentryKey))));
		step->body.push_back(awst::makeAssertStatement(a.ne(a.u("__ovq"), a.u64(0)), loc,
			"re-entrant call into an app that is not calling out"));
		step->body.push_back(a.when(a.eq(a.u("__ovq"), a.self()), a.block({awst::makeLoopExit(loc)})));
		step->body.push_back(awst::makeAssertStatement(a.cmp(awst::makeLen(a.b("__ovc"), loc), awst::NumericComparison::Lt,
			a.u64(8 * ExecutionContext::maxFrameDepth)), loc, "re-entry frame not found"));
		step->body.push_back(a.set(a.b("__ovc"), awst::makeConcat(a.b("__ovc"), awst::makeItob(a.u("__ovq"), loc), loc)));
		step->body.push_back(a.set(a.u("__ovp"), a.u("__ovq")));
		body.body.push_back(awst::makeWhileLoop(awst::makeTrue(loc), std::move(step), loc));
		body.body.push_back(a.stmt(awst::makeStoreSlot(ScratchLayout::frameChainSlot, a.b("__ovc"), loc)));
		body.body.push_back(a.stmt(awst::makeStoreSlot(ScratchLayout::frameDepthSlot,
			a.div(awst::makeLen(a.b("__ovc"), loc), a.u64(8)), loc)));
		// a new session (the app above is on a newer call-out): the old copies are stale
		body.body.push_back(a.set(a.u("__ovs_"), a.call(sessionHelper(types, loc), U64(),
			{a.u("__ovp"), a.eq(a.u("__ovp"), a.u("app"))})));
		auto stale = a.block({});
		auto idx = a.once(a.op("box_get", bytesFound(), {a.str(ExecutionContext::overlayIndexBox)}));
		auto clear = a.block({a.set(a.b("__ovd"), a.item(idx, 0, BYTES())),
			a.forEachEntry("__ovd", [&](Statements& s, Expr name, Expr) { s.push_back(a.stmt(a.op("box_del", BOOL(), {name}))); }),
			a.stmt(a.op("box_del", BOOL(), {a.str(ExecutionContext::overlayIndexBox)}))});
		stale->body.push_back(a.when(a.item(idx, 1, BOOL()), std::move(clear)));
		// their deposits are free: what the frame holds above its funding goes back to A
		auto refund = awst::makeInnerTxnFields(1, loc);
		refund->fields["Receiver"] = escrowOf(a, a.u("app"));
		refund->fields["Amount"] = a.sub(a.u("__ovr"), a.u64(frameFunding));
		auto self = awst::makeGlobal("CurrentApplicationAddress", awst::WType::accountType(), loc);
		stale->body.push_back(a.set(a.u("__ovr"), ExecutionContext::balance(std::move(self), loc)));
		stale->body.push_back(a.when(a.cmp(a.u("__ovr"), awst::NumericComparison::Gt, a.u64(frameFunding)),
			a.block({awst::makeSubmitStatement({std::move(refund)}, loc)})));
		stale->body.push_back(a.stmt(awst::makeAppGlobalPut(a.str(ExecutionContext::sessionKey), a.u("__ovs_"), loc)));
		body.body.push_back(a.when(a.ne(a.globalOr0(a.self(), a.str(ExecutionContext::sessionKey)), a.u("__ovs_")), std::move(stale)));
		// deeper frames read this frame's overlay
		body.body.push_back(a.stmt(awst::makeIntrinsicCall("app_params_set", awst::WType::voidType(), loc,
			{std::string("AppForeignBoxReads")}, {awst::makeTrue(loc)})));
		body.body.push_back(a.ret());
	});
	out.body.push_back(a.stmt(a.call(id, awst::WType::voidType(), {std::move(storageApp)})));
}

Expr ReentryOverlay::frameSpendable(TypeMapper& types, Expr account, awst::SourceLocation const& loc)
{
	A a{loc};
	auto const* acctType = awst::WType::accountType();
	auto owner = ownerHelper(types, loc);
	// __ov_spendable(acct): a frame's writes reach A's boxes when it is merged (after its call), so their deposits
	// are not in A's minimum balance yet; counted here, a frame that creates storage and sends its whole balance
	// leaves what the merge needs, as A running the code itself would
	auto id = helper(types, "__ov_spendable", {arg("acct", acctType, loc)}, U64(), loc, [&](awst::Block& body) {
		auto acct = [&] { return awst::makeVarExpression("acct", acctType, loc); };
		auto& out = body.body;
		// the AVM box deposit: 2500 + 400 per byte of name and value
		auto deposit = [&](Expr name, Expr size) {
			return a.add(a.u64(2500), a.mul(a.u64(400), a.add(awst::makeLen(std::move(name), loc), std::move(size))));
		};
		out.push_back(a.set(a.u("__ovlock"), a.u64(0)));      // deposits the merges will lock
		out.push_back(a.set(a.u("__ovfree"), a.u64(0)));      // deposits they will free
		auto frames = a.block({});
		frames->body.push_back(a.set(a.b("__ovc"), a.chain()));
		frames->body.push_back(a.set(a.u("__ova"), a.op("extract_uint64", U64(), {a.b("__ovc"), a.u64(0)})));
		// this frame (j = depth), then the frames above it (chain[j], j = depth-1 .. 1); chain[0] is A
		frames->body.push_back(a.set(a.u("__ovj"), a.depth()));
		auto step = a.block({});
		step->body.push_back(a.set(a.u("__ovf"), awst::makeConditional(a.eq(a.u("__ovj"), a.depth()), a.self(),
			a.op("extract_uint64", U64(), {a.b("__ovc"), a.mul(a.u("__ovj"), a.u64(8))}), U64(), loc)));
		auto idx = a.once(a.op("app_box_get", bytesFound(), {a.u("__ovf"), a.str(ExecutionContext::overlayIndexBox)}));
		auto entries = a.block({a.set(a.b("__ovd"), a.item(idx, 0, BYTES())),
			a.forEachEntry("__ovd", [&](Statements& s, Expr name, Expr state) {
				// each box once: at the frame holding its current version
				auto mine = a.block({});
				auto here = a.once(a.op("app_box_len", u64Found(), {a.u("__ovf"), name}));
				mine->body.push_back(a.when(a.band(a.eq(state, a.u64(1)), a.item(here, 1, BOOL())), a.block({
					a.set(a.u("__ovlock"), a.add(a.u("__ovlock"), deposit(name, a.item(here, 0, U64()))))})));
				auto inA = a.once(a.op("app_box_len", u64Found(), {a.u("__ova"), name}));
				mine->body.push_back(a.when(a.item(inA, 1, BOOL()), a.block({
					a.set(a.u("__ovfree"), a.add(a.u("__ovfree"), deposit(name, a.item(inA, 0, U64()))))})));
				s.push_back(a.when(a.eq(a.call(owner, U64(), {name}), a.u("__ovf")), std::move(mine)));
			})});
		step->body.push_back(a.when(a.item(idx, 1, BOOL()), std::move(entries)));
		// and what the frame's copies need above its balance, which its exit takes from A's escrow (__ov_settle)
		step->body.push_back(a.set(a.u("__ovsn"),
			ExecutionContext::acctParam("AcctMinBalance", escrowOf(a, a.u("__ovf")), U64(), loc)));
		step->body.push_back(a.set(a.u("__ovsh"), ExecutionContext::balance(escrowOf(a, a.u("__ovf")), loc)));
		step->body.push_back(a.when(a.cmp(a.u("__ovsn"), awst::NumericComparison::Gt, a.u("__ovsh")), a.block({
			a.set(a.u("__ovlock"), a.add(a.u("__ovlock"), a.sub(a.u("__ovsn"), a.u("__ovsh"))))})));
		step->body.push_back(a.set(a.u("__ovj"), a.sub(a.u("__ovj"), a.u64(1))));
		frames->body.push_back(awst::makeWhileLoop(a.cmp(a.u("__ovj"), awst::NumericComparison::Gt, a.u64(0)),
			std::move(step), loc));
		out.push_back(a.when(a.ne(a.depth(), a.u64(0)), std::move(frames)));
		// balance + freed > minimum + locked, else 0 (as ExecutionContext::spendableBalance)
		out.push_back(a.set(a.u("__ovhave"), a.add(ExecutionContext::balance(acct(), loc), a.u("__ovfree"))));
		out.push_back(a.set(a.u("__ovneed"), a.add(ExecutionContext::acctParam("AcctMinBalance", acct(), U64(), loc),
			a.u("__ovlock"))));
		out.push_back(a.ret(awst::makeConditional(a.cmp(a.u("__ovhave"), awst::NumericComparison::Gt, a.u("__ovneed")),
			a.sub(a.u("__ovhave"), a.u("__ovneed")), a.u64(0), U64(), loc)));
	});
	return a.call(id, U64(), {std::move(account)});
}

void ReentryOverlay::finishProgram(std::vector<std::shared_ptr<awst::RootNode>>& roots)
{
	std::string const settle = "__ov_settle";
	bool settles = false;
	awst::Contract* contract = nullptr;
	for (auto const& root: roots)
	{
		if (auto const* sub = dynamic_cast<awst::Subroutine const*>(root.get())) settles |= sub->id == settle;
		if (auto* app = dynamic_cast<awst::Contract*>(root.get())) contract = app;
	}
	if (!settles || !contract) return;
	auto call = [&](awst::SourceLocation const& loc) -> std::shared_ptr<awst::Statement> {
		auto settled = awst::makeSubroutineCall(awst::SubroutineID{settle}, awst::WType::voidType(), loc);
		return awst::makeExpressionStatement(std::move(settled), loc);
	};
	auto const& loc = contract->approvalProgram.sourceLocation;
	awst::transformReturns(contract->approvalProgram.body->body,
		[&](awst::ReturnStatement& ret, std::vector<std::shared_ptr<awst::Statement>>& prefix) {
			if (ret.value)
				ret.value = awst::makePinned(prefix, "__settle_exit_", "ReentryOverlay.exit", std::move(ret.value),
					loc);
			prefix.push_back(call(loc));
		});
	awst::insertBeforeHalts(contract->approvalProgram.body->body, call);
	for (auto& method: contract->methods)
		if (method.body && method.memberName != ExecutionContext::enterName)
			awst::insertBeforeHalts(method.body->body, call);
	for (auto const& root: roots)
		if (auto* sub = dynamic_cast<awst::Subroutine*>(root.get()); sub && sub->body && sub->id != settle)
			awst::insertBeforeHalts(sub->body->body, call);
}

} // namespace puyasol::builder
