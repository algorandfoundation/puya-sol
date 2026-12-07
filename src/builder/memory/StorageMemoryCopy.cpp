/// @file StorageMemoryCopy.cpp
/// See StorageMemoryCopy.h. Storage words come a page (≤ 64 words, 2 KB) at a
/// time through `__storage_read_span`. Per array shape:
/// - full-word elements (uint256, int256, bytes32, ARC4 accounts) and long
///   bytes/string data: one arena range write per page
///   (`__puyasol_storage_copy_words_*`);
/// - packed scalars: each storage word expands to its memory words with one
///   range write (`__puyasol_storage_copy_packed_*`);
/// - structs of scalars: one allocation for every struct, images and pointer
///   words built from the page and written in ≤ 4 KB ranges;
/// - other elements (nested arrays, bytes, structs with references): a loop
///   copying each element and storing its pointer.
/// The caller reads the length (and folds a constant slot's data hash), so
/// its storage reads specialize by handle shape.

#include "builder/memory/StorageMemoryCopy.h"
#include "builder/memory/CopyEmit.h"
#include "builder/memory/EvmMemoryCodec.h"
#include "builder/abi/EvmValueCodec.h"
#include "builder/avm/BuildArtifacts.h"
#include "builder/solc/SourceAnalysis.h"
#include "builder/solc/SolcTypes.h"
#include "builder/storage/slot/EvmSlotLowering.h"
#include "builder/storage/slot/SlotHandleAccess.h"
#include "builder/memory/EvmMemoryAccess.h"
#include "builder/memory/MemoryLayout.h"
#include "builder/types/TargetProfile.h"
#include "builder/types/TypeCoercion.h"
#include "builder/types/TypeMapper.h"
#include "awst/NameGen.h"
#include "AvmLimits.h"

#include <libsolidity/ast/AST.h>
#include <libsolidity/ast/TypeProvider.h>

#include <map>
#include <optional>

namespace puyasol::builder
{

using namespace solidity::frontend;

bool storageCopyStreams(TypeMapper& types, Type const* source)
{
	if (!source || (!typeAs<ArrayType>(source) && !typeAs<StructType>(source))
		|| !source->dataStoredIn(DataLocation::Storage))
		return false;
	return EvmSlotLowering::valueMayExceed(types, source);
}

namespace
{

using Statements = std::vector<std::shared_ptr<awst::Statement>>;

constexpr uint64_t kWord = MemoryLayout::word;
constexpr uint64_t kPageWords = 64;

/// How one element moves: whole words, packed lanes expanded to words, or
/// element by element (references and other scalars).
struct Leaf
{
	enum class Kind { Words, Packed, Element } kind = Kind::Element;
	unsigned size = 32;
	/// Packed lanes: 0 zero-extends, 1 sign-extends, 2 left-aligns (bytesN),
	/// 3 is a bool (any nonzero byte reads as 1).
	unsigned extend = 0;
	/// An enum lane: values from `limit` up panic, as solc's storage read does.
	uint64_t limit = 0;
	std::string tag() const
	{
		return std::to_string(size) + "_" + std::to_string(extend) + (limit ? "_" + std::to_string(limit) : "");
	}
};

Leaf classify(TypeMapper& types, Type const* element)
{
	if (auto const* udvt = typeAs<UserDefinedValueType>(element)) element = &udvt->underlyingType();
	auto packed = [](unsigned size, unsigned extend) {
		return size == 32 && extend != 2 ? Leaf{Leaf::Kind::Words, 32, 0} : Leaf{Leaf::Kind::Packed, size, extend};
	};
	if (auto const* integer = typeAs<IntegerType>(element))
		return packed(integer->numBits() / 8, integer->isSigned() ? 1 : 0);
	if (typeAs<BoolType>(element))
		return Leaf{Leaf::Kind::Packed, 1, 3};
	if (auto const* enumeration = typeAs<EnumType>(element))
		return Leaf{Leaf::Kind::Packed, static_cast<unsigned>(enumeration->storageBytes()), 0, enumeration->numberOfMembers()};
	if (auto const* fixed = typeAs<FixedBytesType>(element))
		return fixed->numBytes() == 32 ? Leaf{Leaf::Kind::Words, 32, 0} : Leaf{Leaf::Kind::Packed, fixed->numBytes(), 2};
	// An address alone in its slot stores the whole account. ARC4 memory
	// keeps the account; EVM memory keeps its low 20 bytes.
	if (typeAs<AddressType>(element) || typeAs<ContractType>(element))
		return types.profile().addressWidth() == AddressWidth::Account ? Leaf{Leaf::Kind::Words, 32, 0}
			: Leaf{Leaf::Kind::Packed, 20, 0};
	return {};
}

/// A struct member read from its storage word: byte `at` of word `word`.
struct FlatMember
{
	uint64_t word = 0;
	unsigned at = 0;
	Leaf leaf;
	uint64_t memoryOffset = 0;
};

/// A struct of scalars only, each read from a lane of its storage words:
/// its memory image is built straight from the words. ARC4 accounts must own
/// their slot (a packed one keeps its high bytes in an auxiliary word). At
/// most a page of words, so an element straddles at most two pages.
std::optional<std::vector<FlatMember>> flatStruct(TypeMapper& types, StructType const& structure)
{
	if (structure.storageSize() > kPageWords) return std::nullopt;
	std::vector<FlatMember> members;
	std::map<solidity::u256, unsigned> perSlot;
	for (auto const& member: structure.members(nullptr))
	{
		auto const leaf = classify(types, member.type);
		if (leaf.kind == Leaf::Kind::Element) return std::nullopt;
		auto const [slot, offset] = structure.storageOffsetsOfMember(member.name);
		++perSlot[slot];
		members.push_back({static_cast<uint64_t>(slot), 32 - offset - leaf.size, leaf, MemoryLayout::memberOffset(structure, member.name)});
	}
	for (auto const& member: structure.members(nullptr))
		if (classify(types, member.type).size == 32 && perSlot[structure.storageOffsetsOfMember(member.name).first] > 1)
			return std::nullopt;
	return members;
}

struct Emitter: CopyEmit
{
	std::shared_ptr<awst::SubroutineCallExpression> callExpr(std::string const& id, awst::WType const* type,
		std::vector<std::shared_ptr<awst::Expression>> args) const
	{
		auto expression = awst::makeSubroutineCall(awst::SubroutineID{id}, type, loc, {});
		for (auto& arg: args)
		{
			expression->args.push_back({std::nullopt, std::move(arg)});
		}
		return expression;
	}
	std::shared_ptr<awst::Statement> call(std::string const& id, std::vector<std::shared_ptr<awst::Expression>> args) const
	{
		return awst::makeExpressionStatement(callExpr(id, awst::WType::voidType(), std::move(args)), loc);
	}
	/// A local holding a slot.
	std::shared_ptr<awst::VarExpression> handle(std::string const& name) const
	{
		return awst::makeVarExpression(name, awst::WType::biguintType(), loc);
	}

	auto slotParams() const { return SlotHandleAccess::handleParams("", loc); }
	/// The helper's source: the slot its cursor is at.
	std::vector<awst::SubroutineArgument> sourceArgs() const { return slotParams().first; }
	std::shared_ptr<awst::Expression> sourceVar() const { return slotParams().second; }
	/// The `run` words at the cursor (32·run bytes); absent words read as zero.
	std::shared_ptr<awst::Expression> readRun() const { return SlotHandleAccess::readSpan(sourceVar(), var("run"), loc); }
	/// `words` words `skip` words past the cursor, on one page.
	std::shared_ptr<awst::Expression> readAt(std::shared_ptr<awst::Expression> skip, std::shared_ptr<awst::Expression> words) const
	{
		return SlotHandleAccess::readSpan(SlotHandleAccess::advance(sourceVar(), std::move(skip), loc), std::move(words), loc);
	}

	/// `__puyasol_storage_copy_words_slot(slot, mem, n)`: n storage words to
	/// arena offset `mem`, one page per range write.
	std::string wordsHelper() const
	{
		auto args = sourceArgs();
		args.emplace_back("mem", awst::WType::uint64Type(), loc);
		args.emplace_back("n", awst::WType::uint64Type(), loc);
		return outlinedHelper(types.artifacts(), "storage-copy:words:slot",
			[] { return std::string("__puyasol_storage_copy_words_slot"); }, std::move(args),
			awst::WType::voidType(), false, loc, [&](awst::Block& body) {
				auto loop = awst::makeBlock(loc);
				bindRun("", var("n"), loop->body);
				EvmMemoryAccess::writeMemFixedDirect(types, var("mem"), readRun(), loc, loop->body);
				loop->body.push_back(step("", var("run")));
				loop->body.push_back(set(var("mem"),
					op(var("mem"), awst::UInt64BinaryOperator::Add,
						op(var("run"), awst::UInt64BinaryOperator::Mult, u64(kWord)))));
				loop->body.push_back(set(var("n"), op(var("n"), awst::UInt64BinaryOperator::Sub, var("run"))));
				body.body.push_back(awst::makeWhileLoop(cmp(var("n"), awst::NumericComparison::Ne, u64(0)), std::move(loop), loc));
				body.body.push_back(awst::makeReturnStatement(nullptr, loc));
			});
	}

	/// The memory word of a `size`-byte storage lane.
	std::shared_ptr<awst::Expression> laneWord(Leaf const& leaf, std::shared_ptr<awst::Expression> lane) const
	{
		int const pad = static_cast<int>(32 - leaf.size);
		if (leaf.extend == 3)
			return awst::makeConcat(awst::makeBzero(pad, loc), awst::makeConditional(
				cmp(awst::makeBtoi(std::move(lane), loc), awst::NumericComparison::Ne, u64(0)),
				awst::makeBytesConstant({1}, loc), awst::makeBytesConstant({0}, loc), awst::WType::bytesType(), loc), loc);
		if (leaf.limit)
		{
			auto once = awst::makeEvalOnce(std::move(lane), loc);
			auto checked = awst::makeCheckedMaybe(awst::makeTupleExpression(awst::withFlag(awst::WType::bytesType()), loc,
				{once, cmp(awst::makeBtoi(once, loc), awst::NumericComparison::Lt, u64(leaf.limit))}),
				awst::WType::bytesType(), TypeCoercion::enumOutOfRange, loc);
			checked->below = leaf.limit;
			lane = std::move(checked);
		}
		if (pad == 0) return lane;
		if (leaf.extend == 2) return awst::makeConcat(std::move(lane), awst::makeBzero(pad, loc), loc);
		if (leaf.extend == 0) return awst::makeConcat(awst::makeBzero(pad, loc), std::move(lane), loc);
		auto once = awst::makeEvalOnce(std::move(lane), loc);
		auto fill = awst::makeConditional(cmp(awst::makeGetbit(once, u64(0), loc), awst::NumericComparison::Ne, u64(0)),
			awst::makeBytesConstant(std::vector<uint8_t>(pad, 0xff), loc), awst::makeBytesConstant(std::vector<uint8_t>(pad, 0), loc),
			awst::WType::bytesType(), loc);
		return awst::makeConcat(std::move(fill), once, loc);
	}

	/// `__puyasol_storage_copy_packed_<size>_<extend>_<source>(source, mem, n)`:
	/// n packed elements (EVM lanes from the low end of each word) to n
	/// memory words; one range write per storage word.
	std::string packedHelper(Leaf const& leaf) const
	{
		std::string const name = leaf.tag() + "_slot";
		auto args = sourceArgs();
		args.emplace_back("mem", awst::WType::uint64Type(), loc);
		args.emplace_back("n", awst::WType::uint64Type(), loc);
		return outlinedHelper(types.artifacts(), "storage-copy:packed:" + name, [&] { return "__puyasol_storage_copy_packed_" + name; },
			std::move(args), awst::WType::voidType(), false, loc, [&](awst::Block& body) {
				uint64_t const per = 32 / leaf.size;
				auto loop = awst::makeBlock(loc);
				// Storage words still holding elements: ceil(n / per).
				bindRun("", op(op(var("n"), awst::UInt64BinaryOperator::Add, u64(per - 1)),
					awst::UInt64BinaryOperator::FloorDiv, u64(per)), loop->body);
				loop->body.push_back(set(bytes("span"), readRun()));
				loop->body.push_back(set(var("at"), u64(0)));
				auto word = awst::makeBlock(loc);
				word->body.push_back(set(bytes("word"), awst::makeExtract3(bytes("span"), var("at"), u64(kWord), loc)));
				word->body.push_back(set(bytes("buf"), awst::makeBytesConstant({}, loc)));
				// Lanes from the low end, each at byte top - size, while top
				// stays above the last lane taken from this word.
				word->body.push_back(set(var("lanes"), u64(per)));
				word->body.push_back(clamp("lanes", var("n")));
				word->body.push_back(set(var("n"), op(var("n"), awst::UInt64BinaryOperator::Sub, var("lanes"))));
				word->body.push_back(set(var("stop"),
					op(u64(32), awst::UInt64BinaryOperator::Sub,
						op(var("lanes"), awst::UInt64BinaryOperator::Mult, u64(leaf.size)))));
				word->body.push_back(set(var("top"), u64(32)));
				auto lane = awst::makeBlock(loc,
					{set(var("top"), op(var("top"), awst::UInt64BinaryOperator::Sub, u64(leaf.size)))});
				lane->body.push_back(set(bytes("buf"), awst::makeConcat(bytes("buf"),
					laneWord(leaf, awst::makeExtract3(bytes("word"), var("top"), u64(leaf.size), loc)), loc)));
				word->body.push_back(awst::makeWhileLoop(cmp(var("top"), awst::NumericComparison::Gt, var("stop")), std::move(lane), loc));
				EvmMemoryAccess::writeMemFixedDirect(types, var("mem"), bytes("buf"), loc, word->body);
				word->body.push_back(set(var("mem"),
					op(var("mem"), awst::UInt64BinaryOperator::Add, awst::makeLen(bytes("buf"), loc))));
				word->body.push_back(set(var("at"), op(var("at"), awst::UInt64BinaryOperator::Add, u64(kWord))));
				loop->body.push_back(awst::makeWhileLoop(cmp(var("at"), awst::NumericComparison::Lt,
					op(var("run"), awst::UInt64BinaryOperator::Mult, u64(kWord))), std::move(word), loc));
				loop->body.push_back(step("", var("run")));
				body.body.push_back(awst::makeWhileLoop(cmp(var("n"), awst::NumericComparison::Ne, u64(0)), std::move(loop), loc));
				body.body.push_back(awst::makeReturnStatement(nullptr, loc));
			});
	}

	/// `__puyasol_storage_copy_bytes(slot, header) -> mem`: the storage
	/// bytes/string at `slot` (slot word `header`) as a fresh memory object.
	std::string bytesHelper() const
	{
		return outlinedHelper(types.artifacts(), "storage-copy:bytes", [] { return std::string("__puyasol_storage_copy_bytes"); },
			[&] { auto a = sourceArgs(); a.emplace_back("header", awst::WType::bytesType(), loc); return a; }(),
			awst::WType::uint64Type(), false, loc,
			[&](awst::Block& body) {
				auto& out = body.body;
				out.push_back(set(var("last"), awst::makeBtoi(awst::makeExtract(bytes("header"), 31, 1, loc), loc)));
				auto shortForm = cmp(op(var("last"), awst::UInt64BinaryOperator::Mod, u64(2)),
					awst::NumericComparison::Eq, u64(0));
				// Short: ≤ 31 bytes in the slot word above the 2·len byte.
				auto inPlace = awst::makeBlock(loc,
					{set(var("len"), op(var("last"), awst::UInt64BinaryOperator::FloorDiv, u64(2)))});
				inPlace->body.push_back(awst::makeAssertStatement(cmp(var("len"), awst::NumericComparison::Lt, u64(32)), loc,
					"invalid storage byte array encoding"));
				awst::appendAll(inPlace->body, EvmMemoryAccess::emitBytesArenaAlloc(types, var("len"), "mem",
					awst::NameGen::next("StorageMemoryCopy.bytes"), loc));
				auto data = awst::makeBlock(loc);
				EvmMemoryAccess::writeMemFixedDirect(types, op(var("mem"), awst::UInt64BinaryOperator::Add, u64(kWord)),
					awst::makeConcat(awst::makeExtract(bytes("header"), 0, 31, loc), awst::makeBzero(1, loc), loc), loc, data->body);
				inPlace->body.push_back(awst::makeIfElse(cmp(var("len"), awst::NumericComparison::Ne, u64(0)), std::move(data), nullptr, loc));
				inPlace->body.push_back(awst::makeReturnStatement(var("mem"), loc));
				out.push_back(awst::makeIfElse(std::move(shortForm), std::move(inPlace), nullptr, loc));
				// Long: 2·len + 1 in the slot, data words at its hashed base.
				out.push_back(set(var("len"), IntCoercion::checkedIndexToUint64(out, awst::makeBigUIntBinOp(
					awst::makeAsBiguint(bytes("header"), loc), awst::BigUIntBinaryOperator::FloorDiv,
					awst::makeIntegerConstant("2", loc, awst::WType::biguintType()), loc), loc)));
				out.push_back(awst::makeAssertStatement(cmp(var("len"), awst::NumericComparison::Gte, u64(32)), loc,
					"invalid storage byte array encoding"));
				awst::appendAll(out, EvmMemoryAccess::emitBytesArenaAlloc(types, var("len"), "mem",
					awst::NameGen::next("StorageMemoryCopy.bytes"), loc));
				auto source = EvmSlotLowering::dynDataBase(sourceVar(), types.profile(), loc);
				out.push_back(call(wordsHelper(), {std::move(source),
					op(var("mem"), awst::UInt64BinaryOperator::Add, u64(kWord)),
					op(op(var("len"), awst::UInt64BinaryOperator::Add, u64(kWord - 1)),
						awst::UInt64BinaryOperator::FloorDiv, u64(kWord))}));
				out.push_back(awst::makeReturnStatement(var("mem"), loc));
			});
	}
};

/// n flat structs (S storage words each) from the helper's source cursor:
/// one allocation holds every struct (solc allocates them one after
/// another), storage is read a page at a time, struct images and pointer
/// words are written in ≤ 4 KB ranges.
void copyFlatStructs(Emitter const& e, StructType const& structure, std::vector<FlatMember> const& members,
	std::shared_ptr<awst::Expression> pointers, Statements& out)
{
	auto const& loc = e.loc;
	uint64_t const words = static_cast<uint64_t>(structure.storageSize());
	uint64_t const size = MemoryLayout::headSize(structure);
	awst::appendAll(out,
		EvmMemoryAccess::emitMemoryAlloc(e.types, e.op(e.var("n"), awst::UInt64BinaryOperator::Mult, e.u64(size)),
			"body", loc));
	out.push_back(e.set(e.var("pat"), std::move(pointers)));
	auto loop = awst::makeBlock(loc);
	// Whole structs left on this page, or the one struct crossing it.
	e.bindRun("", e.op(e.var("n"), awst::UInt64BinaryOperator::Mult, e.u64(words)), loop->body);
	loop->body.push_back(e.set(e.var("k"), e.op(e.var("run"), awst::UInt64BinaryOperator::FloorDiv, e.u64(words))));
	auto whole = awst::makeBlock(loc,
		{e.set(e.var("run"), e.op(e.var("k"), awst::UInt64BinaryOperator::Mult, e.u64(words))),
		e.set(e.bytes("span"), e.readRun())});
	// One struct straddles the page boundary: its two parts.
	auto straddle = awst::makeBlock(loc, {e.set(e.var("k"), e.u64(1))});
	straddle->body.push_back(e.set(e.bytes("span"), awst::makeConcat(e.readRun(),
		e.readAt(e.var("run"), e.op(e.u64(words), awst::UInt64BinaryOperator::Sub, e.var("run"))), loc)));
	straddle->body.push_back(e.set(e.var("run"), e.u64(words)));
	loop->body.push_back(awst::makeIfElse(e.cmp(e.var("k"), awst::NumericComparison::Eq, e.u64(0)), std::move(straddle),
		std::move(whole), loc));
	loop->body.push_back(e.set(e.var("at"), e.u64(0)));
	loop->body.push_back(e.set(e.var("bat"), e.var("body")));
	loop->body.push_back(e.set(e.bytes("buf"), awst::makeBytesConstant({}, loc)));
	loop->body.push_back(e.set(e.bytes("ptrs"), awst::makeBytesConstant({}, loc)));
	auto element = awst::makeBlock(loc);
	std::vector<std::shared_ptr<awst::Expression>> fields(size / kWord);
	for (auto const& member: members)
		fields.at(member.memoryOffset / kWord) = e.laneWord(member.leaf, awst::makeExtract3(e.bytes("span"),
			e.op(e.var("at"), awst::UInt64BinaryOperator::Add, e.u64(member.word * kWord + member.at)),
			e.u64(member.leaf.size), loc));
	std::shared_ptr<awst::Expression> image;
	for (auto& field: fields)
		image = image ? awst::makeConcat(std::move(image), std::move(field), loc) : std::move(field);
	// Flush before the image would take the buffer past one value.
	auto flush = awst::makeBlock(loc);
	EvmMemoryAccess::writeMemFixedDirect(e.types, e.var("bat"), e.bytes("buf"), loc, flush->body);
	flush->body.push_back(e.set(e.var("bat"), e.var("body")));
	flush->body.push_back(e.set(e.bytes("buf"), awst::makeBytesConstant({}, loc)));
	element->body.push_back(awst::makeIfElse(e.cmp(awst::makeLen(e.bytes("buf"), loc), awst::NumericComparison::Gt,
		e.u64(avm::maxAvmBytesSize - size)), std::move(flush), nullptr, loc));
	element->body.push_back(e.set(e.bytes("buf"), awst::makeConcat(e.bytes("buf"), std::move(image), loc)));
	element->body.push_back(e.set(e.bytes("ptrs"), awst::makeConcat(e.bytes("ptrs"), awst::makeUInt64Word(e.var("body"), loc), loc)));
	element->body.push_back(e.set(e.var("body"), e.op(e.var("body"), awst::UInt64BinaryOperator::Add, e.u64(size))));
	element->body.push_back(e.set(e.var("at"),
		e.op(e.var("at"), awst::UInt64BinaryOperator::Add, e.u64(words * kWord))));
	loop->body.push_back(awst::makeWhileLoop(e.cmp(e.var("at"), awst::NumericComparison::Lt, awst::makeLen(e.bytes("span"), loc)),
		std::move(element), loc));
	EvmMemoryAccess::writeMemFixedDirect(e.types, e.var("bat"), e.bytes("buf"), loc, loop->body);
	EvmMemoryAccess::writeMemFixedDirect(e.types, e.var("pat"), e.bytes("ptrs"), loc, loop->body);
	loop->body.push_back(e.set(e.var("pat"),
		e.op(e.var("pat"), awst::UInt64BinaryOperator::Add, awst::makeLen(e.bytes("ptrs"), loc))));
	loop->body.push_back(e.step("", e.var("run")));
	loop->body.push_back(e.set(e.var("n"), e.op(e.var("n"), awst::UInt64BinaryOperator::Sub, e.var("k"))));
	out.push_back(awst::makeWhileLoop(e.cmp(e.var("n"), awst::NumericComparison::Ne, e.u64(0)), std::move(loop), loc));
}

std::string arrayHelper(ContractContext& ctx, Context& scope, ArrayType const& array, awst::SourceLocation const& loc);
std::string structHelper(ContractContext& ctx, Context& scope, StructType const& structure, awst::SourceLocation const& loc);

/// Copy the storage object at `handle` of type `type` (bytes/string or an
/// array): reads its slot word or length here (so the read specializes by
/// handle shape) unless `head` carries that word already, then calls the
/// shape's helper. Returns the memory offset.
std::shared_ptr<awst::Expression> callCopy(ContractContext& ctx, Context& scope, std::shared_ptr<awst::Expression> handle,
	ArrayType const& type, Statements& out, awst::SourceLocation const& loc, std::shared_ptr<awst::Expression> head = nullptr)
{
	Emitter e{ctx.typeMapper, loc};
	auto helper = [&](std::string const& id, std::vector<std::shared_ptr<awst::Expression>> args) {
		return e.callExpr(id, awst::WType::uint64Type(), std::move(args));
	};
	if (!dynamic_cast<awst::IntegerConstant const*>(handle.get()) && !dynamic_cast<awst::VarExpression const*>(handle.get()))
		handle = awst::makePinned(out, "__storage_copy_slot_", "StorageMemoryCopy.slot", std::move(handle), loc);
	if (type.isByteArrayOrString())
		return helper(e.bytesHelper(), {handle, head ? std::move(head) : awst::makeWord32(SlotHandleAccess::readSlot(handle, loc), loc)});
	if (!type.isDynamicallySized()) return helper(arrayHelper(ctx, scope, type, loc), {std::move(handle)});
	auto length = IntCoercion::checkedIndexToUint64(out, head ? awst::makeAsBiguint(std::move(head), loc)
		: SlotHandleAccess::readSlot(handle, loc), loc);
	auto data = EvmSlotLowering::dynDataBase(handle, ctx.typeMapper.profile(), loc);
	return helper(arrayHelper(ctx, scope, type, loc), {std::move(data), std::move(length)});
}

/// The memory pointer or word of element `child` (an element address); `head`
/// is its storage word (a value member's, or a bytes/dynamic array's head)
/// when a span read it already.
std::shared_ptr<awst::Expression> copyElement(ContractContext& ctx, Context& scope, EvmSlotLowering::Addr child,
	Type const* element, Statements& out, awst::SourceLocation const& loc, std::shared_ptr<awst::Expression> head = nullptr)
{
	if (auto const* array = typeAs<ArrayType>(element))
		return callCopy(ctx, scope, child.slot, *array, out, loc, std::move(head));
	if (auto const* structure = typeAs<StructType>(element); structure && EvmSlotLowering::valueMayExceed(ctx.typeMapper, element))
		return Emitter{ctx.typeMapper, loc}.callExpr(structHelper(ctx, scope, *structure, loc), awst::WType::uint64Type(), {child.slot});
	child.solType = element;
	child.wtype = ctx.typeMapper.map(element);
	EvmSlotLowering low(ctx, scope, loc);
	auto value = ctx.lowerOperand([&] {
		return head && element->isValueType() ? low.readValue(child, awst::makeAsBiguint(head, loc))
			: low.readAny(child, element);
	});
	for (auto& statement: value.effects.pre) out.push_back(std::move(statement));
	for (auto& statement: value.effects.post) out.push_back(std::move(statement));
	if (!value.value) return nullptr;
	if (element->isValueType())
		return valueToEvmWord(ctx.typeMapper, element, std::move(value.value), loc, AddressWord::Account);
	return spillEvmMemoryValue(ctx.typeMapper, TypeProvider::withLocation(dynamic_cast<ReferenceType const*>(element),
		DataLocation::Memory, false), std::move(value.value),
		awst::NameGen::local("__storage_copy_element_", "StorageMemoryCopy.element"), loc, out,
		OneValue::storageCopy(ctx.typeMapper, element));
}

/// One array shape's helper: `(slot, n)` (dynamic; `slot` is the data slot)
/// or `(slot)` (static) -> mem. Allocates, writes the length, then copies the
/// elements by their leaf kind.
std::string arrayHelper(ContractContext& ctx, Context& scope, ArrayType const& array, awst::SourceLocation const& loc)
{
	auto& types = ctx.typeMapper;
	auto const* element = array.baseType();
	auto const leaf = classify(types, element);
	bool const dynamic = array.isDynamicallySized();
	std::string const extent = dynamic ? "dyn" : array.length().str();
	std::string const key = "storage-copy:slot:" + (leaf.kind == Leaf::Kind::Element
		? TypeProvider::withLocation(&array, DataLocation::Memory, false)->identifier()
		: std::string(leaf.kind == Leaf::Kind::Words ? "words" : "packed") + ":" + leaf.tag() + ":" + extent);
	auto& arts = types.artifacts();
	Emitter e{types, loc};
	auto args = e.sourceArgs();
	if (dynamic) args.emplace_back("n", awst::WType::uint64Type(), loc);
	return outlinedHelper(arts, key, [&] { return "__puyasol_storage_copy_" + std::to_string(arts.bufferSubroutines.size()); },
		std::move(args), awst::WType::uint64Type(), false, loc, [&](awst::Block& body) {
			auto& out = body.body;
			uint64_t const head = dynamic ? kWord : 0;
			if (!dynamic) out.push_back(e.set(e.var("n"), e.u64(static_cast<uint64_t>(array.length()))));
			awst::appendAll(out,
				EvmMemoryAccess::emitMemoryAlloc(types, e.op(e.u64(head), awst::UInt64BinaryOperator::Add,
					e.op(e.var("n"), awst::UInt64BinaryOperator::Mult, e.u64(kWord))), "mem", loc));
			if (dynamic) EvmMemoryAccess::writeMemWordDirect(types, e.var("mem"), awst::makeUInt64Word(e.var("n"), loc), loc, out);
			auto first = e.op(e.var("mem"), awst::UInt64BinaryOperator::Add, e.u64(head));
			auto const* structure = typeAs<StructType>(element);
			auto const flat = structure ? flatStruct(types, *structure) : std::nullopt;
			if (leaf.kind == Leaf::Kind::Words)
				out.push_back(e.call(e.wordsHelper(), {e.sourceVar(), first, e.var("n")}));
			else if (leaf.kind == Leaf::Kind::Packed)
				out.push_back(e.call(e.packedHelper(leaf), {e.sourceVar(), first, e.var("n")}));
			else if (flat)
				copyFlatStructs(e, *structure, *flat, first, out);
			else
			{
				auto data = e.sourceVar();
				out.push_back(e.set(e.var("i"), e.u64(0)));
				auto loop = awst::makeBlock(loc);
				EvmSlotLowering low(ctx, scope, loc);
				auto child = low.elemAddr(data, awst::makeUInt64ToBiguint(e.var("i"), e.loc), element);
				auto value = copyElement(ctx, scope, std::move(child), element, loop->body, loc);
				if (!value) value = e.u64(0); // already reported
				auto at = e.op(first, awst::UInt64BinaryOperator::Add,
					e.op(e.var("i"), awst::UInt64BinaryOperator::Mult, e.u64(kWord)));
				if (value->wtype == awst::WType::uint64Type()) writeEvmMemoryPointer(types, std::move(at), std::move(value), loc, loop->body);
				else EvmMemoryAccess::writeMemWordDirect(types, std::move(at), std::move(value), loc, loop->body);
				out.push_back(awst::makeCountedWhile(e.var("i"), e.var("n"), std::move(loop), loc));
			}
			out.push_back(awst::makeReturnStatement(e.var("mem"), loc));
		// A scalar shape is an allocation and one call: Puya may merge it
		// into its callers.
		}, leaf.kind == Leaf::Kind::Element);
}

/// `__puyasol_storage_copy_<k>(slot) -> mem`: the storage struct at `slot` as
/// a fresh memory struct, member by member: value words, and pointers to
/// copies of the reference members (mappings have no memory member). The
/// value words and the bytes and dynamic array heads come in span runs
/// (EvmSlotLowering::wordRuns), one storage read per run.
std::string structHelper(ContractContext& ctx, Context& scope, StructType const& structure, awst::SourceLocation const& loc)
{
	auto& types = ctx.typeMapper;
	auto& arts = types.artifacts();
	Emitter e{types, loc};
	std::string const key = "storage-copy:struct:" + TypeProvider::withLocation(&structure, DataLocation::Memory, false)->identifier();
	return outlinedHelper(arts, key, [&] { return "__puyasol_storage_copy_" + std::to_string(arts.bufferSubroutines.size()); },
		e.sourceArgs(), awst::WType::uint64Type(), false, loc, [&](awst::Block& body) {
			auto& out = body.body;
			awst::appendAll(out, EvmMemoryAccess::emitMemoryAlloc(types, e.u64(MemoryLayout::headSize(structure)), "mem", loc));
			EvmSlotLowering low(ctx, scope, loc);
			std::vector<EvmSlotLowering::WordRun> runs;
			for (auto const& run: EvmSlotLowering::wordRuns(&structure, true))
				if (run.spansRead()) runs.push_back(run);
			auto spanVar = [&](EvmSlotLowering::WordRun const& run) { return e.bytes("span_" + run.first.str()); };
			for (auto const& run: runs)
				out.push_back(e.set(spanVar(run), e.readAt(e.u64(static_cast<uint64_t>(run.first)), e.u64(run.count))));
			for (auto const& member: structure.structDefinition().members())
			{
				if (typeAs<MappingType>(member->type())) continue;
				auto child = low.memberAddr(e.sourceVar(), &structure, member->name(), member->type());
				// The member's head word from its run's span, when one holds it.
				std::shared_ptr<awst::Expression> head;
				auto const word = structure.storageOffsetsOfMember(member->name()).first;
				for (auto const& run: runs)
					if (run.holds(word))
						head = awst::makeExtract3(spanVar(run), e.u64(static_cast<uint64_t>(word - run.first) * kWord), e.u64(kWord), loc);
				auto value = copyElement(ctx, scope, std::move(child), member->type(), out, loc, std::move(head));
				if (!value) value = e.u64(0); // already reported
				auto at = e.op(e.var("mem"), awst::UInt64BinaryOperator::Add,
					e.u64(MemoryLayout::memberOffset(structure, member->name())));
				if (member->type()->isValueType()) EvmMemoryAccess::writeMemWordDirect(types, std::move(at), std::move(value), loc, out);
				else writeEvmMemoryPointer(types, std::move(at), std::move(value), loc, out);
			}
			out.push_back(awst::makeReturnStatement(e.var("mem"), loc));
		});
}

} // namespace

std::shared_ptr<awst::Expression> StorageMemoryCopy::copy(ContractContext& ctx, Context& scope,
	std::shared_ptr<awst::Expression> handle, Type const* source, awst::SourceLocation const& loc)
{
	EvmMemoryAccess::noteMemoryUse(ctx.typeMapper);
	auto call = typeAs<StructType>(source)
		? Emitter{ctx.typeMapper, loc}.callExpr(structHelper(ctx, scope, *typeAs<StructType>(source), loc),
			awst::WType::uint64Type(), {std::move(handle)})
		: callCopy(ctx, scope, std::move(handle), dynamic_cast<ArrayType const&>(*source), ctx.preEffects(), loc);
	return awst::makePinned(ctx.preEffects(), "__storage_copy_", "StorageMemoryCopy.copy", std::move(call), loc);
}

} // namespace puyasol::builder
