#pragma once

/// @file EvmSlotCodec.h
/// The runtime subroutines of the EVM-slot storage model, built as root
/// subroutines by ContractBuilder::buildEvmSlotStorageDispatch:
/// word access (__storage_read/__storage_write, the page and far helpers,
/// spans: EvmSlotCodec_Words.cpp), the bytes/string codec and element
/// operations (EvmSlotCodec_Bytes.cpp), and the dynamic-array codecs
/// (EvmSlotCodec_DynArray.cpp). Small expression factories stay inline here.
///
/// The storage format (docs: internals/storage-format.md). Slot `s` lives in
/// the box named by its 32-byte page slot `s & ~63`, at word index `s & 63`:
/// one rule for every slot, so assembly, library references and delegate
/// copies name the same box as typed code. A box below the declared limit
/// (`s < 2^16`, declared variables) is zero-filled from word 0 to its highest
/// written word and keeps its words. Any other box (a hashed object's page)
/// holds only its stored range of words, after a 1-byte start index when the
/// range does not begin at word 0 (the length's parity tells the two apart),
/// and gives back what zero writes leave empty.

#include "builder/solc/SourceAnalysis.h"
#include "builder/storage/slot/SlotHandleAccess.h"
#include "builder/storage/slot/runtime/StorageRoutines.h"
#include "builder/storage/StorageLayout.h"
#include "builder/types/TypeMapper.h"

#include <algorithm>
#include <functional>
#include <initializer_list>
#include <array>
#include <memory>
#include <optional>
#include <set>
#include <span>
#include <string>
#include <string_view>
#include <vector>

namespace puyasol::builder
{

/// The storage runtime: the members emit its root subroutines into `_out`.
/// Word methods share the `(__slot[, __value])` frame.
struct EvmSlotCodec
{
	awst::SourceLocation loc;
	TypeMapper& m_typeMapper;
	EvmSlotCodec(awst::SourceLocation _loc, TypeMapper& _types, bool _keyed = false)
		: loc(std::move(_loc)), m_typeMapper(_types), keyed(_keyed)
	{}
	/// The keyed bytes codec flavour (`__evm_bytes_*_k`): the header word's
	/// page key and byte position replace `__slot`, and `__base` is always
	/// given (StorageAccessSpecializer sends constant-slot callers here).
	bool keyed = false;

	/// The `__slot` parameter every word method takes: the EVM slot, a biguint.
	std::vector<awst::SubroutineArgument> slotParams() const { return {{"__slot", awst::WType::biguintType(), loc}}; }
	using Routines = std::vector<std::shared_ptr<awst::Subroutine>>;
	/// The root subroutine of `_routine`, with an empty body: of a bytes routine this codec's flavour, of a
	/// dynamic-array codec the instance for `_shape` (the generic codec without one).
	std::shared_ptr<awst::Subroutine> routine(StorageRoutine _routine, awst::WType const* returnType,
		std::vector<awst::SubroutineArgument> args, std::span<unsigned const> _shape = {}) const
	{
		auto const& info = storageRoutineInfo(_routine);
		bool const flavour = keyed && info.family == StorageRoutineFamily::Bytes;
		auto sub = awst::makeSubroutine(storageRoutineId(_routine, flavour, _shape),
			storageRoutineName(_routine, flavour, _shape), std::move(args), returnType, awst::makeBlock(loc),
			/*pure=*/false, loc);
		if (info.ownSubroutine) sub->inlineOpt = false;
		return sub;
	}
	/// A call of `_routine` in its plain form.
	std::shared_ptr<awst::SubroutineCallExpression> routineCall(StorageRoutine _routine, awst::WType const* _type,
		std::vector<awst::CallArg> _args) const
	{
		return awst::makeSubroutineCall(awst::SubroutineID{storageRoutineId(_routine)}, _type, loc, std::move(_args));
	}
	/// `box_<op>` on the program's storage (SlotHandleAccess::profileBoxOp); `args` follow.
	std::shared_ptr<awst::Expression> boxOp(
		std::string const& op, awst::WType const* type,
		std::vector<std::shared_ptr<awst::Expression>> args) const
	{
		return SlotHandleAccess::profileBoxOp(m_typeMapper, op, type, std::move(args), loc);
	}

	// uint64 arithmetic, comparisons and assignment at the frame location.
	std::shared_ptr<awst::Expression> add(std::shared_ptr<awst::Expression> a, std::shared_ptr<awst::Expression> b) const
	{ return awst::makeUInt64BinOp(std::move(a), awst::UInt64BinaryOperator::Add, std::move(b), loc); }
	std::shared_ptr<awst::Expression> minus(std::shared_ptr<awst::Expression> a, std::shared_ptr<awst::Expression> b) const
	{ return awst::makeUInt64BinOp(std::move(a), awst::UInt64BinaryOperator::Sub, std::move(b), loc); }
	std::shared_ptr<awst::Expression> mul(std::shared_ptr<awst::Expression> a, std::shared_ptr<awst::Expression> b) const
	{ return awst::makeUInt64BinOp(std::move(a), awst::UInt64BinaryOperator::Mult, std::move(b), loc); }
	std::shared_ptr<awst::Expression> div(std::shared_ptr<awst::Expression> a, std::shared_ptr<awst::Expression> b) const
	{ return awst::makeUInt64BinOp(std::move(a), awst::UInt64BinaryOperator::FloorDiv, std::move(b), loc); }
	std::shared_ptr<awst::Expression> mod(std::shared_ptr<awst::Expression> a, std::shared_ptr<awst::Expression> b) const
	{ return awst::makeUInt64BinOp(std::move(a), awst::UInt64BinaryOperator::Mod, std::move(b), loc); }
	std::shared_ptr<awst::Expression> lt(std::shared_ptr<awst::Expression> a, std::shared_ptr<awst::Expression> b) const
	{ return awst::makeNumericCompare(std::move(a), awst::NumericComparison::Lt, std::move(b), loc); }
	std::shared_ptr<awst::Expression> lte(std::shared_ptr<awst::Expression> a, std::shared_ptr<awst::Expression> b) const
	{ return awst::makeNumericCompare(std::move(a), awst::NumericComparison::Lte, std::move(b), loc); }
	std::shared_ptr<awst::Expression> gt(std::shared_ptr<awst::Expression> a, std::shared_ptr<awst::Expression> b) const
	{ return awst::makeNumericCompare(std::move(a), awst::NumericComparison::Gt, std::move(b), loc); }
	std::shared_ptr<awst::Expression> gte(std::shared_ptr<awst::Expression> a, std::shared_ptr<awst::Expression> b) const
	{ return awst::makeNumericCompare(std::move(a), awst::NumericComparison::Gte, std::move(b), loc); }
	std::shared_ptr<awst::Expression> eq(std::shared_ptr<awst::Expression> a, std::shared_ptr<awst::Expression> b) const
	{ return awst::makeNumericCompare(std::move(a), awst::NumericComparison::Eq, std::move(b), loc); }
	std::shared_ptr<awst::Expression> ne(std::shared_ptr<awst::Expression> a, std::shared_ptr<awst::Expression> b) const
	{ return awst::makeNumericCompare(std::move(a), awst::NumericComparison::Ne, std::move(b), loc); }
	std::shared_ptr<awst::Statement> assign(std::shared_ptr<awst::Expression> target, std::shared_ptr<awst::Expression> value) const
	{ return awst::makeAssignmentStatement(std::move(target), std::move(value), loc); }
	auto slotVar() const { return awst::makeVarExpression("__slot", awst::WType::biguintType(), loc); }
	auto valueVar() const { return awst::makeVarExpression("__value", awst::WType::biguintType(), loc); }

	/// box_len(key) as WTuple(uint64, bool); item 0 is the length, 1 exists.
	std::shared_ptr<awst::Expression> boxLen(std::shared_ptr<awst::Expression> _key) const
	{
		return boxOp("box_len", awst::withFlag(awst::WType::uint64Type()), {std::move(_key)});
	}

	// ── Declared pages: zero-filled from word 0 (box `_key`, word at byte `_at`) ──
	/// A page box `_key` holds the word at byte `_at`. An absent box or a word
	/// past its end reads as 0.
	void growingPageRead(awst::Block& _blk, std::string const& _key, std::string const& _at) const;
	/// Create or grow the page to cover the word (`_span`: the words in
	/// __buf), then patch it. Never box_create an existing page: its size may
	/// differ from this caller's view. Zeros past the end allocate nothing;
	/// the page keeps its words.
	void growingPageWrite(awst::Block& _blk, std::string const& _key, std::string const& _at, bool _span = false) const;

	// ── Far helpers: any slot word, by the one rule ──
	/// __w = the slot's 32 bytes (its value mod 2^256, without a b%).
	std::shared_ptr<awst::Statement> bindSlotWord() const;
	/// __w lies below the declared limit: its box is zero-filled from word 0 and keeps its words.
	std::shared_ptr<awst::Expression> declaredWord() const;
	/// From __w: __k (its page box: the slot with the low 6 bits cleared), __o
	/// (the word's index there) and __v (the box, empty when absent), then
	/// __L = len(__v).
	void bindFarPage(awst::Block& _blk) const;
	/// __far_read(w) -> word, __far_write(w, buf) and __far_read_span(w, n) -> bytes:
	/// slot word `w` (32 bytes) and the words from it within its page (`buf` or
	/// `n` words, never past the page); __far_at(b, k) -> slot b + k.
	void emitFarMethods(Routines& _out) const;

	// ── __storage_read(slot: biguint) -> biguint / __storage_write(slot: biguint, value: biguint) -> void ──
	void emitStorageWord(Routines& _out, bool _write) const;

	// ── Word access with a compile-time location (StorageAccessSpecializer) ──
	// __page_read(key, at) / __page_write(key, at, value): a declared page's
	// box and the word's byte offset are known, so nothing is derived at
	// runtime; __page_read_span / __page_write_span: a span of its words.
	void emitPageMethods(Routines& _out) const;

	// ── EVM bytes/string storage codec ──────────────────────────────────────
	// Solidity storage format: short (len<32) = data left-aligned ++ 2*len in
	// the low byte, all in the slot word; long = word 2*len+1 at the slot,
	// data in 32-byte chunks at keccak256(slot32)+i.
	std::shared_ptr<awst::VarExpression> u64Var(std::string const& n) const
	{
		return awst::makeVarExpression(n, awst::WType::uint64Type(), loc);
	}
	std::shared_ptr<awst::VarExpression> bytesVar(std::string const& n) const
	{
		return awst::makeVarExpression(n, awst::WType::bytesType(), loc);
	}
	std::shared_ptr<awst::VarExpression> biguintVar(std::string const& n) const
	{
		return awst::makeVarExpression(n, awst::WType::biguintType(), loc);
	}
	std::shared_ptr<awst::IntegerConstant> u64c(uint64_t v) const { return awst::makeIntegerConstant(v, loc); }

	/// Data word `_idx` (uint64 var) of the keccak region: __chunk + idx.
	auto chunkAt(std::string const& _idx) const
	{
		return SlotHandleAccess::advance(biguintVar("__chunk"), u64Var(_idx), loc);
	}
	/// `_v = _v + 1`
	auto inc(std::string const& _v) const
	{
		return assign(u64Var(_v), add(u64Var(_v), u64c(1)));
	}

	// ── __evm_bytes_read(slot, base) -> bytes ──
	// ── __evm_bytes_write(slot, base, val) -> void ──
	// One short/long layout feeds both directions: the slot word's low-byte
	// parity picks the form, the long length is (word-1)/2, chunk i lives at
	// hash(slot32)+i (keccak256, or sha256 under --storage-hash sha256).
	// `base` is that hash (32 bytes) when the caller folded it, else empty
	// and derived here. A write loads the OLD word first
	// (stale-chunk cleanup needs the previous length) and zeroes the long
	// chunks beyond the new count, as the EVM does on shrink.
	// The keyed flavour (`_k`) takes `(key, at, base)`: the header word's
	// page key and byte position (no slot dispatch), base always folded.

	/// `__base` = keccak256(slot32) unless the caller passed it (32 bytes).
	void bindBytesBase(awst::Block& _blk) const;
	/// The header word, and its typed write: `__slot`'s word, or the keyed
	/// flavour's page word at (__key, __at).
	std::shared_ptr<awst::Expression> bytesHeaderWord() const;
	std::shared_ptr<awst::Statement> writeBytesHeader(std::shared_ptr<awst::Expression> _word) const;
	/// The slot of data word `_index` (uint64): base + index.
	std::shared_ptr<awst::Expression> bytesDataWord(std::shared_ptr<awst::Expression> _index) const;
	/// The slot of data word 0: `__base` as a slot.
	std::shared_ptr<awst::Expression> bytesDataBase() const
	{
		return awst::makeAsBiguint(bytesVar(kBytesBaseParam), loc);
	}
	/// Binds the padded slot word `_word`, __last and the length __storedLen (a full word, as solc keeps it),
	/// and asserts solc's encoding rule.
	void bindBytesHeaderWide(awst::Block& _blk, char const* _word) const;
	/// bindBytesHeaderWide, then the length as a checked uint64: for a whole value, which is one AVM value.
	std::shared_ptr<awst::Expression> bindBytesHeader(awst::Block& _blk, char const* _word) const;
	/// Even low byte: the short form.
	std::shared_ptr<awst::Expression> bytesShort() const
	{
		return eq(mod(u64Var("__last"), u64c(2)), u64c(0));
	}
	std::shared_ptr<awst::Expression> bytesShortLen() const
	{
		return div(u64Var("__last"), u64c(2));
	}
	/// The long-form header word: 2*len + 1.
	std::shared_ptr<awst::Expression> bytesLongHeader(std::shared_ptr<awst::Expression> _len) const;
	/// The short-form header word: `_data` (≤31 bytes, zero-extended) ++ byte(2*len).
	std::shared_ptr<awst::Expression> bytesShortHeader(std::shared_ptr<awst::Expression> _data,
		std::shared_ptr<awst::Expression> _len) const;
	std::vector<awst::SubroutineArgument> bytesArgs(std::initializer_list<awst::SubroutineArgument> _extra) const;

	void emitBytesCodec(Routines& _out, bool _write) const;

	// ── Element operations on a storage bytes/string, O(1) in its length ──
	// __evm_bytes_length(slot) -> biguint
	// __evm_bytes_get(slot, base, i) -> bytes   (one byte; i a biguint)
	// __evm_bytes_set(slot, base, i, b)
	// __evm_bytes_push(slot, base, b)
	// __evm_bytes_push_empty(slot, base) -> biguint   (`push()`: no byte written; the old length)
	// __evm_bytes_pop(slot, base)
	// Each touches the slot word and at most one data word, as solc's pipelines
	// do: a byte is replaced in its word and bytes past the length are not
	// taken to be zero (assembly can write them); crossing 31/32 moves the data
	// between the slot word and data word 0. The length and an index are full words, as in solc: an
	// operation works at whatever length assembly wrote to the slot (a push
	// under solc's IR pipeline up to 2^64 - 1, its Panic 0x41). A position
	// below 2^64 is located with uint64 arithmetic.
	void emitBytesElementMethods(Routines& _out) const;

	// ── Contiguous words (whole-struct codecs) ──
	// __storage_read_span(slot, n) -> bytes (n words) / __storage_write_span(slot, buf):
	// a page per iteration.
	void emitSpanMethods(Routines& _out) const;

	// ── __evm_dynarr_read(slot) -> bytes ──
	// ── __evm_dynarr_write(slot, val: bytes) -> void ──
	// One lane layout feeds both directions of a dynamic array of 32-byte-
	// encoded elements in its ARC4 form [u16 count][elems]: count word at the
	// slot, elements at keccak256(slot32)+i. Callers cap/validate element
	// width. A write CLEARS the old tail when the array shrinks — EVM
	// assignment semantics, and a later push must see zeroed slots.
	//
	// __size = storage bytes per element, __aw = ARC4 bytes per element
	// (differs for address: 20 stored, 32 encoded), __per = elements per
	// slot (EVM packs from the LOW end of the word). __mul = lanes per
	// ELEMENT (fixed-array / uniform-struct elements are lane concatenations
	// in both slot and ARC4 layouts); the loop runs over LANES while the
	// count word/prefix stays in elements. __bp marks fixed bool[N] elements:
	// EVM stores byte lanes, ARC4 stores MSB-first bits in an __aw-byte
	// region reset for each outer element.
	/// The codec instance for one element shape (size, arc4 width, per slot, lanes, bit-packed), its
	/// metrics baked as constants; without a shape, the generic codec taking them as arguments.
	using DynArrayShape = std::array<unsigned, 5>;
	void emitDynamicArrayCodec(Routines& _out, bool _write, std::optional<DynArrayShape> const& _shape) const;

	// ── __evm_words_store_<k>(slot, val: bytes) -> void ──
	// A dynamic array whose elements are `_wordsPerElement` whole storage words each, written from its ARC4
	// form [u16 count][elems]: the elements' bytes are the storage words in order, so they go to storage as
	// spans (a page per write) with no loop over the elements. The old tail is cleared the same way.
	void emitWordArrayStore(Routines& _out, unsigned _wordsPerElement) const;
	static std::string wordArrayStoreId(unsigned _wordsPerElement);
	// ── __evm_words_load_<k>(slot) -> bytes ──
	// The same array read into its ARC4 form: the count, then its storage words as one span read. An array
	// that does not fit one AVM value fails, as in the codec.
	void emitWordArrayLoad(Routines& _out, unsigned _wordsPerElement) const;
	static std::string wordArrayLoadId(unsigned _wordsPerElement);
	/// The id of the codec's instance for `_shape`, of the generic codec without one.
	static std::string dynArrayCodecId(bool _write, std::optional<DynArrayShape> const& _shape);
	/// Program-level choice: one element shape keeps its instance; more rewrite their calls to the generic
	/// codec (k instances cost more than one parametric body). The unused form leaves the roots. `_shapes`: the
	/// element shapes the program's calls were made for (BuildArtifacts::dynArrayCodecShapes).
	static void selectDynArrayCodec(std::vector<std::shared_ptr<awst::RootNode>>& _roots,
		std::set<DynArrayShape> const& _shapes);

};

} // namespace puyasol::builder
