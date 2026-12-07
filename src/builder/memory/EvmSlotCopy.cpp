/// @file EvmSlotCopy.cpp
/// Copies into storage, as solc makes them (legacy
/// GenericStorageItem::storeValue and ArrayUtils::copyArrayToStorage, via-IR
/// copy_struct_to_storage and copy_array_to_storage): member by member and
/// element by element, mappings skipped, the destination's old tail cleared.
/// A source in storage can share words with its destination, so its copy runs
/// in solc's order whatever its size: each aggregate has one outlined copy
/// that does nothing onto itself; a value member is read, then written; an
/// array stores its new length and clears its tail before the first element;
/// value words move one at a time, the next source word read before the word
/// before it is written; bytes data words one at a time, the slot word last.
/// From memory, whatever fits one AVM value takes writeAny; the rest moves a
/// storage page run at a time, and every struct or array of aggregates has
/// one outlined copy. A recursive type's copy calls itself again.
/// An assigned value of a recursive type goes through solc's overlap check
/// first (assignFrom): a destination that holds its source would read words
/// the copy has written, so the source is copied to memory and stored from
/// there.

#include "builder/memory/CopyEmit.h"
#include "builder/memory/EvmMemoryCodec.h"
#include "builder/memory/StorageMemoryCopy.h"
#include "builder/abi/EvmValueCodec.h"
#include "builder/storage/slot/SlotWordCodec.h"
#include "builder/avm/BuildArtifacts.h"
#include "builder/solc/SolcFacts.h"
#include "builder/solc/SolcTypes.h"
#include "builder/storage/slot/EvmSlotLowering.h"
#include "builder/storage/slot/SlotHandleAccess.h"
#include "builder/storage/StorageLayout.h"
#include "builder/memory/EvmMemoryAccess.h"
#include "builder/memory/MemoryLayout.h"
#include "builder/types/TargetProfile.h"
#include "builder/types/Arc4Defaults.h"
#include "builder/types/ConversionPlan.h"
#include "builder/types/TypeCoercion.h"
#include "builder/types/EncodedSize.h"
#include "builder/types/IntCoercion.h"
#include "builder/types/TypeMapper.h"
#include "awst/NameGen.h"
#include "AvmLimits.h"

#include <libsolidity/ast/AST.h>
#include <libsolidity/ast/TypeProvider.h>
#include <libsolidity/ast/Types.h>
#include <libsolidity/codegen/CompilerUtils.h>

#include <limits>

namespace puyasol::builder
{

using namespace solidity::frontend;

namespace
{

using Statements = std::vector<std::shared_ptr<awst::Statement>>;
using Expr = std::shared_ptr<awst::Expression>;

/// The vocabulary of the copy helpers: uint64 and bytes locals, and handle
/// parameters `<p>slot`.
struct Emit: CopyEmit
{
	std::shared_ptr<awst::Block> block(Statements statements = {}) const { return awst::makeBlock(loc, std::move(statements)); }

	std::vector<awst::SubroutineArgument> params(std::string const& prefix) const
	{
		return SlotHandleAccess::handleParams(prefix, loc).first;
	}
	/// The parameters of an outlined copy: the destination, then the source slot or the memory offset `mem`.
	std::vector<awst::SubroutineArgument> copyParams(bool memory) const
	{
		auto args = params("to_");
		if (memory) args.emplace_back("mem", awst::WType::uint64Type(), loc);
		else
			for (auto& a: params("from_")) args.push_back(std::move(a));
		return args;
	}
	/// Slot parameter (or local) `prefix`, read afresh.
	Expr handle(std::string const& prefix) const { return SlotHandleAccess::handleParams(prefix, loc).second; }
	/// Bind the slot `value` to the local of `prefix`.
	void pin(std::string const& prefix, Expr value, Statements& out) const
	{
		out.push_back(set(big(prefix + "slot"), std::move(value)));
	}
	/// `ceil(value / per)`.
	Expr words(Expr value, uint64_t per) const
	{
		return per == 1 ? value
			: op(op(std::move(value), awst::UInt64BinaryOperator::Add, u64(per - 1)),
				awst::UInt64BinaryOperator::FloorDiv, u64(per));
	}
	std::shared_ptr<awst::Statement> call(std::string const& id, std::vector<Expr> handles, std::vector<Expr> values = {}) const
	{
		auto expression = awst::makeSubroutineCall(awst::SubroutineID{id}, awst::WType::voidType(), loc, {});
		for (auto& h: handles)
			for (auto& part: SlotHandleAccess::slotArgs(std::move(h), loc, false)) expression->args.push_back(std::move(part));
		for (auto& value: values) expression->args.push_back({std::nullopt, std::move(value)});
		return awst::makeExpressionStatement(std::move(expression), loc);
	}
	/// A storage length as uint64 (solc's lengths stay below 2^64).
	Expr length(Expr slot, Statements& out) const
	{
		return IntCoercion::checkedIndexToUint64(out, SlotHandleAccess::readSlot(std::move(slot), loc), loc);
	}

	enum class Encoded { Length, DataWords };

	/// `result` = what the bytes/string encoding in local `word` holds: its byte length (solc's
	/// extract_byte_array_length: half the word when long, odd last byte; half the last byte when short), or
	/// its data words (ceil(len / 32) when long, else 0). An encoding whose form disagrees with its length
	/// reverts, as solc's panic 0x22.
	void encoded(Encoded what, std::string const& word, std::string const& result, Statements& out) const
	{
		bool const dataWords = what == Encoded::DataWords;
		if (dataWords) out.push_back(set(var(result), u64(0)));
		auto last = [&] { return awst::makeBtoi(awst::makeExtract(bytes(word), 31, 1, loc), loc); };
		auto longForm = block();
		auto length = IntCoercion::checkedIndexToUint64(longForm->body, awst::makeBigUIntBinOp(
			awst::makeAsBiguint(bytes(word), loc), awst::BigUIntBinaryOperator::FloorDiv,
			awst::makeIntegerConstant("2", loc, awst::WType::biguintType()), loc), loc);
		longForm->body.push_back(set(var(result), std::move(length)));
		longForm->body.push_back(awst::makeAssertStatement(cmp(var(result), awst::NumericComparison::Gte, u64(32)), loc,
			"invalid storage byte array encoding"));
		if (dataWords) longForm->body.push_back(set(var(result), words(var(result), 32)));
		auto shortForm = block({awst::makeAssertStatement(cmp(last(), awst::NumericComparison::Lt, u64(64)), loc,
			"invalid storage byte array encoding")});
		if (!dataWords)
			shortForm->body.push_back(set(var(result), op(last(), awst::UInt64BinaryOperator::FloorDiv, u64(2))));
		out.push_back(awst::makeIfElse(
			cmp(op(last(), awst::UInt64BinaryOperator::Mod, u64(2)), awst::NumericComparison::Eq, u64(1)),
			std::move(longForm), std::move(shortForm), loc));
	}

	/// solc's copies from storage begin `if eq(slot, value) { leave }`: a copy
	/// onto itself changes no byte, not even one that no element owns.
	std::shared_ptr<awst::Statement> leaveIfSame() const
	{
		return awst::makeIfElse(cmp(handle("to_"), awst::NumericComparison::Eq, handle("from_")),
			block({awst::makeReturnStatement(nullptr, loc)}), nullptr, loc);
	}
	/// `slot` as solc holds a slot, a word: the slot after the last one is the first.
	Expr word(Expr slot) const { return awst::makeAsBiguint(awst::makeWord32(std::move(slot), loc), loc); }
	/// A constant count of slots.
	Expr slots(solidity::u256 const& count) const
	{
		return awst::makeIntegerConstant(count.str(), loc, awst::WType::biguintType());
	}
	/// solc's `lt(sub(slot, start), size)`: the word `slot` is one of the `size` slots from the word `start`,
	/// counted past the last slot into the first.
	Expr within(Expr slot, Expr start, Expr size) const
	{
		auto past = awst::makeBigUIntBinOp(std::move(slot), awst::BigUIntBinaryOperator::Add,
			awst::makeIntegerConstant((solidity::bigint(1) << 256).str(), loc, awst::WType::biguintType()), loc);
		return cmp(word(awst::makeBigUIntBinOp(std::move(past), awst::BigUIntBinaryOperator::Sub, std::move(start), loc)),
			awst::NumericComparison::Lt, std::move(size));
	}
	/// The answer of the outlined check `id` (holdsHelper) for two slots.
	Expr holds(std::string const& id, Expr target, Expr source) const
	{
		auto expression = awst::makeSubroutineCall(awst::SubroutineID{id}, awst::WType::boolType(), loc, {});
		for (auto* handle: {&target, &source})
			for (auto& part: SlotHandleAccess::slotArgs(std::move(*handle), loc, false)) expression->args.push_back(std::move(part));
		return expression;
	}
	/// The low bytes of the biguint `word` that uint64 local `width` counts.
	Expr lowBytes(Expr word, std::string const& width) const
	{
		return awst::makeAsBiguint(awst::makeExtract3(awst::makeWord32(std::move(word), loc),
			op(u64(32), awst::UInt64BinaryOperator::Sub, var(width)), var(width), loc), loc);
	}
	/// The high bytes of the biguint `word` that uint64 local `width` counts, then zeros.
	Expr highBytes(Expr word, std::string const& width) const
	{
		return awst::makeAsBiguint(awst::makeConcat(awst::makeExtract3(awst::makeWord32(std::move(word), loc), u64(0),
			var(width), loc), awst::makeBzero(op(u64(32), awst::UInt64BinaryOperator::Sub, var(width)), loc), loc), loc);
	}

	/// solc's resize_array of the array whose data starts at `td_`, from `old`
	/// elements to `count`, `per` of `size` bytes to a word: when it shrinks,
	/// the last word kept keeps only its elements' bytes (a packed array) and
	/// the words past it are zeroed, before any element is copied.
	void clearTail(uint64_t per, uint64_t size, Statements& out) const
	{
		auto shrink = block({set(var("kept"), words(var("count"), per)), set(var("oldwords"), words(var("old"), per))});
		if (per > 1)
		{
			auto partial = block({set(var("keep"), op(op(var("count"), awst::UInt64BinaryOperator::Mod, u64(per)),
				awst::UInt64BinaryOperator::Mult, u64(size))), set(big("at_slot"), SlotHandleAccess::advance(handle("td_"),
				op(var("kept"), awst::UInt64BinaryOperator::Sub, u64(1)), loc))});
			partial->body.push_back(SlotHandleAccess::writeSlot(handle("at_"),
				lowBytes(SlotHandleAccess::readSlot(handle("at_"), loc), "keep"), loc));
			shrink->body.push_back(awst::makeIfElse(cmp(op(var("count"), awst::UInt64BinaryOperator::Mod, u64(per)),
				awst::NumericComparison::Ne, u64(0)), std::move(partial), nullptr, loc));
		}
		shrink->body.push_back(awst::makeIfElse(cmp(var("oldwords"), awst::NumericComparison::Gt, var("kept")),
			block({call(clearHelper(), {SlotHandleAccess::advance(handle("td_"), var("kept"), loc)},
				{op(var("oldwords"), awst::UInt64BinaryOperator::Sub, var("kept"))})}), nullptr, loc));
		out.push_back(awst::makeIfElse(cmp(var("count"), awst::NumericComparison::Lt, var("old")), std::move(shrink),
			nullptr, loc));
	}

	/// `__puyasol_s2s_words(to, from, n, width, last)`: n ≥ 1 words from
	/// `from` to `to`, one at a time; each keeps its low `width` bytes, the
	/// last its low `last` bytes. solc's order: the next source word is read
	/// before the word before it is written.
	std::string wordsHelper() const
	{
		auto args = copyParams(false);
		for (char const* name: {"n", "width", "last"}) args.emplace_back(name, awst::WType::uint64Type(), loc);
		return outlinedHelper(types.artifacts(), "s2s:words", [] { return std::string("__puyasol_s2s_words"); },
			std::move(args), awst::WType::voidType(), false, loc, [&](awst::Block& body) {
				auto& out = body.body;
				out.push_back(set(big("word"), SlotHandleAccess::readSlot(handle("from_"), loc)));
				auto next = block({set(big("value"), lowBytes(big("word"), "width")), step("from_", u64(1)),
					set(big("word"), SlotHandleAccess::readSlot(handle("from_"), loc)),
					SlotHandleAccess::writeSlot(handle("to_"), big("value"), loc), step("to_", u64(1)),
					set(var("n"), op(var("n"), awst::UInt64BinaryOperator::Sub, u64(1)))});
				out.push_back(awst::makeWhileLoop(cmp(var("n"), awst::NumericComparison::Gt, u64(1)), std::move(next), loc));
				out.push_back(SlotHandleAccess::writeSlot(handle("to_"), lowBytes(big("word"), "last"), loc));
				out.push_back(awst::makeReturnStatement(nullptr, loc));
			});
	}

	/// `__puyasol_s2s_clear(to, n)`: zero n words, a page run at a time.
	std::string clearHelper() const
	{
		auto args = params("to_");
		args.emplace_back("n", awst::WType::uint64Type(), loc);
		return outlinedHelper(types.artifacts(), "s2s:clear", [] { return std::string("__puyasol_s2s_clear"); },
			std::move(args), awst::WType::voidType(), false, loc, [&](awst::Block& body) {
				auto run = block();
				bindRun("to_", var("n"), run->body);
				run->body.push_back(SlotHandleAccess::writeSpan(handle("to_"),
					awst::makeBzero(op(var("run"), awst::UInt64BinaryOperator::Mult, u64(32)), loc), loc));
				run->body.push_back(step("to_", var("run")));
				run->body.push_back(set(var("n"), op(var("n"), awst::UInt64BinaryOperator::Sub, var("run"))));
				body.body.push_back(awst::makeWhileLoop(cmp(var("n"), awst::NumericComparison::Ne, u64(0)), std::move(run), loc));
				body.body.push_back(awst::makeReturnStatement(nullptr, loc));
			});
	}

	/// `__puyasol_s2s_bytes(to, from)`: bytes/string in solc's order
	/// (copy_byte_array_to_storage): both lengths; a long old value's data
	/// words past the new value's zeroed (all of them for a short one); then a
	/// long value's data words one at a time, the last keeping only the value's
	/// bytes, and its slot word last, or a short value read from its slot again.
	std::string bytesHelper() const
	{
		return outlinedHelper(types.artifacts(), "s2s:bytes", [] { return std::string("__puyasol_s2s_bytes"); },
			copyParams(false), awst::WType::voidType(), false, loc, [&](awst::Block& body) {
				auto& out = body.body;
				out.push_back(leaveIfSame());
				out.push_back(set(bytes("head"), awst::makeWord32(SlotHandleAccess::readSlot(handle("from_"), loc), loc)));
				encoded(Encoded::Length, "head", "len", out);
				out.push_back(set(bytes("old"), awst::makeWord32(SlotHandleAccess::readSlot(handle("to_"), loc), loc)));
				encoded(Encoded::Length, "old", "oldlen", out);
				pin("td_", EvmSlotLowering::dynDataBase(handle("to_"), types.profile(), loc), out);
				auto clear = block({set(var("kept"), u64(0))});
				clear->body.push_back(awst::makeIfElse(cmp(var("len"), awst::NumericComparison::Gte, u64(32)),
					block({set(var("kept"), words(var("len"), 32))}), nullptr, loc));
				clear->body.push_back(set(var("oldwords"), words(var("oldlen"), 32)));
				clear->body.push_back(awst::makeIfElse(cmp(var("oldwords"), awst::NumericComparison::Gt, var("kept")),
					block({call(clearHelper(), {SlotHandleAccess::advance(handle("td_"), var("kept"), loc)},
						{op(var("oldwords"), awst::UInt64BinaryOperator::Sub, var("kept"))})}), nullptr, loc));
				out.push_back(awst::makeIfElse(cmp(var("oldlen"), awst::NumericComparison::Gt, var("len")),
					block({awst::makeIfElse(cmp(var("oldlen"), awst::NumericComparison::Gte, u64(32)), std::move(clear),
						nullptr, loc)}), nullptr, loc));
				auto longForm = block();
				pin("fd_", EvmSlotLowering::dynDataBase(handle("from_"), types.profile(), loc), longForm->body);
				longForm->body.push_back(set(var("i"), u64(0)));
				auto word = block({SlotHandleAccess::writeSlot(handle("td_"), SlotHandleAccess::readSlot(handle("fd_"), loc), loc),
					step("td_", u64(1)), step("fd_", u64(1))});
				longForm->body.push_back(awst::makeCountedWhile(var("i"),
					op(var("len"), awst::UInt64BinaryOperator::FloorDiv, u64(32)), std::move(word), loc));
				longForm->body.push_back(set(var("rest"), op(var("len"), awst::UInt64BinaryOperator::Mod, u64(32))));
				longForm->body.push_back(awst::makeIfElse(cmp(var("rest"), awst::NumericComparison::Ne, u64(0)),
					block({SlotHandleAccess::writeSlot(handle("td_"),
						highBytes(SlotHandleAccess::readSlot(handle("fd_"), loc), "rest"), loc)}), nullptr, loc));
				longForm->body.push_back(SlotHandleAccess::writeSlot(handle("to_"), awst::makeUInt64ToBiguint(
					op(op(var("len"), awst::UInt64BinaryOperator::Mult, u64(2)), awst::UInt64BinaryOperator::Add, u64(1)),
					loc), loc));
				// Short: the value's bytes above 2·len, read after the clear (which can reach the source's slot).
				auto shortForm = block({awst::makeIfElse(cmp(var("len"), awst::NumericComparison::Ne, u64(0)),
					block({set(bytes("head"), awst::makeWord32(SlotHandleAccess::readSlot(handle("from_"), loc), loc))}),
					nullptr, loc)});
				shortForm->body.push_back(SlotHandleAccess::writeSlot(handle("to_"), awst::makeAsBiguint(awst::makeConcat(
					awst::makeConcat(awst::makeExtract3(bytes("head"), u64(0), var("len"), loc),
						awst::makeBzero(op(u64(31), awst::UInt64BinaryOperator::Sub, var("len")), loc), loc),
					awst::makeExtract(awst::makeItob(op(var("len"), awst::UInt64BinaryOperator::Mult, u64(2)), loc), 7, 1, loc),
					loc), loc), loc));
				out.push_back(awst::makeIfElse(cmp(var("len"), awst::NumericComparison::Gte, u64(32)), std::move(longForm),
					std::move(shortForm), loc));
				out.push_back(awst::makeReturnStatement(nullptr, loc));
			});
	}

	/// `__puyasol_m2s_words(to, mem, n, last)`: n ≥ 1 memory words from byte
	/// `mem` to storage, a page run at a time; the last keeps its first `last`
	/// bytes.
	std::string memoryWordsHelper() const
	{
		auto args = params("to_");
		for (char const* name: {"mem", "n", "last"}) args.emplace_back(name, awst::WType::uint64Type(), loc);
		return outlinedHelper(types.artifacts(), "m2s:words", [] { return std::string("__puyasol_m2s_words"); },
			std::move(args), awst::WType::voidType(), false, loc, [&](awst::Block& body) {
				auto run = block();
				bindRun("to_", var("n"), run->body);
				run->body.push_back(set(bytes("buf"), EvmMemoryAccess::readMemStackRange(types, var("mem"),
					op(var("run"), awst::UInt64BinaryOperator::Mult, u64(32)), loc)));
				auto masked = block({set(var("at"),
					op(op(var("run"), awst::UInt64BinaryOperator::Sub, u64(1)),
						awst::UInt64BinaryOperator::Mult, u64(32)))});
				masked->body.push_back(set(bytes("buf"), awst::makeConcat(awst::makeConcat(awst::makeExtract3(bytes("buf"),
					u64(0), var("at"), loc), awst::makeExtract3(bytes("buf"), var("at"), var("last"), loc), loc),
					awst::makeBzero(op(u64(32), awst::UInt64BinaryOperator::Sub, var("last")), loc), loc)));
				run->body.push_back(awst::makeIfElse(cmp(var("run"), awst::NumericComparison::Eq, var("n")), std::move(masked), nullptr, loc));
				run->body.push_back(SlotHandleAccess::writeSpan(handle("to_"), bytes("buf"), loc));
				run->body.push_back(step("to_", var("run")));
				run->body.push_back(set(var("mem"),
					op(var("mem"), awst::UInt64BinaryOperator::Add,
						op(var("run"), awst::UInt64BinaryOperator::Mult, u64(32)))));
				run->body.push_back(set(var("n"), op(var("n"), awst::UInt64BinaryOperator::Sub, var("run"))));
				body.body.push_back(awst::makeWhileLoop(cmp(var("n"), awst::NumericComparison::Ne, u64(0)), std::move(run), loc));
				body.body.push_back(awst::makeReturnStatement(nullptr, loc));
			});
	}

	/// `__puyasol_m2s_lanes_<type>(to, mem, n)`: n memory words of `element`
	/// (`size` bytes, `per` to a storage word) packed into their storage
	/// words, a page run at a time; lanes past the last element are zero.
	std::string memoryLanesHelper(Type const* element, uint64_t size, uint64_t per) const
	{
		auto args = params("to_");
		for (char const* name: {"mem", "n"}) args.emplace_back(name, awst::WType::uint64Type(), loc);
		return outlinedHelper(types.artifacts(), "m2s:lanes:" + element->identifier(),
			[&] { return "__puyasol_m2s_lanes_" + std::to_string(types.artifacts().bufferSubroutines.size()); },
			std::move(args), awst::WType::voidType(), false, loc, [&](awst::Block& body) {
				auto run = block();
				bindRun("to_", words(var("n"), per), run->body);
				run->body.push_back(set(bytes("buf"), awst::makeBytesConstant({}, loc)));
				run->body.push_back(set(var("w"), u64(0)));
				auto word = block({set(var("lanes"), u64(per))});
				word->body.push_back(clamp("lanes", var("n")));
				word->body.push_back(set(var("n"), op(var("n"), awst::UInt64BinaryOperator::Sub, var("lanes"))));
				word->body.push_back(set(bytes("word"), awst::makeBytesConstant({}, loc)));
				// Each lane below the ones before it (solc's storage packing).
				auto lane = block();
				auto value = valueFromEvmWord(types, element, EvmMemoryAccess::readMemWordDirect(types, var("mem"), loc),
					loc, lane->body, PaddingPolicy::Clean, AddressWord::Account);
				lane->body.push_back(set(bytes("word"), awst::makeConcat(SlotWordCodec::nativeToPackedBytes(std::move(value),
					types.map(element), static_cast<unsigned>(size), loc), bytes("word"), loc)));
				lane->body.push_back(set(var("mem"), op(var("mem"), awst::UInt64BinaryOperator::Add, u64(32))));
				lane->body.push_back(set(var("lanes"), op(var("lanes"), awst::UInt64BinaryOperator::Sub, u64(1))));
				word->body.push_back(awst::makeWhileLoop(cmp(var("lanes"), awst::NumericComparison::Ne, u64(0)), std::move(lane), loc));
				word->body.push_back(set(bytes("buf"), awst::makeConcat(bytes("buf"), awst::makeConcat(awst::makeBzero(
					op(u64(32), awst::UInt64BinaryOperator::Sub, awst::makeLen(bytes("word"), loc)), loc),
					bytes("word"), loc), loc)));
				run->body.push_back(awst::makeCountedWhile(var("w"), var("run"), std::move(word), loc));
				run->body.push_back(SlotHandleAccess::writeSpan(handle("to_"), bytes("buf"), loc));
				run->body.push_back(step("to_", var("run")));
				body.body.push_back(awst::makeWhileLoop(cmp(var("n"), awst::NumericComparison::Ne, u64(0)), std::move(run), loc));
				body.body.push_back(awst::makeReturnStatement(nullptr, loc));
			});
	}

	/// `__puyasol_m2s_bytes(to, mem)`: the memory bytes/string at `mem`
	/// (length word, then data) in its storage encoding; bytes past the length
	/// in the last data word are not copied.
	std::string memoryBytesHelper() const
	{
		auto args = params("to_");
		args.emplace_back("mem", awst::WType::uint64Type(), loc);
		return outlinedHelper(types.artifacts(), "m2s:bytes", [] { return std::string("__puyasol_m2s_bytes"); },
			std::move(args), awst::WType::voidType(), false, loc, [&](awst::Block& body) {
				auto& out = body.body;
				out.push_back(set(var("len"), readEvmMemoryWord(types, var("mem"), loc)));
				out.push_back(set(bytes("old"), awst::makeWord32(SlotHandleAccess::readSlot(handle("to_"), loc), loc)));
				encoded(Encoded::DataWords, "old", "oldwords", out);
				out.push_back(set(var("count"), words(var("len"), 32)));
				// Short: up to 31 bytes in the slot word above 2·len.
				auto shortForm = block({set(bytes("head"), awst::makeBzero(32, loc)), set(var("count"), u64(0))});
				auto data = block({set(bytes("head"), awst::makeConcat(awst::makeConcat(awst::makeExtract3(
					EvmMemoryAccess::readMemWordDirect(types,
						op(var("mem"), awst::UInt64BinaryOperator::Add, u64(32)), loc),
					u64(0), var("len"), loc),
					awst::makeBzero(op(u64(31), awst::UInt64BinaryOperator::Sub, var("len")), loc), loc),
					awst::makeExtract(
						awst::makeItob(op(var("len"), awst::UInt64BinaryOperator::Mult, u64(2)), loc), 7, 1, loc),
					loc))});
				shortForm->body.push_back(awst::makeIfElse(cmp(var("len"), awst::NumericComparison::Ne, u64(0)), std::move(data), nullptr, loc));
				// Long: 2·len + 1 in the slot, the data words at its hash, the last one only the value's bytes.
				auto longForm = block({set(bytes("head"), awst::makeWord32(awst::makeItob(
					op(op(var("len"), awst::UInt64BinaryOperator::Mult, u64(2)),
						awst::UInt64BinaryOperator::Add, u64(1)),
					loc), loc))});
				longForm->body.push_back(call(memoryWordsHelper(), {EvmSlotLowering::dynDataBase(handle("to_"), types.profile(), loc)},
					{op(var("mem"), awst::UInt64BinaryOperator::Add, u64(32)), var("count"),
						op(var("len"), awst::UInt64BinaryOperator::Sub,
							op(op(var("count"), awst::UInt64BinaryOperator::Sub, u64(1)),
								awst::UInt64BinaryOperator::Mult, u64(32)))}));
				out.push_back(awst::makeIfElse(cmp(var("len"), awst::NumericComparison::Lt, u64(32)), std::move(shortForm),
					std::move(longForm), loc));
				out.push_back(SlotHandleAccess::writeSlot(handle("to_"), awst::makeAsBiguint(bytes("head"), loc), loc));
				auto clear = block({call(clearHelper(), {SlotHandleAccess::advance(EvmSlotLowering::dynDataBase(handle("to_"),
					types.profile(), loc), var("count"), loc)},
					{op(var("oldwords"), awst::UInt64BinaryOperator::Sub, var("count"))})});
				out.push_back(awst::makeIfElse(cmp(var("oldwords"), awst::NumericComparison::Gt, var("count")), std::move(clear), nullptr, loc));
				out.push_back(awst::makeReturnStatement(nullptr, loc));
			});
	}
};

/// The storage lane of an element: an address (or contract) element keeps the whole account under the ARC4
/// profile, where an address is 32 bytes. Decided by the element's type: a uint160 or bytes20 is 20 bytes everywhere.
uint64_t laneSize(TypeMapper& types, Type const* _element, SlotHandleAccess::ElemLayout const& layout)
{
	bool const address = typeAs<AddressType>(_element) || typeAs<ContractType>(_element);
	return address && types.profile().addressWidth() == AddressWidth::Account ? 32 : layout.size;
}

} // namespace

bool EvmSlotLowering::valueMayExceed(TypeMapper& _types, Type const* _t)
{
	if (!_t || _t->isValueType() || typeAs<MappingType>(_t)) return false;
	auto const* array = typeAs<ArrayType>(_t);
	if (array && (array->isByteArrayOrString() || array->isDynamicallySized())) return true;
	try
	{
		auto const size = computeEncodedElementSize(_types.mapSolTypeToARC4(_t));
		if (size.kind == EncodedSize::Kind::Packed) return false;
		return size.kind != EncodedSize::Kind::Fixed || size.bytes > avm::maxAvmBytesSize;
	}
	catch (SizeError const&) { return true; }
}

bool EvmSlotLowering::copyable(Type const* _to, Type const* _from)
{
	if (auto const* to = typeAs<StructType>(_to))
	{
		auto const* from = typeAs<StructType>(_from);
		return from && &to->structDefinition() == &from->structDefinition();
	}
	auto const* to = typeAs<ArrayType>(_to);
	auto const* from = typeAs<ArrayType>(_from);
	if (!to || !from) return false;
	if (to->isByteArrayOrString() || from->isByteArrayOrString())
		return to->isByteArrayOrString() && from->isByteArrayOrString() && to->isString() == from->isString();
	// One base type, wherever each side lives (a memory struct element is a storage one's source).
	auto located = [](Type const* _t) {
		auto const* reference = dynamic_cast<ReferenceType const*>(_t);
		return (reference ? TypeProvider::withLocation(reference, DataLocation::Storage, false) : _t)->identifier();
	};
	if (located(to->baseType()) != located(from->baseType())) return false;
	return to->isDynamicallySized() || (!from->isDynamicallySized() && from->length() <= to->length());
}

bool EvmSlotLowering::convertingValueArrays(Type const* _to, Type const* _from)
{
	auto const* to = typeAs<ArrayType>(_to);
	auto const* from = typeAs<ArrayType>(_from);
	if (!to || !from || to->isByteArrayOrString() || from->isByteArrayOrString()) return false;
	if (!to->baseType()->isValueType() || !from->baseType()->isValueType()
		|| to->baseType()->identifier() == from->baseType()->identifier())
		return false;
	return to->isDynamicallySized() || (!from->isDynamicallySized() && from->length() <= to->length());
}

/// solc panics (0x41) before copying 2**64 value elements, and its loop over as many elements of another type
/// finishes within no gas limit: the copy stops here, and every length a copy loop is built for fits a uint64.
static bool stopsTooLongCopy(ArrayType const* _to, ArrayType const* _from, awst::SourceLocation const& _loc,
	std::vector<std::shared_ptr<awst::Statement>>& _out)
{
	auto const max = solidity::u256(std::numeric_limits<uint64_t>::max());
	if ((_from->isDynamicallySized() || _from->length() <= max) && (_to->isDynamicallySized() || _to->length() <= max))
		return false;
	_out.push_back(awst::makeAssertStatement(awst::makeBoolConstant(false, _loc), _loc, "storage array copy too large"));
	return true;
}

bool EvmSlotLowering::copyFrom(Addr const& _to, CopySource _from, Type const* _toType, Type const* _fromType, Statements& _out)
{
	if (typeAs<MappingType>(_toType)) return true;
	// A value is read whole and written, and so is an object in memory that fits one AVM value. An aggregate in
	// storage is copied part by part in solc's order whatever its size: its words can be the destination's.
	if (_from.memory ? !valueMayExceed(m_ctx.typeMapper, _fromType) && !convertingValueArrays(_toType, _fromType)
		: _fromType->isValueType())
	{
		Addr to = _to;
		if (_from.memory)
		{
			auto value = materializeEvmMemoryValue(m_ctx.typeMapper, _fromType, m_ctx.typeMapper.map(_fromType),
				std::move(_from.offset), m_loc);
			return value && writeAny(to, _toType, std::move(value), _out);
		}
		auto value = m_ctx.lowerOperand([&] {
			auto read = readAny(_from.storage, _fromType);
			// An element of a converting copy: a value of another type.
			if (read && _toType->isValueType() && _toType->identifier() != _fromType->identifier())
				read = convertValue(_fromType, _toType, m_ctx.typeMapper.map(_toType), ConversionContext::Assignment,
					std::move(read), m_loc, &m_ctx.preEffects());
			return read;
		});
		awst::appendAll(_out, value.effects.pre);
		if (!value.value || !writeAny(to, _toType, std::move(value.value), _out)) return false;
		awst::appendAll(_out, value.effects.post);
		return true;
	}
	Emit const e{m_ctx.typeMapper, m_loc};
	// An outlined copy takes the destination, then the source slot or the memory offset.
	auto const call = [&](std::string const& _helper) {
		_out.push_back(_from.memory ? e.call(_helper, {_to.slot}, {std::move(_from.offset)})
			: e.call(_helper, {_to.slot, _from.storage.slot}));
		return true;
	};
	if (isBytesLike(_toType)) return call(_from.memory ? e.memoryBytesHelper() : e.bytesHelper());
	if (auto const* structure = typeAs<StructType>(_toType)) return call(structCopyHelper(structure, _from.memory));
	auto const* to = typeAs<ArrayType>(_toType);
	auto const* from = typeAs<ArrayType>(_fromType);
	if (!to || !from) return false;
	if (!to->baseType()->isValueType()) return call(elementsCopyHelper(to, from, _from.memory));
	return _from.memory ? copyValueArrayFromMemory(_to, std::move(_from.offset), to, from, _out)
		: call(valueArrayCopyHelper(to, from));
}

bool EvmSlotLowering::assignFrom(Addr const& _to, CopySource _from, Type const* _toType, Type const* _fromType, Statements& _out)
{
	// A source in memory shares no word with the destination.
	if (_from.memory || !SolcFacts::storageCopyChecksOverlap(_toType, _fromType))
		return copyFrom(_to, std::move(_from), _toType, _fromType, _out);
	Emit const e{m_ctx.typeMapper, m_loc};
	_out.push_back(e.call(guardedCopyHelper(_toType, _fromType), {_to.slot, _from.storage.slot}));
	return true;
}

/// The identifier of a type as a storage place has it: a pointer and a place of one type share a helper.
static std::string storedIdentifier(Type const* _type)
{
	return TypeProvider::withLocation(dynamic_cast<ReferenceType const*>(_type), DataLocation::Storage, false)->identifier();
}

std::string EvmSlotLowering::guardedCopyHelper(Type const* _toType, Type const* _fromType)
{
	Emit const e{m_ctx.typeMapper, m_loc};
	auto& arts = m_ctx.typeMapper.artifacts();
	return outlinedHelper(arts, "s2s:guarded:" + storedIdentifier(_toType) + ":" + storedIdentifier(_fromType),
		[&] { return "__puyasol_s2s_guarded_" + std::to_string(arts.bufferSubroutines.size()); }, e.copyParams(false),
		awst::WType::voidType(), false, m_loc, [&](awst::Block& body) {
			auto& out = body.body;
			// solc holds the two slots as words: a slot past the last one is the first again.
			e.pin("to_", e.word(e.handle("to_")), out);
			e.pin("from_", e.word(e.handle("from_")), out);
			out.push_back(e.leaveIfSame());
			auto const copy = [&](bool _throughMemory) {
				auto lowered = m_ctx.lowerOperand([&] {
					Statements statements;
					Addr to;
					to.slot = e.handle("to_");
					CopySource from;
					auto const* source = _fromType;
					if (_throughMemory)
					{
						source = TypeProvider::withLocation(dynamic_cast<ReferenceType const*>(_fromType), DataLocation::Memory, false);
						from = CopySource(MemoryAddress(StorageMemoryCopy::copy(m_ctx, m_scope, e.handle("from_"), _fromType, m_loc)));
					}
					else from.storage.slot = e.handle("from_");
					return copyFrom(to, std::move(from), _toType, source, statements) ? std::optional{std::move(statements)}
						: std::nullopt;
				});
				// a value that cannot be copied fails the compile: the helper must not return as if it had copied it
				if (!lowered.value) throw std::logic_error("storage copy of " + _toType->toString(true) + ": the value did not lower");
				auto block = e.block();
				awst::appendAll(block->body, lowered.effects.pre);
				awst::appendAll(block->body, *lowered.value);
				awst::appendAll(block->body, lowered.effects.post);
				return block;
			};
			// The destination holds the source: the copy would read words it has written. The source is copied to
			// memory first and stored from there, and the free memory pointer is put back, as solc puts it back.
			auto const pointer = [&] { return e.u64(CompilerUtils::freeMemoryPointer); };
			auto through = e.block({e.set(e.bytes("free"), EvmMemoryAccess::readMemWordDirect(m_ctx.typeMapper, pointer(), m_loc))});
			awst::appendAll(through->body, copy(true)->body);
			EvmMemoryAccess::writeMemWordDirect(m_ctx.typeMapper, pointer(), e.bytes("free"), m_loc, through->body);
			out.push_back(awst::makeIfElse(e.holds(holdsHelper(_toType, _fromType), e.handle("to_"), e.handle("from_")),
				std::move(through), copy(false), m_loc));
			out.push_back(awst::makeReturnStatement(nullptr, m_loc));
		});
}

std::string EvmSlotLowering::holdsHelper(Type const* _target, Type const* _source)
{
	Emit const e{m_ctx.typeMapper, m_loc};
	auto& arts = m_ctx.typeMapper.artifacts();
	auto const* structure = typeAs<StructType>(_target);
	auto const* array = typeAs<ArrayType>(_target);
	solAssert(_target->canContainValueOf(*_source), "a place that cannot hold the source is asked whether it does");
	solAssert(structure || (array && !array->isByteArrayOrString() && !array->baseType()->isValueType()),
		"only a struct or an array of aggregates can hold a value of a type with a cyclic definition");
	return outlinedHelper(arts, "s2s:holds:" + storedIdentifier(_target) + ":" + storedIdentifier(_source),
		[&] { return "__puyasol_s2s_holds_" + std::to_string(arts.bufferSubroutines.size()); }, e.copyParams(false),
		awst::WType::boolType(), false, m_loc, [&](awst::Block& body) {
			auto& out = body.body;
			auto const answer = [&](bool _value) { return awst::makeReturnStatement(awst::makeBoolConstant(_value, m_loc), m_loc); };
			auto const found = [&](Expr _condition, Statements& _to) {
				_to.push_back(awst::makeIfElse(std::move(_condition), e.block({answer(true)}), nullptr, m_loc));
			};
			if (structure)
			{
				// One of the struct's own slots, or a slot that a member which can hold the source holds.
				found(e.within(e.handle("from_"), e.handle("to_"), e.slots(structure->storageSize())), out);
				for (auto const& member: structure->members(nullptr))
				{
					if (!member.type->canContainValueOf(*_source)) continue;
					auto const offset = structure->storageOffsetsOfMember(member.name).first;
					found(e.holds(holdsHelper(member.type, _source), offset == 0 ? e.handle("to_")
						: e.word(SlotHandleAccess::advance(e.handle("to_"), e.slots(offset), m_loc)), e.handle("from_")), out);
				}
				out.push_back(answer(false));
				return;
			}
			// A static array of 2**64 elements or more: solc's walk over it ends within no gas limit unless it finds
			// the source early, and the copy that follows the check ends within none (stopsTooLongCopy).
			if (stopsTooLongCopy(array, array, m_loc, out))
			{
				out.push_back(answer(false));
				return;
			}
			// One of the slots of the array's elements, or a slot that an element holds.
			bool const dynamic = array->isDynamicallySized();
			auto const size = array->baseType()->storageSize();
			out.push_back(e.set(e.var("count"), dynamic ? e.length(e.handle("to_"), out)
				: e.u64(static_cast<uint64_t>(array->length()))));
			e.pin("at_", dynamic ? dynDataBase(e.handle("to_"), m_ctx.typeMapper.profile(), m_loc) : e.handle("to_"), out);
			// solc's mul(length, size) is a word.
			Expr span = awst::makeBigUIntBinOp(awst::makeUInt64ToBiguint(e.var("count"), m_loc),
				awst::BigUIntBinaryOperator::Mult, e.slots(size), m_loc);
			if (size > (solidity::u256(1) << 192)) span = e.word(std::move(span));
			found(e.within(e.handle("from_"), e.handle("at_"), std::move(span)), out);
			auto each = e.block();
			found(e.holds(holdsHelper(array->baseType(), _source), e.handle("at_"), e.handle("from_")), each->body);
			each->body.push_back(e.set(e.big("at_slot"), e.word(SlotHandleAccess::advance(e.handle("at_"), e.slots(size), m_loc))));
			out.push_back(e.set(e.var("i"), e.u64(0)));
			out.push_back(awst::makeCountedWhile(e.var("i"), e.var("count"), std::move(each), m_loc));
			out.push_back(answer(false));
		});
}

bool EvmSlotLowering::elementWritesLeaveBytes(Type const* _element, std::optional<solidity::u256> const& _count,
	std::optional<solidity::u256> const& _length)
{
	if (!_element->isValueType()) return false;
	auto const zero = [&] { return awst::makeZero(m_loc, awst::WType::biguintType()); };
	auto const leaf = elemAddr(zero(), zero(), _element);
	// One element to a word, written as the whole word.
	if (leaf.size == 32 && !leaf.byteOffset) return false;
	auto const layout = SlotHandleAccess::layoutFor(_element);
	return !(_count && _length && *_count == *_length && layout.perSlot * layout.size == 32
		&& *_length % layout.perSlot == 0);
}

void EvmSlotLowering::zeroWords(Expr _data, Expr _words, Statements& _out)
{
	Emit const e{m_ctx.typeMapper, m_loc};
	_out.push_back(e.call(e.clearHelper(), {std::move(_data)}, {std::move(_words)}));
}

std::string EvmSlotLowering::valueArrayCopyHelper(ArrayType const* _toType, ArrayType const* _fromType)
{
	Emit const e{m_ctx.typeMapper, m_loc};
	auto& arts = m_ctx.typeMapper.artifacts();
	return outlinedHelper(arts, "s2s:values:" + storedIdentifier(_toType) + ":" + storedIdentifier(_fromType),
		[&] { return "__puyasol_s2s_values_" + std::to_string(arts.bufferSubroutines.size()); }, e.copyParams(false),
		awst::WType::voidType(), false, m_loc, [&](awst::Block& body) {
			auto& out = body.body;
			out.push_back(e.leaveIfSame());
			if (stopsTooLongCopy(_toType, _fromType, m_loc, out))
			{
				out.push_back(awst::makeReturnStatement(nullptr, m_loc));
				return;
			}
			auto const* element = _toType->baseType();
			auto const* source = _fromType->baseType();
			auto const layout = SlotHandleAccess::layoutFor(element);
			uint64_t const per = layout.perSlot;
			// The new length, then solc's resize_array: the old length, the new one stored, the tail cleared.
			out.push_back(e.set(e.var("count"), _fromType->isDynamicallySized() ? e.length(e.handle("from_"), out)
				: e.u64(static_cast<uint64_t>(_fromType->length()))));
			if (_toType->isDynamicallySized())
			{
				out.push_back(e.set(e.var("old"), e.length(e.handle("to_"), out)));
				out.push_back(SlotHandleAccess::writeSlot(e.handle("to_"), awst::makeUInt64ToBiguint(e.var("count"), m_loc),
					m_loc));
				e.pin("td_", dynDataBase(e.handle("to_"), m_ctx.typeMapper.profile(), m_loc), out);
			}
			else
			{
				out.push_back(e.set(e.var("old"), e.u64(static_cast<uint64_t>(_toType->length()))));
				e.pin("td_", e.handle("to_"), out);
			}
			e.pin("fd_", _fromType->isDynamicallySized() ? dynDataBase(e.handle("from_"), m_ctx.typeMapper.profile(), m_loc)
				: e.handle("from_"), out);
			if (_toType->isDynamicallySized() || _fromType->isDynamicallySized() || _fromType->length() < _toType->length())
				e.clearTail(per, layout.size, out);
			// One element type (a function type of another mutability counts as one): whole words, masked.
			if (element->identifier() == source->identifier() || (typeAs<FunctionType>(element) && typeAs<FunctionType>(source)))
			{
				uint64_t const size = laneSize(m_ctx.typeMapper, element, layout);
				if (!_fromType->isDynamicallySized())
				{
					auto const count = static_cast<uint64_t>(_fromType->length());
					uint64_t const words = (count + per - 1) / per;
					out.push_back(e.call(e.wordsHelper(), {e.handle("td_"), e.handle("fd_")},
						{e.u64(words), e.u64(per * size), e.u64((count - (words - 1) * per) * size)}));
				}
				else
				{
					out.push_back(e.set(e.var("words"), e.words(e.var("count"), per)));
					auto last = e.op(e.op(e.var("count"), awst::UInt64BinaryOperator::Sub, e.op(e.op(e.var("words"),
						awst::UInt64BinaryOperator::Sub, e.u64(1)), awst::UInt64BinaryOperator::Mult, e.u64(per))),
						awst::UInt64BinaryOperator::Mult, e.u64(size));
					auto copy = e.block({e.call(e.wordsHelper(), {e.handle("td_"), e.handle("fd_")},
						{e.var("words"), e.u64(per * size), std::move(last)})});
					out.push_back(awst::makeIfElse(e.cmp(e.var("words"), awst::NumericComparison::Ne, e.u64(0)),
						std::move(copy), nullptr, m_loc));
				}
				out.push_back(awst::makeReturnStatement(nullptr, m_loc));
				return;
			}
			// Another element type: each element converts into the next lane of a word built from zero, written once
			// it is full or the elements end; a source word is read when the one before it is used up, before the
			// word that took its last element is written.
			auto const lane = elemAddr(e.handle("td_"), e.u64(0), element);
			uint64_t const sourcePer = SlotHandleAccess::layoutFor(source).perSlot;
			out.push_back(e.set(e.big("word"), SlotHandleAccess::readSlot(e.handle("fd_"), m_loc)));
			out.push_back(e.set(e.var("j"), e.u64(0)));
			auto const lanes = [&](Expr _count) {
				auto word = e.block({e.set(e.bytes("lanes"), awst::makeBytesConstant({}, m_loc)), e.set(e.var("k"), e.u64(0))});
				auto item = e.block();
				auto value = m_ctx.lowerOperand([&] {
					auto read = readValue(elemAddr(e.handle("fd_"), e.var("j"), source), e.big("word"));
					return convertValue(source, element, m_ctx.typeMapper.map(element), ConversionContext::Assignment,
						std::move(read), m_loc, &m_ctx.preEffects());
				});
				awst::appendAll(item->body, value.effects.pre);
				auto native = std::move(value.value);
				if (!native) return word; // already reported
				// As writeValue stores an element.
				if (native->wtype != lane.wtype && native->wtype != awst::WType::biguintType())
					native = TypeCoercion::coerceForAssignment(std::move(native), lane.wtype, m_loc);
				auto packed = lane.size == 32 && native->wtype == awst::WType::biguintType()
					? awst::makeWord32(std::move(native), m_loc)
					: SlotWordCodec::nativeToPackedBytes(std::move(native), lane.wtype, lane.size, m_loc);
				item->body.push_back(e.set(e.bytes("lanes"), awst::makeConcat(std::move(packed), e.bytes("lanes"), m_loc)));
				awst::appendAll(item->body, value.effects.post);
				auto next = e.block({e.step("fd_", e.u64(1)),
					e.set(e.big("word"), SlotHandleAccess::readSlot(e.handle("fd_"), m_loc))});
				if (sourcePer > 1)
				{
					item->body.push_back(e.set(e.var("j"), e.op(e.var("j"), awst::UInt64BinaryOperator::Add, e.u64(1))));
					next->body.push_back(e.set(e.var("j"), e.u64(0)));
					item->body.push_back(awst::makeIfElse(e.cmp(e.var("j"), awst::NumericComparison::Eq, e.u64(sourcePer)),
						std::move(next), nullptr, m_loc));
				}
				else awst::appendAll(item->body, next->body);
				word->body.push_back(awst::makeCountedWhile(e.var("k"), std::move(_count), std::move(item), m_loc));
				word->body.push_back(SlotHandleAccess::writeSlot(e.handle("td_"), awst::makeAsBiguint(awst::makeConcat(
					awst::makeBzero(e.op(e.u64(32), awst::UInt64BinaryOperator::Sub, awst::makeLen(e.bytes("lanes"), m_loc)), m_loc),
					e.bytes("lanes"), m_loc), m_loc), m_loc));
				word->body.push_back(e.step("td_", e.u64(1)));
				return word;
			};
			out.push_back(e.set(e.var("i"), e.u64(0)));
			out.push_back(awst::makeCountedWhile(e.var("i"), e.op(e.var("count"), awst::UInt64BinaryOperator::FloorDiv,
				e.u64(per)), lanes(e.u64(per)), m_loc));
			if (per > 1)
				out.push_back(awst::makeIfElse(e.cmp(e.op(e.var("count"), awst::UInt64BinaryOperator::Mod, e.u64(per)),
					awst::NumericComparison::Ne, e.u64(0)),
					lanes(e.op(e.var("count"), awst::UInt64BinaryOperator::Mod, e.u64(per))), nullptr, m_loc));
			out.push_back(awst::makeReturnStatement(nullptr, m_loc));
		});
}

std::string EvmSlotLowering::structCopyHelper(StructType const* _type, bool _memory)
{
	Emit const e{m_ctx.typeMapper, m_loc};
	auto& arts = m_ctx.typeMapper.artifacts();
	std::string const tag = _memory ? "m2s" : "s2s";
	auto const* memory = !_memory ? nullptr
		: dynamic_cast<StructType const*>(TypeProvider::withLocation(_type, DataLocation::Memory, false));
	return outlinedHelper(arts, tag + ":struct:" + _type->structDefinition().name() + ":" + std::to_string(_type->structDefinition().id()),
		[&] { return "__puyasol_" + tag + "_struct_" + std::to_string(arts.bufferSubroutines.size()); }, e.copyParams(_memory),
		awst::WType::voidType(), false, m_loc, [&](awst::Block& body) {
			if (!_memory) body.body.push_back(e.leaveIfSame());
			auto lowered = m_ctx.lowerOperand([&] {
				Statements out;
				for (auto const& member: _type->structDefinition().members())
				{
					if (!member || typeAs<MappingType>(member->type())) continue;
					auto to = memberAddr(e.handle("to_"), _type, member->name(), member->type());
					auto const* source = _memory ? memory->memberType(member->name()) : member->type();
					CopySource from;
					from.memory = _memory;
					if (_memory)
					{
						from.offset = e.op(e.var("mem"), awst::UInt64BinaryOperator::Add,
							e.u64(MemoryLayout::memberOffset(*memory, member->name())));
						// A reference member's word is its pointer.
						if (!source->isValueType()) from.offset = readEvmMemoryWord(m_ctx.typeMapper, std::move(from.offset), m_loc);
					}
					else from.storage = memberAddr(e.handle("from_"), _type, member->name(), member->type());
					if (!copyFrom(to, std::move(from), member->type(), source, out)) return std::optional<Statements>{};
				}
				return std::optional<Statements>{std::move(out)};
			});
			// a member that cannot be copied fails the compile: the helper must not return as if it had copied it
			if (!lowered.value)
				throw std::logic_error("storage copy of struct " + _type->structDefinition().name() + ": a member did not lower");
			awst::appendAll(body.body, lowered.effects.pre);
			awst::appendAll(body.body, *lowered.value);
			body.body.push_back(awst::makeReturnStatement(nullptr, m_loc));
		});
}

std::string EvmSlotLowering::elementsCopyHelper(ArrayType const* _toType, ArrayType const* _fromType, bool _memory)
{
	Emit const e{m_ctx.typeMapper, m_loc};
	auto& arts = m_ctx.typeMapper.artifacts();
	std::string const tag = _memory ? "m2s" : "s2s";
	return outlinedHelper(arts, tag + ":elements:" + _toType->identifier() + ":" + _fromType->identifier(),
		[&] { return "__puyasol_" + tag + "_elements_" + std::to_string(arts.bufferSubroutines.size()); }, e.copyParams(_memory),
		awst::WType::voidType(), false, m_loc, [&](awst::Block& body) {
			auto const* element = _toType->baseType();
			bool const dynamic = _fromType->isDynamicallySized();
			// From storage: nothing onto itself, then a length solc refuses stops the copy.
			if (!_memory)
			{
				body.body.push_back(e.leaveIfSame());
				if (stopsTooLongCopy(_toType, _fromType, m_loc, body.body))
				{
					body.body.push_back(awst::makeReturnStatement(nullptr, m_loc));
					return;
				}
			}
			auto lowered = m_ctx.lowerOperand([&] {
				Statements out;
				bool ok = true;
				// Length and data of both sides; the destination's old elements past the new length are cleared.
				// A dynamic memory array is its length word, then the elements.
				Expr count = !dynamic ? e.u64(static_cast<uint64_t>(_fromType->length()))
					: _memory ? readEvmMemoryWord(m_ctx.typeMapper, e.var("mem"), m_loc) : e.length(e.handle("from_"), out);
				out.push_back(e.set(e.var("count"), std::move(count)));
				if (_memory && dynamic)
					out.push_back(e.set(e.var("mem"), e.op(e.var("mem"), awst::UInt64BinaryOperator::Add, e.u64(32))));
				if (_toType->isDynamicallySized())
				{
					out.push_back(e.set(e.var("old"), e.length(e.handle("to_"), out)));
					out.push_back(SlotHandleAccess::writeSlot(e.handle("to_"), awst::makeUInt64ToBiguint(e.var("count"), m_loc), m_loc));
					e.pin("td_", dynDataBase(e.handle("to_"), m_ctx.typeMapper.profile(), m_loc), out);
				}
				else
				{
					out.push_back(e.set(e.var("old"), e.u64(static_cast<uint64_t>(_toType->length()))));
					e.pin("td_", e.handle("to_"), out);
				}
				if (!_memory)
					e.pin("fd_", dynamic ? dynDataBase(e.handle("from_"), m_ctx.typeMapper.profile(), m_loc) : e.handle("from_"), out);
				auto copy = e.block();
				auto index = [&] { return awst::makeUInt64ToBiguint(e.var("i"), m_loc); };
				CopySource from;
				from.memory = _memory;
				// Each memory element word is the element's pointer.
				if (_memory)
					from.offset = readEvmMemoryWord(m_ctx.typeMapper,
						e.op(e.var("mem"), awst::UInt64BinaryOperator::Add,
							e.op(e.var("i"), awst::UInt64BinaryOperator::Mult, e.u64(32))), m_loc);
				else from.storage = elemAddr(e.handle("fd_"), index(), _fromType->baseType());
				ok &= copyFrom(elemAddr(e.handle("td_"), index(), element), std::move(from), element, _fromType->baseType(), copy->body);
				auto clear = e.block();
				ok &= clearAggregate(elemAddr(e.handle("td_"), index(), element), element, clear->body, ClearMode::WholeWords);
				// solc's order (resize_array, then the copy loop): the elements past the new length are cleared before
				// any is copied, and the copy goes from the first element up. A source inside the destination, which
				// an array of a recursive struct or a pointer set in assembly allows, is read as that order leaves it.
				out.push_back(e.set(e.var("i"), e.var("count")));
				out.push_back(awst::makeCountedWhile(e.var("i"), e.var("old"), std::move(clear), m_loc));
				out.push_back(e.set(e.var("i"), e.u64(0)));
				out.push_back(awst::makeCountedWhile(e.var("i"), e.var("count"), std::move(copy), m_loc));
				return ok ? std::optional<Statements>{std::move(out)} : std::nullopt;
			});
			if (!lowered.value)
				throw std::logic_error("storage copy of " + _toType->toString(true) + ": an element did not lower");
			awst::appendAll(body.body, lowered.effects.pre);
			awst::appendAll(body.body, *lowered.value);
			body.body.push_back(awst::makeReturnStatement(nullptr, m_loc));
		});
}

bool EvmSlotLowering::copyValueArrayFromMemory(Addr const& _to, Expr _offset, ArrayType const* _toType,
	ArrayType const* _fromType, Statements& _out)
{
	Emit const e{m_ctx.typeMapper, m_loc};
	auto const layout = SlotHandleAccess::layoutFor(_toType->baseType());
	uint64_t const size = laneSize(m_ctx.typeMapper, _toType->baseType(), layout);
	uint64_t const per = layout.perSlot;
	auto memory = awst::makePinnedUnlessTrivial(_out, "__m2s_mem_", "EvmSlotCopy.mem", std::move(_offset), m_loc);
	// A dynamic memory array: its length word, then the elements.
	Expr count = _fromType->isDynamicallySized() ? readEvmMemoryWord(m_ctx.typeMapper, memory, m_loc)
		: e.u64(static_cast<uint64_t>(_fromType->length()));
	count = awst::makePinnedUnlessTrivial(_out, "__m2s_n_", "EvmSlotCopy.n", std::move(count), m_loc);
	Expr elements = _fromType->isDynamicallySized() ? e.op(memory, awst::UInt64BinaryOperator::Add, e.u64(32)) : memory;
	Expr data;
	Expr oldWords;
	if (_toType->isDynamicallySized())
	{
		auto old = awst::makePinned(_out, "__m2s_old_", "EvmSlotCopy.old", e.length(_to.slot, _out), m_loc);
		_out.push_back(SlotHandleAccess::writeSlot(_to.slot, awst::makeUInt64ToBiguint(count, m_loc), m_loc));
		data = dynDataBase(_to.slot, m_ctx.typeMapper.profile(), m_loc);
		oldWords = e.words(old, per);
	}
	else
	{
		data = _to.slot;
		if (_toType->length() > _fromType->length()) oldWords = e.u64(static_cast<uint64_t>(_toType->storageSize()));
	}
	std::string const prefix = awst::NameGen::local("__m2s_data_", "EvmSlotCopy.data");
	e.pin(prefix, std::move(data), _out);
	auto words = awst::makePinned(_out, "__m2s_words_", "EvmSlotCopy.words", e.words(count, per), m_loc);
	auto copy = e.block({size == 32 ? e.call(e.memoryWordsHelper(), {e.handle(prefix)}, {elements, count, e.u64(32)})
		: e.call(e.memoryLanesHelper(_toType->baseType(), size, per), {e.handle(prefix)}, {elements, count})});
	_out.push_back(awst::makeIfElse(e.cmp(words, awst::NumericComparison::Ne, e.u64(0)), std::move(copy), nullptr, m_loc));
	if (oldWords)
	{
		auto clear = e.block({e.call(e.clearHelper(), {SlotHandleAccess::advance(e.handle(prefix), words, m_loc)},
			{e.op(oldWords, awst::UInt64BinaryOperator::Sub, words)})});
		_out.push_back(awst::makeIfElse(e.cmp(oldWords, awst::NumericComparison::Gt, words), std::move(clear), nullptr, m_loc));
	}
	return true;
}

} // namespace puyasol::builder
