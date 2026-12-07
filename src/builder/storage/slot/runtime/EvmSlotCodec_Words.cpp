/// @file EvmSlotCodec_Words.cpp
/// EvmSlotCodec word access: __storage_read/__storage_write, the page and far helpers, and spans.

#include "builder/storage/slot/runtime/EvmSlotCodec.h"

namespace puyasol::builder
{

void EvmSlotCodec::growingPageRead(awst::Block& _blk, std::string const& _key, std::string const& _at) const
{
	auto length = awst::makeTupleItem(boxLen(bytesVar(_key)), 0, awst::WType::uint64Type(), loc);
	auto present = awst::makeBlock(loc, {awst::makeReturnStatement(awst::makeAsBiguint(
		boxOp("box_extract", awst::WType::bytesType(), {bytesVar(_key), u64Var(_at), u64c(32)}), loc), loc)});
	_blk.body.push_back(awst::makeIfElse(gt(std::move(length), u64Var(_at)), std::move(present), nullptr, loc));
	// An absent word reads as 32 zero bytes: every read is a full word
	// (SlotHandleAccess::readSlot), so callers need no padding.
	_blk.body.push_back(awst::makeReturnStatement(awst::makeAsBiguint(awst::makeBzero(32, loc), loc), loc));
}

void EvmSlotCodec::growingPageWrite(awst::Block& _blk, std::string const& _key, std::string const& _at, bool _span) const
{
	auto need = [&] {
		return add(u64Var(_at), _span ? std::shared_ptr<awst::Expression>(awst::makeLen(bytesVar("__buf"), loc)) : u64c(32));
	};
	auto const zeroWords = [&] {
		return eq(awst::makeIntrinsicCall("bitlen", awst::WType::uint64Type(), loc, {_span ? bytesVar("__buf") : valueVar()}), u64c(0));
	};
	// One box_len: (__plen, __pexists).
	_blk.body.push_back(assign(awst::makeTupleExpression(awst::withFlag(awst::WType::uint64Type()), loc,
		{u64Var("__plen"), awst::makeVarExpression("__pexists", awst::WType::boolType(), loc)}), boxLen(bytesVar(_key))));
	if (_span)
	{
		// Zeros write only the words already stored: a zero span never grows the page.
		auto clip = awst::makeBlock(loc, {awst::makeIfElse(lte(u64Var("__plen"), u64Var(_at)),
			awst::makeBlock(loc, {awst::makeReturnStatement(nullptr, loc)}), nullptr, loc)});
		clip->body.push_back(awst::makeIfElse(gt(need(), u64Var("__plen")), awst::makeBlock(loc, {assign(bytesVar("__buf"),
			awst::makeExtract3(bytesVar("__buf"), u64c(0), minus(u64Var("__plen"), u64Var(_at)), loc))}), nullptr, loc));
		_blk.body.push_back(awst::makeIfElse(zeroWords(), std::move(clip), nullptr, loc));
	}
	auto create = awst::makeBlock(loc, {awst::makeExpressionStatement(boxOp("box_create", awst::WType::boolType(), {bytesVar(_key), need()}), loc)});
	auto grow = awst::makeBlock(loc, {awst::makeExpressionStatement(boxOp("box_resize", awst::WType::voidType(), {bytesVar(_key), need()}), loc)});
	auto resizeOrCreate = awst::makeBlock(loc);
	// Pages are whole words, so a word past the end needs growth. A zero word
	// wholly past the end already reads as zero: nothing to allocate (EVM:
	// no-op). A declared page keeps its words: its variables are few and often
	// reset to zero (flags, counters), and deleting the page would move
	// address(this).balance by its deposit on every reset.
	if (!_span)
		resizeOrCreate->body.push_back(awst::makeIfElse(zeroWords(), awst::makeBlock(loc, {awst::makeReturnStatement(nullptr, loc)}), nullptr, loc));
	resizeOrCreate->body.push_back(awst::makeIfElse(awst::makeVarExpression("__pexists", awst::WType::boolType(), loc),
		std::move(grow), std::move(create), loc));
	_blk.body.push_back(awst::makeIfElse(lt(u64Var("__plen"), need()), std::move(resizeOrCreate), nullptr, loc));
	auto boxReplace = boxOp("box_replace", awst::WType::voidType(),
		{bytesVar(_key), u64Var(_at), _span ? bytesVar("__buf") : awst::makeFittingWord32(valueVar(), loc)});
	_blk.body.push_back(awst::makeExpressionStatement(std::move(boxReplace), loc));
	_blk.body.push_back(awst::makeReturnStatement(nullptr, loc));
}

std::shared_ptr<awst::Statement> EvmSlotCodec::bindSlotWord() const
{
	return assign(bytesVar("__w"), awst::makeWord32(slotVar(), loc));
}

std::shared_ptr<awst::Expression> EvmSlotCodec::declaredWord() const
{
	return awst::makeNumericCompare(awst::makeAsBiguint(bytesVar("__w"), loc), awst::NumericComparison::Lt,
		awst::makeIntegerConstant(std::to_string(kEvmDenseSlotLimit), loc, awst::WType::biguintType()), loc);
}

void EvmSlotCodec::bindFarPage(awst::Block& _blk) const
{
	auto& b = _blk.body;
	b.push_back(assign(u64Var("__lb"), awst::makeIntrinsicCall("getbyte", awst::WType::uint64Type(), loc, {bytesVar("__w"), u64c(31)})));
	b.push_back(assign(u64Var("__o"), awst::makeUInt64BinOp(u64Var("__lb"), awst::UInt64BinaryOperator::BitAnd, u64c(kEvmSlotsPerPage - 1), loc)));
	b.push_back(assign(bytesVar("__k"), awst::makeIntrinsicCall("setbyte", awst::WType::bytesType(), loc,
		{bytesVar("__w"), u64c(31), minus(u64Var("__lb"), u64Var("__o"))})));
	// One read of the whole page; an absent box reads as empty (a page box never is).
	b.push_back(assign(bytesVar("__v"), awst::makeTupleItem(boxOp("box_get", awst::withFlag(awst::WType::bytesType()),
		{bytesVar("__k")}), 0, awst::WType::bytesType(), loc)));
	b.push_back(assign(u64Var("__L"), awst::makeLen(bytesVar("__v"), loc)));
}

namespace
{
/// The start byte of a range beginning at word `_o`.
std::shared_ptr<awst::Expression> startByte(EvmSlotCodec const& _c, std::shared_ptr<awst::Expression> _o)
{
	return awst::makeExtract3(awst::makeItob(std::move(_o), _c.loc), _c.u64c(7), _c.u64c(1), _c.loc);
}

std::shared_ptr<awst::Expression> bitAnd(EvmSlotCodec const& _c, std::shared_ptr<awst::Expression> _a, uint64_t _mask)
{
	return awst::makeUInt64BinOp(std::move(_a), awst::UInt64BinaryOperator::BitAnd, _c.u64c(_mask), _c.loc);
}
}

void EvmSlotCodec::emitFarMethods(Routines& _out) const
{
	auto const bytesT = awst::WType::bytesType();
	auto const u64T = awst::WType::uint64Type();
	auto const voidT = awst::WType::voidType();
	auto const block = [&](std::vector<std::shared_ptr<awst::Statement>> _s) { return awst::makeBlock(loc, std::move(_s)); };
	auto const when = [&](std::shared_ptr<awst::Expression> _c, std::vector<std::shared_ptr<awst::Statement>> _s) {
		return awst::makeIfElse(std::move(_c), block(std::move(_s)), nullptr, loc);
	};
	auto const stmt = [&](std::string const& _op, awst::WType const* _type, std::vector<std::shared_ptr<awst::Expression>> _args) {
		return awst::makeExpressionStatement(boxOp(_op, _type, std::move(_args)), loc);
	};
	auto const done = [&] { return awst::makeReturnStatement(nullptr, loc); };
	auto const firstByte = [&] { return awst::makeIntrinsicCall("getbyte", u64T, loc, {bytesVar("__v"), u64c(0)}); };
	auto const del = [&] { return stmt("box_del", awst::WType::boolType(), {bytesVar("__k")}); };
	// __far_read(w): one word. A range starting with the word (a lone word's box) reads it at once.
	{
		auto method = routine(StorageRoutine::FarRead, awst::WType::biguintType(), {{"__w", bytesT, loc}});
		auto& body = method->body->body;
		bindFarPage(*method->body);
		auto const word = [&](std::shared_ptr<awst::Expression> _at) {
			return awst::makeReturnStatement(awst::makeAsBiguint(awst::makeExtract3(bytesVar("__v"), std::move(_at), u64c(32), loc), loc), loc);
		};
		auto const zero = [&] { return awst::makeReturnStatement(awst::makeAsBiguint(awst::makeBzero(32, loc), loc), loc); };
		auto started = block({assign(u64Var("__h"), firstByte()),
			when(eq(u64Var("__h"), u64Var("__o")), {word(u64c(1))}),
			when(lt(u64Var("__o"), u64Var("__h")), {zero()}),
			assign(u64Var("__at"), add(u64c(1), mul(minus(u64Var("__o"), u64Var("__h")), u64c(32))))});
		body.push_back(awst::makeIfElse(ne(bitAnd(*this, u64Var("__L"), 1), u64c(0)), std::move(started),
			block({assign(u64Var("__at"), mul(u64Var("__o"), u64c(32)))}), loc));
		body.push_back(when(lt(u64Var("__at"), u64Var("__L")), {word(u64Var("__at"))}));
		body.push_back(zero());
		_out.push_back(std::move(method));
	}
	// __far_write(w, buf): the words of `buf` from w's word on, within its page. A hashed
	// page holds its stored range, grown at either end by the words written there; zeros
	// never allocate, and give back what they leave empty at the range's end (the box, once
	// nothing else is stored). A declared page (w below the limit) is zero-filled from word
	// 0 and keeps its words.
	{
		auto method = routine(StorageRoutine::FarWrite, voidT, {{"__w", bytesT, loc}, {"__buf", bytesT, loc}});
		auto& body = method->body->body;
		auto const zeros = [&] {
			return eq(awst::makeIntrinsicCall("bitlen", u64T, loc, {bytesVar("__buf")}), u64c(0));
		};
		bindFarPage(*method->body);
		body.push_back(assign(u64Var("__n"), awst::makeLen(bytesVar("__buf"), loc)));
		// A lone word (a mapping value's box) written again: in place, or the box goes.
		body.push_back(when(awst::makeBoolBinOp(awst::makeBoolBinOp(eq(u64Var("__L"), u64c(33)), awst::BinaryBooleanOperator::And,
			eq(firstByte(), u64Var("__o")), loc), awst::BinaryBooleanOperator::And, eq(u64Var("__n"), u64c(32)), loc),
			{awst::makeIfElse(zeros(), block({del()}), block({stmt("box_replace", voidT, {bytesVar("__k"), u64c(1), bytesVar("__buf")})}), loc),
			done()}));
		// No box: zeros need none; a declared page starts at word 0, a hashed page at its
		// start byte (none at word 0).
		body.push_back(when(eq(u64Var("__L"), u64c(0)), {when(zeros(), {done()}),
			awst::makeIfElse(declaredWord(),
				block({assign(bytesVar("__buf"), awst::makeConcat(awst::makeBzero(mul(u64Var("__o"), u64c(32)), loc), bytesVar("__buf"), loc))}),
				block({when(ne(u64Var("__o"), u64c(0)), {assign(bytesVar("__buf"), awst::makeConcat(startByte(*this, u64Var("__o")),
					bytesVar("__buf"), loc))})}), loc),
			stmt("box_put", voidT, {bytesVar("__k"), bytesVar("__buf")}), done()}));
		body.push_back(assign(u64Var("__hd"), bitAnd(*this, u64Var("__L"), 1)));
		body.push_back(assign(u64Var("__h"), mul(u64Var("__hd"), firstByte())));
		auto const stored = [&](std::shared_ptr<awst::Expression> _from, std::shared_ptr<awst::Expression> _len) {
			return awst::makeIntrinsicCall("bitlen", u64T, loc, {awst::makeExtract3(bytesVar("__v"), std::move(_from), std::move(_len), loc)});
		};
		// Below the range: zeros there are dropped; other words start the range over at __o,
		// rewriting the box whole (its start byte, the words, zeros up to the old start, then
		// the stored words).
		auto clip = block({when(lte(u64Var("__n"), u64Var("__d")), {done()}),
			assign(bytesVar("__buf"), awst::makeExtract3(bytesVar("__buf"), u64Var("__d"), minus(u64Var("__n"), u64Var("__d")), loc)),
			assign(u64Var("__n"), minus(u64Var("__n"), u64Var("__d"))),
			assign(u64Var("__o"), u64Var("__h"))});
		auto restart = block({assign(bytesVar("__v"), awst::makeConcat(awst::makeBzero(u64Var("__d"), loc),
				awst::makeExtract3(bytesVar("__v"), u64Var("__hd"), minus(u64Var("__L"), u64Var("__hd")), loc), loc)),
			assign(u64Var("__L"), awst::makeLen(bytesVar("__v"), loc)),
			when(gt(u64Var("__n"), u64Var("__L")), {assign(bytesVar("__v"), awst::makeConcat(bytesVar("__v"),
				awst::makeBzero(minus(u64Var("__n"), u64Var("__L")), loc), loc))}),
			assign(bytesVar("__v"), awst::makeReplace3(bytesVar("__v"), u64c(0), bytesVar("__buf"), loc)),
			when(ne(u64Var("__o"), u64c(0)), {assign(bytesVar("__v"), awst::makeConcat(startByte(*this, u64Var("__o")), bytesVar("__v"), loc))}),
			stmt("box_resize", voidT, {bytesVar("__k"), awst::makeLen(bytesVar("__v"), loc)}),
			stmt("box_put", voidT, {bytesVar("__k"), bytesVar("__v")}), done()});
		body.push_back(when(lt(u64Var("__o"), u64Var("__h")), {assign(u64Var("__d"), mul(minus(u64Var("__h"), u64Var("__o")), u64c(32))),
			awst::makeIfElse(zeros(), std::move(clip), std::move(restart), loc)}));
		body.push_back(assign(u64Var("__at"), add(u64Var("__hd"), mul(minus(u64Var("__o"), u64Var("__h")), u64c(32)))));
		body.push_back(assign(u64Var("__e"), add(u64Var("__at"), u64Var("__n"))));
		// Zeros write only the stored words they cover; a declared page keeps its words. In a
		// hashed page, zeros reaching the range's end cut it there (the box goes once no word
		// below is set), and zeros inside it keep the box only while a word stays set.
		auto const keep = block({when(gt(u64Var("__e"), u64Var("__L")), {assign(bytesVar("__buf"),
				awst::makeExtract3(bytesVar("__buf"), u64c(0), minus(u64Var("__L"), u64Var("__at")), loc))}),
			stmt("box_replace", voidT, {bytesVar("__k"), u64Var("__at"), bytesVar("__buf")}), done()});
		auto const cut = block({awst::makeIfElse(eq(stored(u64Var("__hd"), minus(u64Var("__at"), u64Var("__hd"))), u64c(0)), block({del()}),
			block({stmt("box_resize", voidT, {bytesVar("__k"), u64Var("__at")})}), loc), done()});
		body.push_back(when(zeros(), {when(gte(u64Var("__at"), u64Var("__L")), {done()}),
			when(declaredWord(), {keep}),
			when(gte(u64Var("__e"), u64Var("__L")), {cut}),
			stmt("box_replace", voidT, {bytesVar("__k"), u64Var("__at"), bytesVar("__buf")}),
			assign(bytesVar("__v"), awst::makeReplace3(bytesVar("__v"), u64Var("__at"), bytesVar("__buf"), loc)),
			when(eq(stored(u64Var("__hd"), minus(u64Var("__L"), u64Var("__hd"))), u64c(0)), {del()}), done()}));
		// From the range's start on: in place, growing past its end.
		body.push_back(when(gt(u64Var("__e"), u64Var("__L")), {stmt("box_resize", voidT, {bytesVar("__k"), u64Var("__e")})}));
		body.push_back(stmt("box_replace", voidT, {bytesVar("__k"), u64Var("__at"), bytesVar("__buf")}));
		body.push_back(done());
		_out.push_back(std::move(method));
	}
	// __far_read_span(w, n): n words from w's word on, within its page.
	{
		auto method = routine(StorageRoutine::FarReadSpan, bytesT, {{"__w", bytesT, loc}, {"__n", u64T, loc}});
		auto& body = method->body->body;
		bindFarPage(*method->body);
		body.push_back(assign(u64Var("__hd"), bitAnd(*this, u64Var("__L"), 1)));
		// (A zero byte appended keeps an absent box readable.)
		body.push_back(assign(u64Var("__h"), mul(u64Var("__hd"), awst::makeIntrinsicCall("getbyte", u64T, loc,
			{awst::makeConcat(bytesVar("__v"), awst::makeBytesConstant({0}, loc), loc), u64c(0)}))));
		// The page from word 0: __h zero words, the stored words, zeros past them.
		auto image = awst::makeConcat(awst::makeConcat(awst::makeBzero(mul(u64Var("__h"), u64c(32)), loc),
			awst::makeExtract3(bytesVar("__v"), u64Var("__hd"), minus(u64Var("__L"), u64Var("__hd")), loc), loc),
			awst::makeBzero(static_cast<int>(kEvmSlotsPerPage) * 32, loc), loc);
		body.push_back(awst::makeReturnStatement(awst::makeExtract3(std::move(image), mul(u64Var("__o"), u64c(32)),
			mul(u64Var("__n"), u64c(32)), loc), loc));
		_out.push_back(std::move(method));
	}
	// __far_at(b, k) -> slot b + k (b 32 bytes, k uint64): the sum of the low 8 bytes, the
	// 256-bit one (mod 2^256) only on their carry.
	{
		static awst::WTuple wide({awst::WType::uint64Type(), awst::WType::uint64Type()});
		auto method = routine(StorageRoutine::FarAt, bytesT, {{"__b", bytesT, loc}, {"__k", u64T, loc}});
		auto& body = method->body->body;
		body.push_back(assign(awst::makeTupleExpression(&wide, loc, {u64Var("__c"), u64Var("__lo")}),
			awst::makeIntrinsicCall("addw", &wide, loc, {}, {awst::makeIntrinsicCall("extract_uint64", u64T, loc,
				{bytesVar("__b"), u64c(24)}), u64Var("__k")})));
		body.push_back(awst::makeIfElse(eq(u64Var("__c"), u64c(0)), awst::makeBlock(loc, {awst::makeReturnStatement(
			awst::makeReplace3(bytesVar("__b"), u64c(24), awst::makeItob(u64Var("__lo"), loc), loc), loc)}), nullptr, loc));
		body.push_back(awst::makeReturnStatement(awst::makeWord32(awst::makeBigUIntBinOp(awst::makeAsBiguint(bytesVar("__b"), loc),
			awst::BigUIntBinaryOperator::Add, awst::makeUInt64ToBiguint(u64Var("__k"), loc), loc), loc), loc));
		_out.push_back(std::move(method));
	}
}

void EvmSlotCodec::emitSpanMethods(Routines& _out) const
{
	auto const bytesT = awst::WType::bytesType();
	auto const u64T = awst::WType::uint64Type();
	// A page per iteration: __m words from the slot's, at most __n.
	auto const page = [&](awst::Block& _loop) {
		_loop.body.push_back(bindSlotWord());
		_loop.body.push_back(assign(u64Var("__m"), minus(u64c(kEvmSlotsPerPage), bitAnd(*this, awst::makeIntrinsicCall("getbyte", u64T, loc,
			{bytesVar("__w"), u64c(31)}), kEvmSlotsPerPage - 1))));
		_loop.body.push_back(awst::makeIfElse(gt(u64Var("__m"), u64Var("__n")), awst::makeBlock(loc, {assign(u64Var("__m"),
			u64Var("__n"))}), nullptr, loc));
	};
	auto const advance = [&] {
		return std::vector<std::shared_ptr<awst::Statement>>{assign(slotVar(), awst::makeBigUIntBinOp(slotVar(),
			awst::BigUIntBinaryOperator::Add, awst::makeUInt64ToBiguint(u64Var("__m"), loc), loc)),
			assign(u64Var("__n"), minus(u64Var("__n"), u64Var("__m")))};
	};
	// One loop, a page per pass; the last page (the only one of the usual span) takes one far call and returns, so
	// a span on one page runs no step of the loop's tail.
	auto const lastPage = [&](awst::Block& _loop, std::vector<std::shared_ptr<awst::Statement>> _done) {
		_loop.body.push_back(awst::makeIfElse(eq(u64Var("__m"), u64Var("__n")), awst::makeBlock(loc, std::move(_done)),
			nullptr, loc));
	};
	{
		auto method = routine(StorageRoutine::StorageReadSpan, bytesT, {{"__slot", awst::WType::biguintType(), loc},
			{"__n", u64T, loc}});
		auto& body = method->body->body;
		body.push_back(assign(bytesVar("__data"), awst::makeBytesConstant({}, loc)));
		auto loop = awst::makeBlock(loc);
		page(*loop);
		auto const read = [&](char const* _count) {
			return routineCall(StorageRoutine::FarReadSpan, bytesT,
				{{"__w", bytesVar("__w")}, {"__n", u64Var(_count)}});
		};
		lastPage(*loop, {awst::makeReturnStatement(awst::makeConcat(bytesVar("__data"), read("__n"), loc), loc)});
		loop->body.push_back(assign(bytesVar("__data"), awst::makeConcat(bytesVar("__data"), read("__m"), loc)));
		awst::appendAll(loop->body, advance());
		body.push_back(awst::makeWhileLoop(ne(u64Var("__n"), u64c(0)), std::move(loop), loc));
		body.push_back(awst::makeReturnStatement(bytesVar("__data"), loc));
		_out.push_back(std::move(method));
	}
	{
		auto method = routine(StorageRoutine::StorageWriteSpan, awst::WType::voidType(),
			{{"__slot", awst::WType::biguintType(), loc}, {"__buf", bytesT, loc}});
		auto& body = method->body->body;
		body.push_back(assign(u64Var("__n"), div(awst::makeLen(bytesVar("__buf"), loc), u64c(32))));
		auto loop = awst::makeBlock(loc);
		page(*loop);
		auto const write = [&](std::shared_ptr<awst::Expression> _buf) {
			return awst::makeExpressionStatement(routineCall(StorageRoutine::FarWrite, awst::WType::voidType(),
				{{"__w", bytesVar("__w")}, {"__buf", std::move(_buf)}}), loc);
		};
		lastPage(*loop, {write(bytesVar("__buf")), awst::makeReturnStatement(nullptr, loc)});
		loop->body.push_back(write(awst::makeExtract3(bytesVar("__buf"), u64c(0), mul(u64Var("__m"), u64c(32)), loc)));
		loop->body.push_back(assign(bytesVar("__buf"), awst::makeExtract3(bytesVar("__buf"), mul(u64Var("__m"), u64c(32)),
			minus(awst::makeLen(bytesVar("__buf"), loc), mul(u64Var("__m"), u64c(32))), loc)));
		awst::appendAll(loop->body, advance());
		body.push_back(awst::makeWhileLoop(ne(u64Var("__n"), u64c(0)), std::move(loop), loc));
		body.push_back(awst::makeReturnStatement(nullptr, loc));
		_out.push_back(std::move(method));
	}
}

void EvmSlotCodec::emitStorageWord(Routines& _out, bool _write) const
{
	// The generic entry (a runtime slot: assembly, library references): the far helpers,
	// which name the box by the one rule for every slot.
	auto located = awst::makeBlock(loc);
	located->body.push_back(bindSlotWord());
	std::vector<awst::CallArg> args{{"__w", bytesVar("__w")}};
	if (_write) args.push_back({"__buf", awst::makeFittingWord32(valueVar(), loc)});
	auto call = routineCall(_write ? StorageRoutine::FarWrite : StorageRoutine::FarRead,
		_write ? awst::WType::voidType() : awst::WType::biguintType(), std::move(args));
	if (_write) located->body.push_back(awst::makeExpressionStatement(std::move(call), loc));
	located->body.push_back(awst::makeReturnStatement(_write ? nullptr : std::move(call), loc));
	auto params = slotParams();
	if (_write) params.emplace_back("__value", awst::WType::biguintType(), loc);
	auto method = routine(_write ? StorageRoutine::StorageWrite : StorageRoutine::StorageRead,
		_write ? awst::WType::voidType() : awst::WType::biguintType(), std::move(params));
	awst::appendAll(method->body->body, located->body);
	_out.push_back(std::move(method));
}

void EvmSlotCodec::emitPageMethods(Routines& _out) const
{
	auto const bytesT = awst::WType::bytesType();
	auto const u64T = awst::WType::uint64Type();
	auto const bigT = awst::WType::biguintType();
	// __page_read(key, at) / __page_write(key, at, value): a declared page's word.
	for (bool const isWrite: {false, true})
	{
		std::vector<awst::SubroutineArgument> args{{"__key", bytesT, loc}, {"__at", u64T, loc}};
		if (isWrite) args.emplace_back("__value", bigT, loc);
		auto method = routine(isWrite ? StorageRoutine::PageWrite : StorageRoutine::PageRead,
			isWrite ? awst::WType::voidType() : bigT, std::move(args));
		if (isWrite) growingPageWrite(*method->body, "__key", "__at");
		else growingPageRead(*method->body, "__key", "__at");
		_out.push_back(std::move(method));
	}
	// Spans whose words share one known declared page (StorageAccessSpecializer).
	auto readSpan = routine(StorageRoutine::PageReadSpan, bytesT,
		{{"__key", bytesT, loc}, {"__at", u64T, loc}, {"__n", u64T, loc}});
	SlotHandleAccess::returnBoundedBoxRead(readSpan->body->body, m_typeMapper, [&] { return bytesVar("__key"); },
		[&] { return u64Var("__at"); }, [&] { return mul(u64Var("__n"), u64c(32)); }, "__have", loc);
	_out.push_back(std::move(readSpan));
	auto writeSpan = routine(StorageRoutine::PageWriteSpan, awst::WType::voidType(),
		{{"__key", bytesT, loc}, {"__at", u64T, loc}, {"__buf", bytesT, loc}});
	growingPageWrite(*writeSpan->body, "__key", "__at", true);
	_out.push_back(std::move(writeSpan));
	emitFarMethods(_out);
}

} // namespace puyasol::builder
