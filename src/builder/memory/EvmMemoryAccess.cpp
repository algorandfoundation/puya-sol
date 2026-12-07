/// @file EvmMemoryAccess.cpp
/// See EvmMemoryAccess.h.

#include "builder/memory/EvmMemoryAccess.h"
#include "builder/types/TypeMapper.h"
#include "builder/memory/MemoryLayout.h"
#include "builder/avm/BuildArtifacts.h"
#include "builder/solc/SourceAnalysis.h"
#include "awst/NameGen.h"
#include "AvmLimits.h"
#include "Logger.h"

namespace puyasol::builder
{

namespace
{

// Dynamic memory offsets address SLOT_SIZE-byte scratch pages starting at
// ScratchLayout::memoryFirst.
std::shared_ptr<awst::Expression> pageIndex(std::shared_ptr<awst::Expression> _offset, awst::SourceLocation const& _loc)
{
	return awst::makeUInt64BinOp(std::move(_offset), awst::UInt64BinaryOperator::FloorDiv,
		awst::makeIntegerConstant(static_cast<uint64_t>(EvmMemoryAccess::SLOT_SIZE), _loc), _loc);
}

/// The scratch slot of a runtime offset's page (memory takes the top slots).
std::shared_ptr<awst::Expression> pageSlot(std::shared_ptr<awst::Expression> _offset, int _base,
	awst::SourceLocation const& _loc)
{
	return awst::makeUInt64BinOp(pageIndex(std::move(_offset), _loc), awst::UInt64BinaryOperator::Add,
		awst::makeIntegerConstant(static_cast<uint64_t>(_base), _loc), _loc);
}

std::shared_ptr<awst::Expression> pageOffset(std::shared_ptr<awst::Expression> _offset, awst::SourceLocation const& _loc)
{
	return awst::makeUInt64BinOp(std::move(_offset), awst::UInt64BinaryOperator::Mod,
		awst::makeIntegerConstant(static_cast<uint64_t>(EvmMemoryAccess::SLOT_SIZE), _loc), _loc);
}

std::shared_ptr<awst::Expression> loadPage(std::shared_ptr<awst::Expression> _slot, awst::SourceLocation const& _loc)
{
	return awst::makeIntrinsicCall("loads", awst::WType::bytesType(), _loc, {std::move(_slot)});
}

/// `stores slot (replace3 (loads slot) at bytes)` for a runtime page.
std::shared_ptr<awst::Statement> replaceInPage(std::shared_ptr<awst::Expression> _slot,
	std::shared_ptr<awst::Expression> _at, std::shared_ptr<awst::Expression> _bytes,
	awst::SourceLocation const& _loc)
{
	auto slot = awst::makeEvalOnce(std::move(_slot), _loc);
	auto replaced = awst::makeReplace3(loadPage(slot, _loc), std::move(_at), std::move(_bytes), _loc);
	return awst::makeExpressionStatement(awst::makeIntrinsicCall("stores", awst::WType::voidType(), _loc,
		{std::move(slot), std::move(replaced)}), _loc);
}

} // namespace

/// The program uses EVM memory: reserve (and, at entry, initialize) its
/// pages. Any access can index any page, so all of them.
void EvmMemoryAccess::noteMemoryUse(TypeMapper& _typeMapper)
{
	auto const scratch = _typeMapper.scratchLayout();
	for (int slot: scratch.memorySlots()) _typeMapper.artifacts().noteScratchUse(slot);
	if (scratch.tracksMemorySize()) _typeMapper.artifacts().noteScratchUse(ScratchLayout::memorySizeSlot);
}

std::vector<std::shared_ptr<awst::Statement>> EvmMemoryAccess::emitMemoryAlloc(
	TypeMapper& _typeMapper,
	std::shared_ptr<awst::Expression> _sizeU64,
	std::string const& _offVar, awst::SourceLocation const& _loc)
{
	noteMemoryUse(_typeMapper);
	auto const scratch = _typeMapper.scratchLayout();
	auto const* u64Type = awst::WType::uint64Type();
	auto constant = [&](uint64_t value) { return awst::makeIntegerConstant(value, _loc); };
	auto var = [&](std::string const& name) { return awst::makeVarExpression(name, u64Type, _loc); };

	auto const staticSize = awst::uint64Literal(_sizeU64.get());
	uint64_t const capacity = static_cast<uint64_t>(SLOT_SIZE)
		* static_cast<uint64_t>(scratch.memoryCount());
	if (staticSize && *staticSize > capacity)
	{
		uint64_t const largest = static_cast<uint64_t>(SLOT_SIZE) * ScratchLayout::maxMemorySlots;
		std::string const remedy = *staticSize <= largest
			? "raise --evm-memory-slots to at least " + std::to_string((*staticSize + SLOT_SIZE - 1) / SLOT_SIZE)
			: "no --evm-memory-slots setting holds it: the largest, " + std::to_string(ScratchLayout::maxMemorySlots)
				+ ", models " + std::to_string(largest) + " bytes; each element of a memory array takes 32 bytes";
		Logger::instance().error("memory object of " + std::to_string(*staticSize)
			+ " bytes exceeds the modeled EVM memory of " + std::to_string(capacity) + " bytes (" + remedy + ")", _loc);
	}

	std::string const id = "__puyasol_memory_alloc";
	// Let Puya inline a single use; repeated allocations share this body.
	outlinedHelper(_typeMapper.artifacts(), id, [&] { return id; }, {{"size", u64Type, _loc}}, u64Type,
		/*_pure=*/false, _loc, [&](awst::Block& body) {
			auto& out = body.body;
			auto size = var("size");
			auto offset = var("offset");
			auto next = var("next");
			auto page = constant(SLOT_SIZE);
			auto assertThat = [&](auto condition, std::string const& message) {
				out.push_back(awst::makeAssertStatement(std::move(condition), _loc, message));
			};
			// Preserved memory objects need exact placement.
			bool const exact = _typeMapper.program().preserveMemoryObjects;
			if (_typeMapper.program().hasRawOrTemporaryMemoryWrites)
				assertThat(awst::makeNumericCompare(awst::makeAsBiguint(awst::makeExtract(
					awst::makeLoadSlot(scratch.memoryFirst(), _loc), 64, 24, _loc), _loc),
					awst::NumericComparison::Eq, awst::makeBiguintConstant("0", _loc), _loc),
					"EVM free-memory pointer exceeds uint64");
			out.push_back(awst::makeAssignmentStatement(offset, awst::makeIntrinsicCall("extract_uint64",
				u64Type, _loc, {awst::makeLoadSlot(scratch.memoryFirst(), _loc), constant(88)}), _loc));
			// Small objects stay on one page where Yul cannot observe placement.
			if (!exact)
			{
				auto bump = awst::makeBlock(_loc, {awst::makeAssignmentStatement(offset, awst::makeUInt64BinOp(
					awst::makeUInt64BinOp(
						awst::makeUInt64BinOp(offset, awst::UInt64BinaryOperator::FloorDiv, page, _loc),
						awst::UInt64BinaryOperator::Add, constant(1), _loc),
					awst::UInt64BinaryOperator::Mult, page, _loc), _loc)});
				auto small = awst::makeBlock(_loc, {awst::makeIfElse(awst::makeNumericCompare(page, awst::NumericComparison::Lt,
					awst::makeUInt64BinOp(awst::makeUInt64BinOp(offset, awst::UInt64BinaryOperator::Mod, page, _loc),
						awst::UInt64BinaryOperator::Add, size, _loc), _loc),
					std::move(bump), nullptr, _loc)});
				out.push_back(awst::makeIfElse(awst::makeNumericCompare(size, awst::NumericComparison::Lte, page, _loc),
					std::move(small), nullptr, _loc));
			}
			uint64_t const round = MemoryLayout::word;
			auto rounded = awst::makeUInt64BinOp(
				awst::makeUInt64BinOp(size, awst::UInt64BinaryOperator::Add, constant(round - 1), _loc),
				awst::UInt64BinaryOperator::BitAnd, constant(~(round - 1)), _loc);
			out.push_back(awst::makeAssignmentStatement(next,
				awst::makeUInt64BinOp(offset, awst::UInt64BinaryOperator::Add, std::move(rounded), _loc), _loc));
			assertThat(awst::makeNumericCompare(next, awst::NumericComparison::Lte, constant(capacity), _loc),
				"allocation exceeds modeled EVM memory");
			out.push_back(awst::makeExpressionStatement(awst::makeStoreSlot(scratch.memoryFirst(), awst::makeReplace3(
				awst::makeLoadSlot(scratch.memoryFirst(), _loc), constant(64), awst::makeUInt64Word(next, _loc), _loc), _loc), _loc));
			out.push_back(awst::makeReturnStatement(offset, _loc));
		}, /*_outline=*/false);
	auto call = awst::makeSubroutineCall(awst::SubroutineID{id}, u64Type, _loc, {
		{std::nullopt, std::move(_sizeU64)}});
	return {awst::makeAssignmentStatement(var(_offVar), std::move(call), _loc)};
}

std::vector<std::shared_ptr<awst::Statement>> EvmMemoryAccess::emitBytesArenaAlloc(
	TypeMapper& _typeMapper,
	std::shared_ptr<awst::Expression> _lenU64, std::string const& _offVar,
	int _uniqueId, awst::SourceLocation const& _loc)
{
	auto u64 = awst::WType::uint64Type();
	std::vector<std::shared_ptr<awst::Statement>> out;
	std::string lenVar = awst::generatedName("__bytesalloc_len_") + std::to_string(_uniqueId);
	out.push_back(awst::makeAssignmentStatement(
		awst::makeVarExpression(lenVar, u64, _loc), std::move(_lenU64), _loc));
	auto lenRead = [&]() { return awst::makeVarExpression(lenVar, u64, _loc); };
	// [32-byte length word][payload] is one object: header plus payload. The
	// allocator rounds the payload's tail to a full word.
	for (auto& statement: emitMemoryAlloc(_typeMapper,
		awst::makeUInt64BinOp(awst::makeIntegerConstant(uint64_t{MemoryLayout::word}, _loc),
			awst::UInt64BinaryOperator::Add, lenRead(), _loc), _offVar, _loc))
		out.push_back(std::move(statement));
	auto lenWord = awst::makeUInt64Word(lenRead(), _loc);
	writeMemWordDirect(_typeMapper, awst::makeVarExpression(_offVar, u64, _loc), std::move(lenWord), _loc, out);
	return out;
}

namespace
{
/// The residue mod 32 of a constant offset.
std::optional<unsigned> residueMod32(awst::Expression const& _offset)
{
	if (auto const value = awst::uint64Literal(&_offset)) return static_cast<unsigned>(*value % 32);
	return std::nullopt;
}
}

std::shared_ptr<awst::Expression> EvmMemoryAccess::readMemStackRange(
	TypeMapper& _typeMapper,
	std::shared_ptr<awst::Expression> _offset,
	std::shared_ptr<awst::Expression> _length,
	awst::SourceLocation const& _loc,
	bool _aligned)
{
	noteMemoryUse(_typeMapper);
	auto const _scratch = _typeMapper.scratchLayout();
	auto ss = [&]() { return awst::makeIntegerConstant(static_cast<uint64_t>(SLOT_SIZE), _loc); };
	// A read of L bytes at residue r stays inside the slot when L + r <= 32:
	// SLOT_SIZE is a multiple of 32, so `sub` is at most SLOT_SIZE-32+r and at
	// least 32-r bytes remain. Proving it drops the straddle arm entirely.
	std::optional<unsigned> const offAlign = _aligned ? std::optional<unsigned>{0} : residueMod32(*_offset);
	auto const constLen = awst::uint64Literal(_length.get());
	bool const provablyInSlot = constLen && (*constLen <= 1
		|| (offAlign && *constLen <= 32 && *constLen + *offAlign <= 32));

	// Both feed the slot/sub math AND both straddle arms — evaluate once.
	auto len = awst::makeEvalOnce(std::move(_length), _loc);
	auto off = checkedMemoryRangeOffset(_typeMapper, std::move(_offset), len, _loc);

	auto loads = [&](int _slotDelta) { return loadPage(pageSlot(off, _scratch.memoryFirst() + _slotDelta, _loc), _loc); };
	auto sub = [&]() { return pageOffset(off, _loc); };
	// Bytes available in the starting slot from `sub` onwards.
	auto avail = [&]() { return awst::makeUInt64BinOp(ss(), awst::UInt64BinaryOperator::Sub, sub(), _loc); };

	// Straddling SLOT_SIZE is only reachable from an UNALIGNED offset (the
	// slot size is a multiple of 32), which is exactly what the range
	// word-loops produce: tail of this slot ++ head of the next, the same
	// stitch a constant-offset read does. Without it extract3 would run off the
	// end of the 4096-byte slot and panic on code EVM runs fine. A stack VALUE is at most one AVM element (SLOT_SIZE bytes),
	// so it can never span more than two slots.
	auto inSlot = awst::makeExtract3(loads(0), sub(), len, _loc);
	auto straddle = awst::makeConcat(
		awst::makeExtract3(loads(0), sub(), avail(), _loc),
		awst::makeExtract3(loads(1), awst::makeIntegerConstant("0", _loc),
			awst::makeUInt64BinOp(len, awst::UInt64BinaryOperator::Sub, avail(), _loc), _loc),
		_loc);
	// A zero length maps the offset to 0: extract3(page, 0, 0) is empty.
	if (provablyInSlot) return inSlot;
	return awst::makeConditional(
		awst::makeNumericCompare(len, awst::NumericComparison::Lte, avail(), _loc),
		std::move(inSlot), std::move(straddle), awst::WType::bytesType(), _loc);
}

std::shared_ptr<awst::Expression> EvmMemoryAccess::checkedMemoryRangeOffset(
	TypeMapper& _typeMapper, std::shared_ptr<awst::Expression> _offset,
	std::shared_ptr<awst::Expression> _length, awst::SourceLocation const& _loc, bool _stackValue)
{
	noteMemoryUse(_typeMapper);
	auto const _scratch = _typeMapper.scratchLayout();
	auto len = awst::makeEvalOnce(std::move(_length), _loc);
	auto off = awst::makeEvalOnce(std::move(_offset), _loc);
	auto capacity = uint64_t{SLOT_SIZE} * _scratch.memoryCount();
	std::shared_ptr<awst::Expression> fits;
	// A known extent (especially a word) needs one offset comparison, not
	// a zero-length branch plus two general range comparisons at every load.
	auto const fixed = awst::uint64Literal(len.get());
	if (fixed)
	{
		auto count = *fixed;
		if (count == 0) return awst::makeZero(_loc);
		// Past the last page is past slot 255, which faults: only an extent no
		// page holds needs a check.
		if (count > capacity || (_stackValue && count > avm::maxAvmBytesSize))
			fits = awst::makeFalse(_loc);
	}
	else
	{
		if (_stackValue)
			fits = awst::makeNumericCompare(len, awst::NumericComparison::Lte,
				awst::makeIntegerConstant(uint64_t{avm::maxAvmBytesSize}, _loc), _loc);
	}
	std::shared_ptr<awst::Expression> result = off;
	if (fits)
	{
		result = awst::makeCheckedMaybe(awst::makeTupleExpression(awst::withFlag(awst::WType::uint64Type()), _loc,
			{off, std::move(fits)}), awst::WType::uint64Type(), "EVM memory range exceeds modeled capacity or AVM value size", _loc);
	}
	if (_scratch.tracksMemorySize())
	{
		// One shared side-effecting helper keeps discarded reads observable and
		// avoids duplicating the high-water update at every memory access.
		std::string const id = "__puyasol_memory_touch";
		auto type = awst::WType::uint64Type();
		outlinedHelper(_typeMapper.artifacts(), id, [&] { return id; }, {{"offset", type, _loc}, {"length", type, _loc}},
			type, /*_pure=*/false, _loc, [&](awst::Block& body) {
				auto offset = awst::makeVarExpression("offset", type, _loc);
				auto length = awst::makeVarExpression("length", type, _loc);
				auto extent = awst::makeEvalOnce(awst::makeUInt64BinOp(awst::makeUInt64BinOp(
					awst::makeUInt64BinOp(offset, awst::UInt64BinaryOperator::Add, length, _loc),
					awst::UInt64BinaryOperator::Add, awst::makeIntegerConstant(31, _loc), _loc),
					awst::UInt64BinaryOperator::BitAnd, awst::makeIntegerConstant(~uint64_t{31}, _loc), _loc), _loc);
				auto previous = awst::makeEvalOnce(awst::makeIntrinsicCall("load", type,
					_loc, {ScratchLayout::memorySizeSlot}), _loc);
				auto expanded = awst::makeConditional(awst::makeNumericCompare(previous, awst::NumericComparison::Lt, extent, _loc),
					extent, previous, type, _loc);
				body.body = {awst::makeExpressionStatement(awst::makeStoreSlot(ScratchLayout::memorySizeSlot, expanded, _loc), _loc),
					awst::makeReturnStatement(offset, _loc)};
			});
		result = awst::makeSubroutineCall(awst::SubroutineID{id}, awst::WType::uint64Type(), _loc, {
			{std::nullopt, std::move(result)}, {std::nullopt, len}});
	}
	if (fixed) return awst::makeEvalOnce(std::move(result), _loc);
	return awst::makeEvalOnce(awst::makeConditional(
		awst::makeNumericCompare(len, awst::NumericComparison::Eq, awst::makeZero(_loc), _loc),
		awst::makeZero(_loc), std::move(result), awst::WType::uint64Type(), _loc), _loc);
}

std::shared_ptr<awst::Expression> EvmMemoryAccess::readMemWordDirect(
	TypeMapper& _typeMapper,
	std::shared_ptr<awst::Expression> _offset, awst::SourceLocation const& _loc, bool _unaligned)
{
	if (!dynamic_cast<awst::IntegerConstant const*>(_offset.get()))
		return awst::makeSubroutineCall(awst::SubroutineID{memoryBufferSubroutine(_typeMapper, false, _loc, false, _unaligned)},
			awst::WType::bytesType(), _loc, {
			{std::nullopt, std::move(_offset)}});
	return readMemStackRange(_typeMapper, std::move(_offset), awst::makeIntegerConstant("32", _loc), _loc);
}

std::shared_ptr<awst::Expression> EvmMemoryAccess::readMemRangeDirect(
	TypeMapper& _typeMapper,
	std::shared_ptr<awst::Expression> _offset, int _byteLen, awst::SourceLocation const& _loc)
{
	noteMemoryUse(_typeMapper);
	if (_byteLen < 0) throw std::logic_error("Negative memory range length");
	if (_byteLen == 0) return awst::makeBytesConstant({}, _loc);
	// Read the actual extent, not rounded-up words: a short range at the
	// modeled memory end must not over-read. Larger ranges share one helper.
	auto length = awst::makeIntegerConstant(_byteLen, _loc);
	if (_byteLen <= 32)
		return readMemStackRange(_typeMapper,
			std::move(_offset), std::move(length), _loc);
	return awst::makeSubroutineCall(awst::SubroutineID{memoryBufferSubroutine(_typeMapper, false, _loc, true)}, awst::WType::bytesType(), _loc, {
		{std::nullopt, std::move(_offset)}, {std::nullopt, std::move(length)}});
}

std::shared_ptr<awst::Expression> EvmMemoryAccess::readMemByte(
	TypeMapper& _typeMapper, std::shared_ptr<awst::Expression> _offset, awst::SourceLocation const& _loc)
{
	bool const word = _typeMapper.scratchLayout().tracksMemorySize();
	auto bytes = readMemRangeDirect(_typeMapper, std::move(_offset), word ? 32 : 1, _loc);
	if (word) bytes = awst::makeExtract(std::move(bytes), 0, 1, _loc);
	return bytes;
}

void EvmMemoryAccess::writeMemFixedDirect(
	TypeMapper& _typeMapper,
	std::shared_ptr<awst::Expression> _offset, std::shared_ptr<awst::Expression> _bytes,
	awst::SourceLocation const& _loc, std::vector<std::shared_ptr<awst::Statement>>& _out)
{
	auto call = awst::makeSubroutineCall(awst::SubroutineID{memoryBufferSubroutine(_typeMapper, true, _loc, true)}, awst::WType::voidType(), _loc, {
		{std::nullopt, std::move(_offset)},
		{std::nullopt, std::move(_bytes)}});
	_out.push_back(awst::makeExpressionStatement(std::move(call), _loc));
}

void EvmMemoryAccess::copyMemRangeDirect(
	TypeMapper& mapper, std::shared_ptr<awst::Expression> destination,
	std::shared_ptr<awst::Expression> source, std::shared_ptr<awst::Expression> length,
	awst::SourceLocation const& loc, std::vector<std::shared_ptr<awst::Statement>>& out)
{
	noteMemoryUse(mapper);
	std::string const id = "__puyasol_memory_copy";
	auto const* type = awst::WType::uint64Type();
	outlinedHelper(mapper.artifacts(), id, [&] { return id; }, {{"dst", type, loc}, {"src", type, loc}, {"count", type, loc}},
		awst::WType::voidType(), /*_pure=*/false, loc, [&](awst::Block& body) {
			auto var = [&](std::string const& name) { return awst::makeVarExpression(name, type, loc); };
			auto u64 = [&](uint64_t n) { return awst::makeIntegerConstant(n, loc); };
			auto add = [&](auto a, auto b) {
				return awst::makeUInt64BinOp(a, awst::UInt64BinaryOperator::Add, b, loc);
			};
			auto sub = [&](auto a, auto b) {
				return awst::makeUInt64BinOp(a, awst::UInt64BinaryOperator::Sub, b, loc);
			};
			auto src = var("src"), dst = var("dst"), count = var("count"), left = var("left"), chunk = var("chunk"), offset = var("offset");
			auto loop = awst::makeBlock(loc);
			// each chunk's read and write check and touch their own range
			body.body.push_back(awst::makeAssignmentStatement(left, count, loc));
			loop->body.push_back(awst::makeAssignmentStatement(chunk, awst::makeConditional(
				awst::makeNumericCompare(left, awst::NumericComparison::Lt, u64(SLOT_SIZE), loc), left, u64(SLOT_SIZE), type, loc), loc));
			loop->body.push_back(awst::makeAssignmentStatement(offset, awst::makeConditional(
				awst::makeNumericCompare(dst, awst::NumericComparison::Gt, src, loc), sub(left, chunk), sub(count, left), type, loc), loc));
			writeMemFixedDirect(mapper, add(dst, offset), readMemStackRange(mapper, add(src, offset), chunk, loc), loc, loop->body);
			loop->body.push_back(awst::makeAssignmentStatement(left, sub(left, chunk), loc));
			body.body.push_back(awst::makeWhileLoop(awst::makeNumericCompare(left, awst::NumericComparison::Ne, u64(0), loc), loop, loc));
			body.body.push_back(awst::makeReturnStatement(nullptr, loc));
		});
	auto call = awst::makeSubroutineCall(awst::SubroutineID{id}, awst::WType::voidType(), loc, {
		{std::nullopt, std::move(destination)},
		{std::nullopt, std::move(source)},
		{std::nullopt, std::move(length)}});
	out.push_back(awst::makeExpressionStatement(std::move(call), loc));
}

void EvmMemoryAccess::writeMemBytesDirect(
	TypeMapper& _typeMapper,
	std::shared_ptr<awst::Expression> _offU64,
	std::shared_ptr<awst::Expression> _bytesValue,
	int _uniqueId,
	awst::SourceLocation const& _loc,
	std::vector<std::shared_ptr<awst::Statement>>& _out)
{
	auto suffix = std::to_string(_uniqueId);
	auto bytes = awst::makeVarExpression(awst::generatedName("__blobw_value_") + suffix, awst::WType::bytesType(), _loc);
	_out.push_back(awst::makeAssignmentStatement(bytes, std::move(_bytesValue), _loc));
	// Preserve the allocator's zeroed final word without appending an entire
	// unused word (which would make a full 4096-byte value overflow the stack limit).
	auto width = awst::makeIntegerConstant(32, _loc);
	auto remainder = awst::makeUInt64BinOp(awst::makeLen(bytes, _loc),
		awst::UInt64BinaryOperator::Mod, width, _loc);
	auto padding = awst::makeUInt64BinOp(awst::makeUInt64BinOp(width,
		awst::UInt64BinaryOperator::Sub, std::move(remainder), _loc),
		awst::UInt64BinaryOperator::Mod, width, _loc);
	auto call = awst::makeSubroutineCall(awst::SubroutineID{memoryBufferSubroutine(_typeMapper, true, _loc, true)}, awst::WType::voidType(), _loc, {
		{std::nullopt, std::move(_offU64)},
		{std::nullopt, awst::makeConcat(bytes, awst::makeBzero(std::move(padding), _loc), _loc)}});
	_out.push_back(awst::makeExpressionStatement(std::move(call), _loc));
}

void EvmMemoryAccess::writeMemWordDirect(
	TypeMapper& _typeMapper,
	std::shared_ptr<awst::Expression> _offset, std::shared_ptr<awst::Expression> _value32,
	awst::SourceLocation const& _loc, std::vector<std::shared_ptr<awst::Statement>>& _out, bool _unaligned)
{
	if (dynamic_cast<awst::IntegerConstant const*>(_offset.get()))
		return writeMemRangeInline(_typeMapper,
			std::move(_offset), std::move(_value32), _loc, _out, /*_aligned=*/false, true);
	auto call = awst::makeSubroutineCall(awst::SubroutineID{memoryBufferSubroutine(_typeMapper, true, _loc, false, _unaligned)}, awst::WType::voidType(), _loc, {
		{std::nullopt, std::move(_offset)},
		{std::nullopt, std::move(_value32)}});
	_out.push_back(awst::makeExpressionStatement(std::move(call), _loc));
}

std::string EvmMemoryAccess::memoryHelperId(bool _write, MemoryHelper _kind)
{
	return std::string("__puyasol_memory_") + (_write ? "write_" : "read_")
		+ (_kind == MemoryHelper::Range ? "range" : _kind == MemoryHelper::UnalignedWord ? "unaligned_word" : "word");
}

std::string EvmMemoryAccess::memoryBufferSubroutine(
	TypeMapper& _typeMapper, bool _write, awst::SourceLocation const& _loc, bool _byteRange, bool _unaligned)
{
	noteMemoryUse(_typeMapper);
	// Byte cursors and Yul offsets need the cross-page word path even when typed fields align.
	// Reuse the normal word helper when it already handles unaligned offsets. Without raw access,
	// typed fields align unless an allocation advances FMP by a non-word size. Assembly that only
	// reads memory keeps them aligned too, when nothing else needs the cross-page helper they would
	// otherwise share (a Yul word at a non-literal offset, a memory ABI encoding).
	auto const& program = _typeMapper.program();
	bool const wordFieldsAligned = !program.hasUnalignedMemoryAllocations && (!program.hasRawMemoryAccess
		|| (!program.hasRawOrTemporaryMemoryWrites && !program.hasYulDynamicMemoryWords && !program.hasMemoryEncoding));
	std::string const id = memoryHelperId(_write, _byteRange ? MemoryHelper::Range
		: _unaligned && wordFieldsAligned ? MemoryHelper::UnalignedWord : MemoryHelper::Word);
	auto const* u64 = awst::WType::uint64Type();
	auto const* bytes = awst::WType::bytesType();
	std::vector<awst::SubroutineArgument> args{{"off", u64, _loc}};
	if (_write) args.emplace_back("value", bytes, _loc);
	else if (_byteRange) args.emplace_back("length", u64, _loc);
	// With no raw writes or unaligned allocations, word fields are 32-aligned
	// (fields are word multiples, pages are 4096), so none straddle a page.
	bool const align = !_byteRange && !_unaligned && wordFieldsAligned;
	// Reads are not pure: Puya's dead-code removal drops an unused pure call, and a read can fail. Both
	// helpers retain one body regardless of Puya's selective Yul inlining.
	return outlinedHelper(_typeMapper.artifacts(), id, [&] { return id; }, std::move(args),
		_write ? awst::WType::voidType() : bytes, /*_pure=*/false, _loc, [&](awst::Block& body) {
			auto off = awst::makeVarExpression("off", u64, _loc);
			if (_write)
			{
				writeMemRangeInline(_typeMapper, off, awst::makeVarExpression("value", bytes, _loc),
					_loc, body.body, align, !_byteRange);
				body.body.push_back(awst::makeReturnStatement(nullptr, _loc));
			}
			else
			{
				std::shared_ptr<awst::Expression> length = _byteRange
					? std::shared_ptr<awst::Expression>(awst::makeVarExpression("length", u64, _loc))
					: awst::makeIntegerConstant("32", _loc);
				body.body.push_back(awst::makeReturnStatement(readMemStackRange(_typeMapper, off,
					std::move(length), _loc, align), _loc));
			}
		});
}

void EvmMemoryAccess::writeMemRangeInline(
	TypeMapper& _typeMapper,
	std::shared_ptr<awst::Expression> _offset, std::shared_ptr<awst::Expression> _value32,
	awst::SourceLocation const& _loc, std::vector<std::shared_ptr<awst::Statement>>& _out,
	bool _aligned, bool _word)
{
	noteMemoryUse(_typeMapper);
	int id = awst::NameGen::next("MemoryOps.dynamicStore");
	auto ss = [&]() { return awst::makeIntegerConstant(static_cast<uint64_t>(SLOT_SIZE), _loc); };
	// A word at a multiple of 32 lies in one page: a constant offset says so itself.
	bool const writeIsAligned = _word && (_aligned || residueMod32(*_offset) == 0u);


	std::string slotN = awst::generatedName("__blobw_slot_") + std::to_string(id);
	std::string subN = awst::generatedName("__blobw_sub_") + std::to_string(id);
	std::string valN = awst::generatedName("__blobw_val_") + std::to_string(id);
	auto u64v = [&](std::string const& n) -> std::shared_ptr<awst::Expression> { return awst::makeVarExpression(n, awst::WType::uint64Type(), _loc); };
	auto valR = [&]() { return awst::makeVarExpression(valN, awst::WType::bytesType(), _loc); };

	_out.push_back(awst::makeAssignmentStatement(valR(), std::move(_value32), _loc));
	std::shared_ptr<awst::Expression> len = _word
		? std::shared_ptr<awst::Expression>(awst::makeIntegerConstant("32", _loc))
		: awst::makeLen(valR(), _loc);
	_offset = checkedMemoryRangeOffset(_typeMapper, std::move(_offset), len, _loc);
	// A zero length maps the offset to 0, where the write is a no-op replace3.
	auto& writes = _out;

	writes.push_back(awst::makeAssignmentStatement(u64v(slotN),
		pageSlot(_offset, _typeMapper.scratchLayout().memoryFirst(), _loc), _loc));
	writes.push_back(awst::makeAssignmentStatement(u64v(subN), pageOffset(std::move(_offset), _loc), _loc));

	// In-slot write, or — for an UNALIGNED offset within 31 bytes of the
	// SLOT_SIZE boundary — split across the two adjacent slots, mirroring
	// readMemStackRange. Without the split, replace3 would run past the end of
	// the 4096-byte slot and panic (the range word-loops reach here from
	// arbitrary offsets: mcopy, returndatacopy, precompile output).
	// A 32-byte write at a 32-aligned offset has sub <= SLOT_SIZE-32 always,
	// so the split arm is unreachable (see readMemStackRange).
	if (writeIsAligned)
		writes.push_back(replaceInPage(u64v(slotN), u64v(subN), valR(), _loc));
	else
	{
		auto firstLen = [&]() {
			return awst::makeUInt64BinOp(ss(), awst::UInt64BinaryOperator::Sub, u64v(subN), _loc);
		};
		auto split = awst::makeBlock(_loc);
		split->body.push_back(replaceInPage(u64v(slotN), u64v(subN),
			awst::makeExtract3(valR(), awst::makeIntegerConstant("0", _loc), firstLen(), _loc), _loc));
		split->body.push_back(replaceInPage(
			awst::makeUInt64BinOp(u64v(slotN), awst::UInt64BinaryOperator::Add, awst::makeOne(_loc), _loc),
			awst::makeIntegerConstant("0", _loc),
			awst::makeExtract3(valR(), firstLen(),
				awst::makeUInt64BinOp(len, awst::UInt64BinaryOperator::Sub, firstLen(), _loc), _loc), _loc));
		writes.push_back(awst::makeIfElse(
			awst::makeNumericCompare(len, awst::NumericComparison::Lte,
				awst::makeUInt64BinOp(ss(), awst::UInt64BinaryOperator::Sub, u64v(subN), _loc), _loc),
			awst::makeBlock(_loc, {replaceInPage(u64v(slotN), u64v(subN), valR(), _loc)}), std::move(split), _loc));
	}
}

void EvmMemoryAccess::writeMemByteDirect(
	TypeMapper& _typeMapper,
	std::shared_ptr<awst::Expression> _offset,
	std::shared_ptr<awst::Expression> _valueByte,
	awst::SourceLocation const& _loc,
	std::vector<std::shared_ptr<awst::Statement>>& _out)
{
	noteMemoryUse(_typeMapper);
	auto const _scratch = _typeMapper.scratchLayout();
	auto offset = awst::makeEvalOnce(std::move(_offset), _loc);
	if (_scratch.tracksMemorySize())
		offset = checkedMemoryRangeOffset(_typeMapper, offset, awst::makeOne(_loc), _loc);
	_out.push_back(replaceInPage(pageSlot(offset, _scratch.memoryFirst(), _loc), pageOffset(offset, _loc),
		std::move(_valueByte), _loc));
}

} // namespace puyasol::builder
