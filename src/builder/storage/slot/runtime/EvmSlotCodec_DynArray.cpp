/// @file EvmSlotCodec_DynArray.cpp
/// EvmSlotCodec dynamic arrays: the leaf (T[]) codec.

#include "builder/storage/slot/runtime/EvmSlotCodec.h"
#include "builder/types/TypeCoercion.h"
#include "awst/StatementWalk.h"
#include "awst/Visit.h"

#include <map>
#include <set>

namespace puyasol::builder
{

namespace
{
/// Element-shape parameters of the dynamic-array codec, in argument order.
constexpr char const* kDynarrMetrics[] = {"__size", "__aw", "__per", "__mul", "__bp"};

} // namespace

std::string EvmSlotCodec::dynArrayCodecId(bool _write, std::optional<DynArrayShape> const& _shape)
{
	auto const routine = _write ? StorageRoutine::DynArrayWrite : StorageRoutine::DynArrayRead;
	return _shape ? storageRoutineId(routine, false, *_shape) : storageRoutineId(routine);
}

std::string EvmSlotCodec::wordArrayStoreId(unsigned _wordsPerElement)
{
	return storageRoutineId(StorageRoutine::WordArrayStore, false, std::array{_wordsPerElement});
}

void EvmSlotCodec::emitWordArrayStore(Routines& _out, unsigned _wordsPerElement) const
{
	auto args = slotParams();
	args.emplace_back("__val", awst::WType::bytesType(), loc);
	auto sub = routine(StorageRoutine::WordArrayStore, awst::WType::voidType(), std::move(args),
		std::array{_wordsPerElement});
	auto& body = sub->body->body;
	auto words = [&](char const* _count) {
		return _wordsPerElement == 1 ? std::shared_ptr<awst::Expression>(u64Var(_count))
			: mul(u64Var(_count), u64c(_wordsPerElement));
	};
	// The old length at the slot, the new one from the ARC4 u16 header.
	body.push_back(assign(u64Var("__old"), IntCoercion::checkedIndexToUint64(body, SlotHandleAccess::readSlot(slotVar(), loc), loc)));
	body.push_back(assign(u64Var("__n"), awst::makeBtoi(awst::makeExtract(bytesVar("__val"), 0, 2, loc), loc)));
	body.push_back(SlotHandleAccess::writeSlot(slotVar(), awst::makeUInt64ToBiguint(u64Var("__n"), loc), loc));
	body.push_back(assign(u64Var("__wi"), words("__n")));
	body.push_back(assign(u64Var("__we"), words("__old")));
	// keccak256(slot32): the data region.
	body.push_back(assign(biguintVar("__chunk"),
		awst::makeAsBiguint(SlotHandleAccess::slotHash(awst::makeWord32(slotVar(), loc), m_typeMapper.profile(), loc), loc)));
	body.push_back(awst::makeIfElse(ne(u64Var("__wi"), u64c(0)), awst::makeBlock(loc, {SlotHandleAccess::writeSpan(
		biguintVar("__chunk"), awst::makeExtract3(bytesVar("__val"), u64c(2), mul(u64Var("__wi"), u64c(32)), loc), loc)}),
		nullptr, loc));
	// The shrink tail: zero words from the new extent to the old one, a page's worth to a write.
	auto tail = awst::makeBlock(loc, {assign(u64Var("__m"), minus(u64Var("__we"), u64Var("__wi")))});
	tail->body.push_back(awst::makeIfElse(gt(u64Var("__m"), u64c(kEvmSlotsPerPage)),
		awst::makeBlock(loc, {assign(u64Var("__m"), u64c(kEvmSlotsPerPage))}), nullptr, loc));
	tail->body.push_back(SlotHandleAccess::writeSpan(chunkAt("__wi"), awst::makeBzero(mul(u64Var("__m"), u64c(32)), loc), loc));
	tail->body.push_back(assign(u64Var("__wi"), add(u64Var("__wi"), u64Var("__m"))));
	body.push_back(awst::makeWhileLoop(lt(u64Var("__wi"), u64Var("__we")), std::move(tail), loc));
	_out.push_back(std::move(sub));
}

std::string EvmSlotCodec::wordArrayLoadId(unsigned _wordsPerElement)
{
	return storageRoutineId(StorageRoutine::WordArrayLoad, false, std::array{_wordsPerElement});
}

void EvmSlotCodec::emitWordArrayLoad(Routines& _out, unsigned _wordsPerElement) const
{
	auto sub = routine(StorageRoutine::WordArrayLoad, awst::WType::bytesType(), slotParams(),
		std::array{_wordsPerElement});
	auto& body = sub->body->body;
	body.push_back(assign(u64Var("__n"), IntCoercion::checkedIndexToUint64(body, SlotHandleAccess::readSlot(slotVar(), loc), loc)));
	body.push_back(awst::makeAssertStatement(lte(u64Var("__n"), u64c(4094 / (32 * _wordsPerElement))), loc,
		"storage array exceeds AVM value capacity"));
	auto count = [&] { return awst::makeExtract(awst::makeItob(u64Var("__n"), loc), 6, 2, loc); };
	// keccak256(slot32): the data region.
	auto data = awst::makeAsBiguint(SlotHandleAccess::slotHash(awst::makeWord32(slotVar(), loc), m_typeMapper.profile(), loc), loc);
	auto words = _wordsPerElement == 1 ? std::shared_ptr<awst::Expression>(u64Var("__n"))
		: mul(u64Var("__n"), u64c(_wordsPerElement));
	body.push_back(awst::makeIfElse(eq(u64Var("__n"), u64c(0)), awst::makeBlock(loc, {awst::makeReturnStatement(count(), loc)}),
		nullptr, loc));
	body.push_back(awst::makeReturnStatement(awst::makeConcat(count(),
		SlotHandleAccess::readSpan(std::move(data), std::move(words), loc), loc), loc));
	_out.push_back(std::move(sub));
}

void EvmSlotCodec::selectDynArrayCodec(std::vector<std::shared_ptr<awst::RootNode>>& _roots,
	std::set<DynArrayShape> const& _shapes)
{
	// The instances by id, each with its direction and element shape, and the two generic codecs.
	std::map<std::string, std::pair<bool, DynArrayShape>> instances;
	for (auto const& shape: _shapes)
		for (bool const write: {false, true}) instances.emplace(dynArrayCodecId(write, shape), std::pair(write, shape));
	std::set<std::string> const genericCodecs{dynArrayCodecId(false, std::nullopt),
		dynArrayCodecId(true, std::nullopt)};
	std::set<DynArrayShape> shapes;
	std::vector<awst::SubroutineCallExpression*> calls;
	auto scan = [&](awst::Statement& _body) {
		awst::visitExpressions(_body, [&](awst::Expression& _expression) {
			auto* call = dynamic_cast<awst::SubroutineCallExpression*>(&_expression);
			auto* id = call ? std::get_if<awst::SubroutineID>(&call->target) : nullptr;
			auto const instance = id ? instances.find(id->target) : instances.end();
			if (instance == instances.end()) return;
			shapes.insert(instance->second.second);
			calls.push_back(call);
		});
	};
	awst::forEachRootBody(_roots, [&](awst::Block& _body, std::vector<awst::SubroutineArgument> const&, awst::Subroutine* _sub) {
		if (!_sub || !(instances.contains(_sub->id) || genericCodecs.contains(_sub->id))) scan(_body);
	}, true, false);
	bool const generic = shapes.size() > 1;
	if (generic)
		for (auto* call: calls)
		{
			auto& target = std::get<awst::SubroutineID>(call->target).target;
			auto const [write, shape] = instances.at(target);
			target = dynArrayCodecId(write, std::nullopt);
			for (size_t k = 0; k < shape.size(); ++k)
				awst::pushCallArg(call->args, kDynarrMetrics[k],
					awst::makeIntegerConstant(static_cast<uint64_t>(shape[k]), call->sourceLocation));
		}
	std::erase_if(_roots, [&](std::shared_ptr<awst::RootNode> const& _root) {
		auto const* sub = dynamic_cast<awst::Subroutine const*>(_root.get());
		return sub && (generic ? instances.contains(sub->id) : genericCodecs.contains(sub->id));
	});
}

void EvmSlotCodec::emitDynamicArrayCodec(Routines& _out, bool _write, std::optional<DynArrayShape> const& _shape) const
{
	auto args = slotParams();
	if (_write)
		args.emplace_back("__val", awst::WType::bytesType(), loc);
	if (!_shape)
		for (char const* name: kDynarrMetrics)
			args.emplace_back(name, awst::WType::uint64Type(), loc);
	auto sub = routine(_write ? StorageRoutine::DynArrayWrite : StorageRoutine::DynArrayRead,
		_write ? awst::WType::voidType() : awst::WType::bytesType(), std::move(args),
		_shape ? std::span<unsigned const>(*_shape) : std::span<unsigned const>());
	auto body = sub->body;
	// the element metrics: constants of an instance, arguments of the generic codec
	auto metric = [&](char const* _name) -> std::shared_ptr<awst::Expression> {
		if (!_shape) return u64Var(_name);
		for (size_t k = 0; k < _shape->size(); ++k)
			if (std::string_view(kDynarrMetrics[k]) == _name) return u64c((*_shape)[k]);
		throw std::logic_error("unknown dynamic-array metric");
	};
	auto valVar = [&]() { return bytesVar("__val"); };
	// lanes of an element count
	auto lanes = [&](char const* _n) {
		return mul(u64Var(_n), metric("__mul"));
	};
	// lane __j of a word sits at byte 32 - (j+1)*size
	auto laneOff = [&]() {
		return minus(u64c(32), mul(add(u64Var("__j"), u64c(1)), metric("__size")));
	};
	// an ARC4 lane is aw - size zero bytes ahead of the storage bytes
	auto arc4Pad = [&]() {
		return minus(metric("__aw"), metric("__size"));
	};
	// bit-packed: bit __bj of outer element i/mul, whose __aw-byte ARC4
	// region follows the u16 prefix
	auto bitIndex = [&]() {
		auto elemNo = div(u64Var("__i"), metric("__mul"));
		return add(mul(add(u64c(2), mul(std::move(elemNo), metric("__aw"))), u64c(8)), u64Var("__bj"));
	};
	auto atWordStart = [&]() {
		return eq(u64Var("__j"), u64c(0));
	};

	// count word at the slot: the length read, or the OLD length of a
	// write (for the shrink-clear tail)
	body->body.push_back(assign(u64Var(_write ? "__old" : "__n"), IntCoercion::checkedIndexToUint64(body->body, SlotHandleAccess::readSlot(slotVar(), loc), loc)));
	if (_write)
		// new length from the ARC4 u16 header
		body->body.push_back(assign(u64Var("__n"), awst::makeBtoi(awst::makeExtract(valVar(), 0, 2, loc), loc)));
	else
	{
		auto width = awst::makeConditional(ne(metric("__bp"), u64c(0)), metric("__aw"),
			mul(metric("__aw"), metric("__mul")), awst::WType::uint64Type(), loc);
		body->body.push_back(awst::makeAssertStatement(lte(u64Var("__n"), div(u64c(4094), std::move(width))), loc, "storage array exceeds AVM value capacity"));
	}
	body->body.push_back(assign(u64Var("__nl"), lanes("__n")));
	if (_write)
	{
		body->body.push_back(assign(u64Var("__oldl"), lanes("__old")));
		body->body.push_back(SlotHandleAccess::writeSlot(slotVar(),
			awst::makeUInt64ToBiguint(u64Var("__n"), loc), loc));
	}
	// keccak256(slot32): the data region.
	body->body.push_back(assign(biguintVar("__chunk"),
		awst::makeAsBiguint(SlotHandleAccess::slotHash(awst::makeWord32(slotVar(), loc), m_typeMapper.profile(), loc), loc)));
	if (!_write)
		body->body.push_back(assign(bytesVar("__data"), awst::makeExtract(awst::makeItob(u64Var("__n"), loc), 6, 2, loc)));
	body->body.push_back(assign(u64Var("__i"), u64c(0)));
	// Seed __wb so definite assignment is provable. Both loops below only
	// (re)establish it at a word boundary (__j == 0), and __i starts at 0 so
	// the first iteration always takes that branch — but puya cannot derive
	// __j == 0 from __i == 0, so it would warn "__wb potentially used before
	// assignment" on EVERY contract with a mapping. Spurious, but
	// it would bury real warnings, and the write path's self-referential
	// `__wb = (__j == 0) ? bzero(32) : __wb` genuinely reads it first.
	body->body.push_back(assign(bytesVar("__wb"), awst::makeBzero(u64c(32), loc)));
	auto cond = lt(u64Var("__i"), u64Var("__nl"));
	auto loop = awst::makeBlock(loc);
	// slotIdx = i / per ; j = i - slotIdx*per ; off = 32 - (j+1)*size
	loop->body.push_back(assign(u64Var("__wi"), div(u64Var("__i"), metric("__per"))));
	loop->body.push_back(assign(u64Var("__j"), minus(u64Var("__i"), mul(u64Var("__wi"), metric("__per")))));
	if (_write)
	{
		loop->body.push_back(assign(biguintVar("__ws"), chunkAt("__wi")));
		// fresh word at each word boundary — no read needed, because every
		// element of the word is (re)written before it is stored
		loop->body.push_back(assign(bytesVar("__wb"), awst::makeConditional(atWordStart(),
				awst::makeBzero(u64c(32), loc),
				bytesVar("__wb"),
				awst::WType::bytesType(), loc)));
	}
	else
	{
		// Read once at the first lane of each storage word.  Packed elements —
		// especially fixed bool arrays, where one outer element expands to many
		// lanes — would otherwise pay for the same storage read on every lane.
		auto loadWord = awst::makeBlock(loc, {assign(bytesVar("__wb"), awst::makeWord32(SlotHandleAccess::readSlot(chunkAt("__wi"), loc), loc))});
		loop->body.push_back(awst::makeIfElse(
			atWordStart(), std::move(loadWord), nullptr, loc));
		loop->body.push_back(assign(bytesVar("__el"), awst::makeExtract3(bytesVar("__wb"), laneOff(),
				metric("__size"), loc)));
	}
	// Byte-aligned elements move one ARC4 lane: a read appends it, a
	// write takes the low `size` bytes of it. Fixed bool[N] elements go
	// through ARC4 bits: a read appends a zeroed region once per outer
	// element and sets its bits from the canonical low-byte EVM lanes, a
	// write reads one bit and turns it back into Solidity's 0/1 byte.
	{
		auto bitBlk = awst::makeBlock(loc, {assign(u64Var("__bj"), mod(u64Var("__i"), metric("__mul")))});
		auto byteBlk = awst::makeBlock(loc);
		if (_write)
		{
			bitBlk->body.push_back(assign(bytesVar("__el"), awst::makeExtract(awst::makeItob(
					awst::makeGetbit(valVar(), bitIndex(), loc), loc),
					7, 1, loc)));
			auto vOff = add(mul(u64Var("__i"), metric("__aw")), add(u64c(2), arc4Pad()));
			byteBlk->body.push_back(assign(bytesVar("__el"), awst::makeExtract3(valVar(), std::move(vOff),
					metric("__size"), loc)));
		}
		else
		{
			auto beginElem = awst::makeBlock(loc, {assign(bytesVar("__data"), awst::makeConcat(bytesVar("__data"),
					awst::makeBzero(metric("__aw"), loc), loc))});
			bitBlk->body.push_back(awst::makeIfElse(
				eq(u64Var("__bj"), u64c(0)),
				std::move(beginElem), nullptr, loc));
			auto isTrue = ne(awst::makeBtoi(bytesVar("__el"), loc), u64c(0));
			bitBlk->body.push_back(assign(bytesVar("__data"), awst::makeSetbit(bytesVar("__data"),
					bitIndex(), std::move(isTrue), loc)));
			byteBlk->body.push_back(assign(bytesVar("__data"), awst::makeConcat(bytesVar("__data"),
					awst::makeConcat(awst::makeBzero(arc4Pad(), loc),
						bytesVar("__el"), loc), loc)));
		}
		loop->body.push_back(awst::makeIfElse(
			ne(metric("__bp"), u64c(0)),
			std::move(bitBlk), std::move(byteBlk), loc));
	}
	if (_write)
	{
		loop->body.push_back(assign(bytesVar("__wb"), awst::makeReplace3(bytesVar("__wb"), laneOff(),
				bytesVar("__el"), loc)));
		// store the word at its last lane, or at the last lane of all
		auto flush = awst::makeBlock(loc, {SlotHandleAccess::writeSlot(biguintVar("__ws"),
			awst::makeAsBiguint(bytesVar("__wb"), loc), loc)});
		auto lastInWord = eq(u64Var("__j"), minus(metric("__per"), u64c(1)));
		auto lastElem = eq(u64Var("__i"), minus(u64Var("__nl"), u64c(1)));
		loop->body.push_back(awst::makeIfElse(
			awst::makeBoolBinOp(std::move(lastInWord),
				awst::BinaryBooleanOperator::Or, std::move(lastElem), loc),
			std::move(flush), nullptr, loc));
	}
	loop->body.push_back(inc("__i"));
	body->body.push_back(awst::makeWhileLoop(std::move(cond), std::move(loop), loc));
	if (!_write)
		body->body.push_back(awst::makeReturnStatement(bytesVar("__data"), loc));
	else
	{
		// clear the shrink tail: whole WORDS from ceil(n/per) to ceil(old/per)
		auto ceilDiv = [&](std::shared_ptr<awst::Expression> _v) {
			return div(add(std::move(_v), minus(metric("__per"), u64c(1))), metric("__per"));
		};
		body->body.push_back(assign(u64Var("__wi"), ceilDiv(u64Var("__nl"))));
		body->body.push_back(assign(u64Var("__we"), ceilDiv(u64Var("__oldl"))));
		auto tailCond = lt(u64Var("__wi"), u64Var("__we"));
		auto tail = awst::makeBlock(loc, {SlotHandleAccess::writeSlot(chunkAt("__wi"),
			awst::makeZero(loc, awst::WType::biguintType()), loc), inc("__wi")});
		body->body.push_back(awst::makeWhileLoop(
			std::move(tailCond), std::move(tail), loc));
	}
	_out.push_back(std::move(sub));
}

} // namespace puyasol::builder
