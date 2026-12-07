/// @file EvmSlotCodec_Bytes.cpp
/// EvmSlotCodec bytes/string storage: the whole-value codec and O(1) element operations.

#include "builder/storage/slot/runtime/EvmSlotCodec.h"
#include "builder/types/TypeCoercion.h"

namespace puyasol::builder
{

std::shared_ptr<awst::Expression> EvmSlotCodec::bytesHeaderWord() const
{
	if (!keyed) return SlotHandleAccess::readSlot(slotVar(), loc);
	auto call = routineCall(StorageRoutine::PageRead, awst::WType::biguintType(),
		{{"__key", bytesVar("__key")}, {"__at", u64Var("__at")}});
	call->resultWidth = 32; // a full word, zero when absent
	return call;
}

std::shared_ptr<awst::Statement> EvmSlotCodec::writeBytesHeader(std::shared_ptr<awst::Expression> _word) const
{
	// The header word is the value's own (a typed leaf write).
	if (!keyed) return SlotHandleAccess::writeSlot(slotVar(), std::move(_word), loc);
	auto call = routineCall(StorageRoutine::PageWrite, awst::WType::voidType(),
		{{"__key", bytesVar("__key")}, {"__at", u64Var("__at")}, {"__value", std::move(_word)}});
	return awst::makeExpressionStatement(std::move(call), loc);
}

void EvmSlotCodec::bindBytesBase(awst::Block& _blk) const
{
	if (keyed) return;
	auto derive = awst::makeBlock(loc, {assign(bytesVar(kBytesBaseParam), SlotHandleAccess::slotHash(
		awst::makeWord32(slotVar(), loc), m_typeMapper.profile(), loc))});
	_blk.body.push_back(awst::makeIfElse(eq(awst::makeLen(bytesVar(kBytesBaseParam), loc), u64c(0)), std::move(derive),
		nullptr, loc));
}

std::shared_ptr<awst::Expression> EvmSlotCodec::bytesDataWord(std::shared_ptr<awst::Expression> _index) const
{
	return awst::makeBigUIntBinOp(awst::makeAsBiguint(bytesVar(kBytesBaseParam), loc), awst::BigUIntBinaryOperator::Add,
		awst::makeUInt64ToBiguint(std::move(_index), loc), loc);
}

void EvmSlotCodec::bindBytesHeaderWide(awst::Block& _blk, char const* _word) const
{
	_blk.body.push_back(assign(bytesVar(_word), awst::makeWord32(bytesHeaderWord(), loc)));
	_blk.body.push_back(assign(u64Var("__last"), awst::makeBtoi(awst::makeExtract(bytesVar(_word), 31, 1, loc), loc)));
	auto longLen = awst::makeBigUIntBinOp(awst::makeAsBiguint(bytesVar(_word), loc),
		awst::BigUIntBinaryOperator::FloorDiv, awst::makeBiguintConstant("2", loc), loc);
	_blk.body.push_back(assign(biguintVar("__storedLen"), awst::makeConditional(bytesShort(), awst::makeUInt64ToBiguint(bytesShortLen(), loc),
			std::move(longLen), awst::WType::biguintType(), loc)));
	// solc extract_byte_array_length: short lengths must be <32 and
	// long lengths >=32. Validate the full word before any uint64 cast.
	_blk.body.push_back(awst::makeAssertStatement(awst::makeConditional(bytesShort(),
			lt(biguintVar("__storedLen"), awst::makeBiguintConstant("32", loc)),
			gte(biguintVar("__storedLen"), awst::makeBiguintConstant("32", loc)),
			awst::WType::boolType(), loc), loc, "invalid bytes storage encoding (Panic 0x22)"));
}

std::shared_ptr<awst::Expression> EvmSlotCodec::bindBytesHeader(awst::Block& _blk, char const* _word) const
{
	bindBytesHeaderWide(_blk, _word);
	return IntCoercion::checkedAllocationSizeToUint64(_blk.body, biguintVar("__storedLen"), loc);
}

std::shared_ptr<awst::Expression> EvmSlotCodec::bytesLongHeader(std::shared_ptr<awst::Expression> _len) const
{
	return awst::makeUInt64ToBiguint(add(mul(std::move(_len), u64c(2)), u64c(1)), loc);
}

std::shared_ptr<awst::Expression> EvmSlotCodec::bytesShortHeader(std::shared_ptr<awst::Expression> _data,
	std::shared_ptr<awst::Expression> _len) const
{
	auto data31 = awst::makeExtract3(awst::makeConcat(std::move(_data), awst::makeBzero(31, loc), loc),
		u64c(0), u64c(31), loc);
	auto lenByte = awst::makeExtract(awst::makeItob(mul(std::move(_len), u64c(2)), loc), 7, 1, loc);
	return awst::makeAsBiguint(awst::makeConcat(std::move(data31), std::move(lenByte), loc), loc);
}

std::vector<awst::SubroutineArgument> EvmSlotCodec::bytesArgs(std::initializer_list<awst::SubroutineArgument> _extra) const
{
	auto args = slotParams();
	if (keyed)
		args = {{"__key", awst::WType::bytesType(), loc}, {"__at", awst::WType::uint64Type(), loc}};
	args.emplace_back(kBytesBaseParam, awst::WType::bytesType(), loc);
	args.insert(args.end(), _extra);
	return args;
}

void EvmSlotCodec::emitBytesCodec(Routines& _out, bool _write) const
{
	auto args = bytesArgs({});
	if (_write)
		args.emplace_back("__val", awst::WType::bytesType(), loc);
	auto sub = routine(_write ? StorageRoutine::BytesWrite : StorageRoutine::BytesRead,
		_write ? awst::WType::voidType() : awst::WType::bytesType(), std::move(args));
	auto body = sub->body;
	auto valVar = [&]() { return bytesVar("__val"); };
	// ceil(len / 32) chunks
	auto chunkCount = [&](std::shared_ptr<awst::Expression> _len) {
		return div(add(std::move(_len), u64c(31)), u64c(32));
	};

	if (_write)
		body->body.push_back(assign(u64Var("__len"), awst::makeLen(valVar(), loc)));
	// the padded slot word: the value read, or the OLD word of a write
	char const* word = _write ? "__ow" : "__wb";
	auto storedLen = bindBytesHeader(*body, word);
	// The data words move as spans, a page per box operation; the data slot's
	// hash is derived only when a long form is read, written or cleared.
	if (!_write)
	{
		// short form: even last byte → len = last/2, data = wb[0:len]
		auto thenBlk = awst::makeBlock(loc);
		thenBlk->body.push_back(awst::makeReturnStatement(
			awst::makeExtract3(bytesVar(word), u64c(0), bytesShortLen(), loc), loc));
		body->body.push_back(awst::makeIfElse(bytesShort(), std::move(thenBlk), nullptr, loc));
		body->body.push_back(assign(u64Var("__len"), storedLen));
		bindBytesBase(*body);
		body->body.push_back(awst::makeReturnStatement(awst::makeExtract3(SlotHandleAccess::readSpan(bytesDataBase(),
			chunkCount(u64Var("__len")), loc), u64c(0), u64Var("__len"), loc), loc));
	}
	else
	{
		// old chunk count: odd old word → ceil(((word-1)/2)/32), else 0
		body->body.push_back(assign(u64Var("__oldChunks"), u64c(0)));
		{
			auto thenBlk = awst::makeBlock(loc, {assign(u64Var("__oldChunks"), chunkCount(storedLen))});
			body->body.push_back(awst::makeIfElse(
				awst::makeNot(bytesShort(), loc), std::move(thenBlk), nullptr, loc));
		}
		body->body.push_back(assign(u64Var("__newChunks"), awst::makeConditional(lt(u64Var("__len"), u64c(32)), u64c(0),
			chunkCount(u64Var("__len")), awst::WType::uint64Type(), loc)));
		{
			auto base = awst::makeBlock(loc);
			bindBytesBase(*base);
			if (!base->body.empty())
				body->body.push_back(awst::makeIfElse(ne(awst::makeUInt64BinOp(u64Var("__newChunks"),
					awst::UInt64BinaryOperator::BitOr, u64Var("__oldChunks"), loc), u64c(0)), std::move(base), nullptr, loc));
		}
		// short: word = val ++ zeros to 31 ++ byte(2*len)
		{
			auto thenBlk = awst::makeBlock(loc, {writeBytesHeader(bytesShortHeader(valVar(), u64Var("__len")))});
			auto elseBlk = awst::makeBlock(loc);
			// long: length word = 2*len+1, the data words (the last one padded) at keccak(slot)
			elseBlk->body.push_back(writeBytesHeader(bytesLongHeader(u64Var("__len"))));
			elseBlk->body.push_back(SlotHandleAccess::writeSpan(bytesDataBase(), awst::makeConcat(valVar(),
				awst::makeBzero(minus(mul(u64Var("__newChunks"), u64c(32)), u64Var("__len")), loc), loc), loc));
			body->body.push_back(awst::makeIfElse(eq(u64Var("__newChunks"), u64c(0)), std::move(thenBlk), std::move(elseBlk), loc));
		}
		// clear stale long chunks beyond the new count (EVM zeroes on shrink), a
		// page of zeros at a time (one value holds at most 4 KB)
		{
			body->body.push_back(assign(u64Var("__j"), u64Var("__newChunks")));
			auto run = awst::makeBlock(loc, {assign(u64Var("__m"), minus(u64Var("__oldChunks"), u64Var("__j")))});
			run->body.push_back(awst::makeIfElse(gt(u64Var("__m"), u64c(kEvmSlotsPerPage)),
				awst::makeBlock(loc, {assign(u64Var("__m"), u64c(kEvmSlotsPerPage))}), nullptr, loc));
			run->body.push_back(SlotHandleAccess::writeSpan(bytesDataWord(u64Var("__j")),
				awst::makeBzero(mul(u64Var("__m"), u64c(32)), loc), loc));
			run->body.push_back(assign(u64Var("__j"), add(u64Var("__j"), u64Var("__m"))));
			body->body.push_back(awst::makeWhileLoop(lt(u64Var("__j"), u64Var("__oldChunks")), std::move(run), loc));
		}
		body->body.push_back(awst::makeReturnStatement(nullptr, loc));
	}

	_out.push_back(std::move(sub));
}

void EvmSlotCodec::emitBytesElementMethods(Routines& _out) const
{
	auto const bytesT = awst::WType::bytesType();
	auto const bigT = awst::WType::biguintType();
	auto const u64T = awst::WType::uint64Type();
	using Big = awst::BigUIntBinaryOperator;
	using Expr = std::shared_ptr<awst::Expression>;
	auto ret = [&](awst::Block& _blk) { _blk.body.push_back(awst::makeReturnStatement(nullptr, loc)); };
	auto big = [&](char const* _value) { return awst::makeBiguintConstant(_value, loc); };
	auto bigOp = [&](Expr _a, Big _op, Expr _b) { return awst::makeBigUIntBinOp(std::move(_a), _op, std::move(_b), loc); };
	auto low64 = [&](Expr _value) { return TypeCoercion::coerceScalar(std::move(_value), u64T, loc); };
	auto fits64 = [&](Expr _value) {
		return lte(awst::makeIntrinsicCall("bitlen", u64T, loc, {}, {std::move(_value)}), u64c(64));
	};
	auto length = [&] { return biguintVar("__storedLen"); };
	auto header = [&] { return awst::makeAsBiguint(bytesVar("__w"), loc); };
	auto bindLen = [&](awst::Block& _blk) { bindBytesHeaderWide(_blk, "__w"); };
	auto assertIndex = [&](awst::Block& _blk) {
		_blk.body.push_back(awst::makeAssertStatement(lt(biguintVar("__i"), length()), loc, "array index out of bounds"));
	};
	// Byte `_at` (a biguint) of the long form: __ws the slot of its data word, __place its place in the word
	// (the keyed flavour's `__at` is the header's position in its page).
	auto locate = [&](awst::Block& _blk, std::function<Expr()> const& _at) {
		auto narrow = awst::makeBlock(loc, {assign(u64Var("__n"), low64(_at()))});
		narrow->body.push_back(assign(biguintVar("__ws"), bytesDataWord(div(u64Var("__n"), u64c(32)))));
		narrow->body.push_back(assign(u64Var("__place"), mod(u64Var("__n"), u64c(32))));
		auto wide = awst::makeBlock(loc, {assign(biguintVar("__ws"),
			bigOp(bytesDataBase(), Big::Add, bigOp(_at(), Big::FloorDiv, big("32"))))});
		wide->body.push_back(assign(u64Var("__place"), low64(bigOp(_at(), Big::Mod, big("32")))));
		_blk.body.push_back(awst::makeIfElse(fits64(_at()), std::move(narrow), std::move(wide), loc));
	};
	auto dataWord = [&] { return awst::makeWord32(SlotHandleAccess::readSlot(biguintVar("__ws"), loc), loc); };
	// Rewrite the located word from byte __place on with `_bytes` (read-modify-write).
	auto patchData = [&](awst::Block& _blk, Expr _bytes) {
		_blk.body.push_back(SlotHandleAccess::writeSlot(biguintVar("__ws"),
			awst::makeAsBiguint(awst::makeReplace3(dataWord(), u64Var("__place"), std::move(_bytes), loc), loc), loc));
	};
	{
		auto args = bytesArgs({});
		args.pop_back(); // no data base: the header word alone
		auto sub = routine(StorageRoutine::BytesLength, bigT, std::move(args));
		bindLen(*sub->body);
		sub->body->body.push_back(awst::makeReturnStatement(length(), loc));
		_out.push_back(std::move(sub));
	}
	{
		auto sub = routine(StorageRoutine::BytesGet, bytesT, bytesArgs({{"__i", bigT, loc}}));
		auto& b = *sub->body;
		bindLen(b);
		assertIndex(b);
		auto shortBlk = awst::makeBlock(loc);
		shortBlk->body.push_back(awst::makeReturnStatement(awst::makeExtract3(bytesVar("__w"), low64(biguintVar("__i")),
			u64c(1), loc), loc));
		b.body.push_back(awst::makeIfElse(bytesShort(), std::move(shortBlk), nullptr, loc));
		bindBytesBase(b);
		locate(b, [&] { return biguintVar("__i"); });
		b.body.push_back(awst::makeReturnStatement(awst::makeExtract3(dataWord(), u64Var("__place"), u64c(1), loc), loc));
		_out.push_back(std::move(sub));
	}
	{
		auto sub = routine(StorageRoutine::BytesSet, awst::WType::voidType(),
			bytesArgs({{"__i", bigT, loc}, {"__b", bytesT, loc}}));
		auto& b = *sub->body;
		bindLen(b);
		assertIndex(b);
		auto shortBlk = awst::makeBlock(loc);
		shortBlk->body.push_back(writeBytesHeader(awst::makeAsBiguint(
			awst::makeReplace3(bytesVar("__w"), low64(biguintVar("__i")), bytesVar("__b"), loc), loc)));
		ret(*shortBlk);
		b.body.push_back(awst::makeIfElse(bytesShort(), std::move(shortBlk), nullptr, loc));
		bindBytesBase(b);
		locate(b, [&] { return biguintVar("__i"); });
		patchData(b, bytesVar("__b"));
		ret(b);
		_out.push_back(std::move(sub));
	}
	{
		auto sub = routine(StorageRoutine::BytesPush, awst::WType::voidType(), bytesArgs({{"__b", bytesT, loc}}));
		auto& b = *sub->body;
		bindLen(b);
		// short, stays short: place the byte and bump the length byte
		auto shortBlk = awst::makeBlock(loc, {assign(u64Var("__len"), bytesShortLen())});
		{
			auto stays = awst::makeBlock(loc);
			stays->body.push_back(writeBytesHeader(bytesShortHeader(awst::makeReplace3(
				awst::makeExtract(bytesVar("__w"), 0, 31, loc), u64Var("__len"), bytesVar("__b"), loc),
				add(u64Var("__len"), u64c(1)))));
			ret(*stays);
			shortBlk->body.push_back(awst::makeIfElse(lt(u64Var("__len"), u64c(31)), std::move(stays), nullptr, loc));
			// 31 → 32: the data moves to word 0 of the long form
			bindBytesBase(*shortBlk);
			shortBlk->body.push_back(SlotHandleAccess::writeSlot(bytesDataWord(u64c(0)), awst::makeAsBiguint(
				awst::makeConcat(awst::makeExtract(bytesVar("__w"), 0, 31, loc), bytesVar("__b"), loc), loc), loc));
			shortBlk->body.push_back(writeBytesHeader(bytesLongHeader(u64c(32))));
			ret(*shortBlk);
		}
		b.body.push_back(awst::makeIfElse(bytesShort(), std::move(shortBlk), nullptr, loc));
		// solc's IR pipeline panics (0x41) when the length is not below 2^64 (storageArrayPushFunction); its legacy
		// pipeline adds the byte at any length.
		if (m_typeMapper.profile().viaIRSequencing)
			b.body.push_back(awst::makeAssertStatement(fits64(length()), loc,
				"storage bytes push past 2^64 - 1 bytes (Panic 0x41)"));
		bindBytesBase(b);
		locate(b, length);
		// Both of solc's pipelines replace the one byte in its word, also the first byte of a data word: the bytes
		// past the length are not taken to be zero (assembly can write them).
		patchData(b, bytesVar("__b"));
		// The long header is 2 * length + 1: the next one is two more (mod 2^256, as solc's addition).
		b.body.push_back(writeBytesHeader(awst::makeAsBiguint(awst::makeWord32(bigOp(header(), Big::Add, big("2")), loc), loc)));
		ret(b);
		_out.push_back(std::move(sub));
	}
	{
		// `push()` without a value, as solc's pipelines lower it: the length grows and no byte is written, so the
		// new element is whatever the storage held at its place. Returns the old length, the new element's index.
		bool const viaIR = m_typeMapper.profile().viaIRSequencing;
		auto sub = routine(StorageRoutine::BytesPushEmpty, bigT, bytesArgs({}));
		auto& b = *sub->body;
		bindLen(b);
		auto shortBlk = awst::makeBlock(loc, {assign(u64Var("__len"), bytesShortLen())});
		{
			// short, stays short: the IR pipeline keeps the first new-length bytes and clears the rest
			// (extract_used_part_and_set_length_of_short_byte_array); the legacy pipeline only adds to the length byte
			auto stays = awst::makeBlock(loc);
			auto data = viaIR ? awst::makeExtract3(bytesVar("__w"), u64c(0), add(u64Var("__len"), u64c(1)), loc)
				: awst::makeExtract(bytesVar("__w"), 0, 31, loc);
			stays->body.push_back(writeBytesHeader(bytesShortHeader(std::move(data), add(u64Var("__len"), u64c(1)))));
			stays->body.push_back(awst::makeReturnStatement(length(), loc));
			shortBlk->body.push_back(awst::makeIfElse(lt(u64Var("__len"), u64c(31)), std::move(stays), nullptr, loc));
			// 31 → 32: the data moves to word 0 of the long form, whose last byte (the old length byte) is cleared
			bindBytesBase(*shortBlk);
			shortBlk->body.push_back(SlotHandleAccess::writeSlot(bytesDataWord(u64c(0)), awst::makeAsBiguint(
				awst::makeConcat(awst::makeExtract(bytesVar("__w"), 0, 31, loc), awst::makeBzero(1, loc), loc), loc), loc));
			shortBlk->body.push_back(writeBytesHeader(bytesLongHeader(u64c(32))));
			shortBlk->body.push_back(awst::makeReturnStatement(length(), loc));
		}
		b.body.push_back(awst::makeIfElse(bytesShort(), std::move(shortBlk), nullptr, loc));
		if (viaIR)
			b.body.push_back(awst::makeAssertStatement(fits64(length()), loc,
				"storage bytes push past 2^64 - 1 bytes (Panic 0x41)"));
		b.body.push_back(writeBytesHeader(awst::makeAsBiguint(awst::makeWord32(bigOp(header(), Big::Add, big("2")), loc), loc)));
		b.body.push_back(awst::makeReturnStatement(length(), loc));
		_out.push_back(std::move(sub));
	}
	{
		auto sub = routine(StorageRoutine::BytesPop, awst::WType::voidType(), bytesArgs({}));
		auto& b = *sub->body;
		bindLen(b);
		b.body.push_back(awst::makeAssertStatement(gt(length(), big("0")), loc, "pop from empty bytes"));
		auto shortBlk = awst::makeBlock(loc, {assign(u64Var("__nl"), minus(bytesShortLen(), u64c(1)))});
		shortBlk->body.push_back(writeBytesHeader(bytesShortHeader(awst::makeReplace3(
			awst::makeExtract(bytesVar("__w"), 0, 31, loc), u64Var("__nl"), awst::makeBzero(1, loc), loc),
			u64Var("__nl"))));
		ret(*shortBlk);
		b.body.push_back(awst::makeIfElse(bytesShort(), std::move(shortBlk), nullptr, loc));
		bindBytesBase(b);
		// 32 → 31: data word 0 moves back into the slot word and is cleared
		auto toShort = awst::makeBlock(loc);
		toShort->body.push_back(writeBytesHeader(bytesShortHeader(awst::makeExtract(
			awst::makeWord32(SlotHandleAccess::readSlot(bytesDataWord(u64c(0)), loc), loc), 0, 31, loc), u64c(31))));
		toShort->body.push_back(SlotHandleAccess::writeSlot(bytesDataWord(u64c(0)), awst::makeBiguintConstant("0", loc), loc));
		ret(*toShort);
		b.body.push_back(awst::makeIfElse(eq(length(), big("32")), std::move(toShort), nullptr, loc));
		b.body.push_back(assign(biguintVar("__end"), bigOp(length(), Big::Sub, big("1"))));
		locate(b, [&] { return biguintVar("__end"); });
		// solc's IR pipeline clears the popped byte; its legacy pipeline clears that byte and those after it in
		// the word (the same word unless assembly wrote past the length).
		if (m_typeMapper.profile().viaIRSequencing)
			patchData(b, awst::makeBzero(1, loc));
		else
			patchData(b, awst::makeBzero(minus(u64c(32), u64Var("__place")), loc));
		b.body.push_back(writeBytesHeader(bigOp(header(), Big::Sub, big("2"))));
		ret(b);
		_out.push_back(std::move(sub));
	}
}

} // namespace puyasol::builder
