#pragma once

/// @file EvmSlotLowering.h
/// Slot storage lowering: every storage access rooted at a state
/// variable resolves to a WORD ADDRESS in the flat EVM slot space — a biguint
/// slot plus an intra-slot (byteOffset, size) window — and reads/writes go
/// through the program's page-box helpers (__storage_read/__storage_write and
/// the __page_*/__far_* entries; a box holds the 64 words of one page). Slot
/// derivation follows Solidity exactly:
/// declared vars at StorageLayout positions, mapping entries at
/// keccak256(key32 ++ slot32), dynamic-array data at keccak256(slot32).
/// Because assembly sload/sstore hits the same subroutines, slot arithmetic
/// in Yul (OZ StorageSlot / Checkpoints idioms) addresses the same state.

#include "awst/Node.h"
#include "builder/context/ContractContext.h"
#include "builder/context/MemoryAddress.h"
#include "builder/types/ConversionPlan.h"

#include <libsolidity/ast/ASTForward.h>
#include "builder/solc/SolcFwd.h"
#include <libsolutil/Numeric.h>

#include <functional>
#include <map>
#include <optional>
#include <vector>

namespace puyasol::builder
{
struct TargetProfile;

class EvmSlotLowering
{
public:
	EvmSlotLowering(
		ContractContext& _ctx,
		Context& _scope,
		awst::SourceLocation const& _loc)
		: m_ctx(_ctx), m_scope(_scope), m_loc(_loc)
	{}

	/// Cheap AST-shape test (no expression built): does `_e` peel through
	/// index/member layers to storage in slot space: a persistent state
	/// variable, a storage reference local/parameter, or a storage-typed root
	/// (a call returning `T storage`, a conversion, a ternary of refs)?
	/// Constants, immutables and transient vars are excluded.
	static bool isStorageStateRef(solidity::frontend::Expression const& _e);

	/// A leaf word address: `slot` (a storage handle) with an intra-slot byte window.
	/// `byteOffset` null means 0. `size`==32 with zero offset is the aligned
	/// full-word fast path.
	struct Addr
	{
		std::shared_ptr<awst::Expression> slot;
		std::shared_ptr<awst::Expression> byteOffset;
		unsigned size = 32;
		solidity::frontend::Type const* solType = nullptr;
		awst::WType const* wtype = nullptr;
	};

	/// Resolve a storage expression to its word address. Bounds asserts are
	/// queued to ctx.preEffects(). On unsupported shapes: loud error +
	/// nullopt (never a guessed place).
	std::optional<Addr> resolve(solidity::frontend::Expression const& _e);

	/// resolve(), with the slot held in a local: what the path runs (index checks, calls in keys) runs here,
	/// before anything that is evaluated later, and not where the slot is read.
	std::optional<Addr> resolveHeld(solidity::frontend::Expression const& _e);

	/// The slot `_e` names, held in a local when `_hold`; nullptr when it does not resolve (reported).
	std::shared_ptr<awst::Expression> slotOf(solidity::frontend::Expression const& _e, bool _hold);

	/// Hold `_base`, the resolved base of an index access, before its index is lowered: solc evaluates the
	/// base path (keys, indices) first. A constant slot needs no local.
	void pinBeforeIndex(Addr& _base);

	/// Word address of a state variable itself (ctor initializers, getters).
	std::optional<Addr> addrForStateVar(
		solidity::frontend::VariableDeclaration const& _vd);

	/// One mapping-key or array-index level below `_base`, a `_container`-typed
	/// place: the entry slot, or the element address after solc's bounds check.
	/// Pins and asserts are queued to ctx.preEffects(). `_dataBase` and
	/// `_length` are a dynamic array's data-region base and length already
	/// computed (loop hoists).
	std::optional<Addr> indexAddr(
		Addr _base,
		std::shared_ptr<awst::Expression> _index,
		solidity::frontend::Type const* _container,
		std::shared_ptr<awst::Expression> _dataBase = nullptr,
		std::shared_ptr<awst::Expression> _length = nullptr);

	/// Word address of element `_idx` (biguint) in an array whose DATA region
	/// starts at `_dataBase` (no bounds check — callers own that).
	Addr elemAddr(
		std::shared_ptr<awst::Expression> _dataBase,
		std::shared_ptr<awst::Expression> _idx,
		solidity::frontend::Type const* _elemType);

	/// Address of a struct member relative to `_base`. An account owning its
	/// whole slot uses 32 bytes; packed accounts use the declared 20-byte window
	/// plus auxiliary bytes. Direct and aggregate accesses share this policy.
	Addr memberAddr(
		std::shared_ptr<awst::Expression> _base,
		solidity::frontend::StructType const* _structType,
		std::string const& _memberName,
		solidity::frontend::Type const* _memberType);

	/// Is this a storage `bytes`/`string` leaf (EVM short/long encoded)?
	static bool isBytesLike(solidity::frontend::Type const* _t);

	/// Element operations on a storage bytes/string that touch the slot word
	/// and at most one data word. The length (a biguint) and `_index` (uint64
	/// or biguint) are full words, as solc keeps them; get/set assert the index
	/// below the length (Panic 0x32), pop asserts a non-empty value.
	std::shared_ptr<awst::Expression> bytesLength(Addr const& _a);
	/// An index as the element helpers take it: a biguint.
	static std::shared_ptr<awst::Expression> bytesIndex(std::shared_ptr<awst::Expression> _index,
		awst::SourceLocation const& _loc);
	std::shared_ptr<awst::Expression> bytesElement(Addr const& _a, std::shared_ptr<awst::Expression> _index);
	void writeBytesElement(Addr const& _a, std::shared_ptr<awst::Expression> _index,
		std::shared_ptr<awst::Expression> _byte, std::vector<std::shared_ptr<awst::Statement>>& _out);
	void pushBytesElement(Addr const& _a, std::shared_ptr<awst::Expression> _byte,
		std::vector<std::shared_ptr<awst::Statement>>& _out);
	/// `push()` without a value: the length grows and no byte is written. The call returns the old length.
	std::shared_ptr<awst::Expression> pushEmptyBytesElement(Addr const& _a);
	void popBytesElement(Addr const& _a, std::vector<std::shared_ptr<awst::Statement>>& _out);

	/// Write a value of ANY declared type to a slot address: scalars via the
	/// word codec, bytes/string via the short/long subroutines, arrays and
	/// structs via their element writers. One dispatch shared by every
	/// storage-write site (scalar assignment, tuple components, state
	/// initializers) so a new shape never lands in only one of them.
	bool writeAny(
		Addr& _a,
		solidity::frontend::Type const* _t,
		std::shared_ptr<awst::Expression> _value,
		std::vector<std::shared_ptr<awst::Statement>>& _out);

	/// Read a value of any materialisable declared type from a slot address.
	/// This is the read-side twin of writeAny and is the recursion point used by
	/// aggregate containers; mappings deliberately have no value materialisation.
	std::shared_ptr<awst::Expression> readAny(
		Addr const& _a, solidity::frontend::Type const* _t);
	/// Leaf read: storage word → native value (Addr::wtype); `_word` when it was read already.
	std::shared_ptr<awst::Expression> readValue(Addr const& _a,
		std::shared_ptr<awst::Expression> _word = nullptr);

	/// A run of a struct's words that one span moves: `first` is the word's
	/// offset in the struct, `count` the words, `members` the leaves in them.
	struct WordRun
	{
		solidity::u256 first;
		uint64_t count = 1;
		unsigned members = 1;
		/// The words a whole-word value member owns alone: a run of only those
		/// is written without reading it first.
		uint64_t whole = 0;
		/// Measured on the page format: a span read pays from two words; a span
		/// write from two when rebuilt from whole-word members, from four when it
		/// must read the words first (gaps, packed or partial members), and
		/// whenever members share a word (one read-modify-write for all).
		static constexpr uint64_t kReadWords = 2, kWriteWords = 2, kRewriteWords = 4;
		bool rebuilt() const { return whole == count; }
		bool spansRead() const { return count >= kReadWords; }
		bool spansWrite() const { return members > count || count >= (rebuilt() ? kWriteWords : kRewriteWords); }
		bool holds(solidity::u256 const& _word) const { return _word >= first && _word < first + count; }
	};
	/// The words of the struct's value members (and, with `_withHeads`, the
	/// head words of its bytes, string and dynamic array members) grouped into
	/// runs: consecutive leaf words at most one word apart, each run on at
	/// most a page of words.
	static std::vector<WordRun> wordRuns(solidity::frontend::StructType const* _st, bool _withHeads);

	/// May a value of `_t` exceed one AVM value (4,096 bytes)? bytes, strings
	/// and dynamic arrays may; a static array or struct does when its ARC4
	/// encoding is dynamic or larger (or its size has no u64 form).
	static bool valueMayExceed(TypeMapper& _types, solidity::frontend::Type const* _t);

	/// Can copyFrom copy `_from` to `_to`: one struct definition, bytes to
	/// bytes, or arrays of one base type, a dynamic one or a static one at
	/// least as long?
	static bool copyable(solidity::frontend::Type const* _to, solidity::frontend::Type const* _from);
	/// Static or dynamic arrays of values whose element types differ (`uint16[N] = uint8[N]`): each element
	/// converts as it is copied.
	static bool convertingValueArrays(solidity::frontend::Type const* _to, solidity::frontend::Type const* _from);

	/// What a copy to storage reads: the storage place `storage`, or (`memory`) the memory object at byte
	/// `offset` (uint64). A caller names one of the two by its address.
	struct CopySource
	{
		CopySource() = default;
		explicit CopySource(Addr _storage): storage(std::move(_storage)) {}
		explicit CopySource(MemoryAddress _memory): memory(true), offset(std::move(_memory.offset)) {}
		bool memory = false;
		Addr storage;
		std::shared_ptr<awst::Expression> offset;
	};
	/// Copy the value `_from` names, of type `_fromType`, to `_to` as solc does: member by member, element by
	/// element, mappings skipped, the destination's old tail cleared. From storage, an aggregate of any size is
	/// copied in solc's order through one outlined copy, which does nothing onto itself: its words may be the
	/// destination's. From memory, what fits one AVM value takes writeAny; the rest moves a storage page run at
	/// a time, narrow elements packed into their storage words. Without solc's overlap check (assignFrom): the
	/// copies inside a copy, and a value pushed under the via-IR pipeline.
	bool copyFrom(Addr const& _to, CopySource _from, solidity::frontend::Type const* _toType,
		solidity::frontend::Type const* _fromType, std::vector<std::shared_ptr<awst::Statement>>& _out);
	/// copyFrom as solc stores an assigned value: an assignment, a component of a tuple assignment, a state
	/// variable's initializer and, under the legacy pipeline, a pushed value. Between two storage places of a
	/// type with a cyclic definition (SolcFacts::storageCopyChecksOverlap) the copy is one outlined subroutine
	/// that follows solc's storage_copy_with_overlap_guard: nothing onto its own slot; a destination that holds
	/// the source (a node stored over the tree it is a child in) takes the source through a copy in memory, and
	/// the free memory pointer is put back after it; any other destination takes copyFrom's copy.
	bool assignFrom(Addr const& _to, CopySource _from, solidity::frontend::Type const* _toType,
		solidity::frontend::Type const* _fromType, std::vector<std::shared_ptr<awst::Statement>>& _out);

	/// Value of a persistent state variable reference (`x` or `C.x`) by its
	/// declared type. A mapping is uncopyable: its only value uses are pointer
	/// bindings, and the pointer convention is the slot.
	std::shared_ptr<awst::Expression> readStateVariable(
		solidity::frontend::Expression const& _ref,
		solidity::frontend::VariableDeclaration const& _decl);

	/// A copy into a storage array of values leaves every word of the destination holding the elements and zeros:
	/// solc builds each word it writes from zero and zeroes the words it leaves behind. The sites that write an
	/// array's elements into their words one at a time, each masked into what its word held, ask whether that
	/// leaves a byte of the destination unwritten, and zero the destination's words first when it does.
	/// `_count` elements go into a destination of `_length` (nullopt: known only at run time). Nothing is left
	/// when each element is a whole word, or when the destination is exactly the elements and they fill its words.
	bool elementWritesLeaveBytes(solidity::frontend::Type const* _element, std::optional<solidity::u256> const& _count,
		std::optional<solidity::u256> const& _length);
	/// Zero `_words` words from `_data`.
	void zeroWords(std::shared_ptr<awst::Expression> _data, std::shared_ptr<awst::Expression> _words,
		std::vector<std::shared_ptr<awst::Statement>>& _out);

	/// What clears an aggregate: `Delete` is the source's `delete` or `pop`,
	/// which follows the selected pipeline (solc's legacy code masks only the
	/// members' bytes out of a struct's packed word); `WholeWords` is the clear
	/// of the elements an array copy leaves behind, solc's shared Yul code in
	/// both pipelines, which zeroes every word that holds a member.
	enum class ClearMode
	{
		Delete,
		WholeWords
	};

	/// Clear an aggregate: a struct's words as solc clears them (a mapping
	/// member's root word stays), recursing into bytes/array members for their
	/// keccak-region data; a dynamic array zeroes its element words in one run
	/// where that clears everything, else clears each element's own region or
	/// writes an empty value (EVM delete clears elements).
	/// RECURSIVE struct types clear through a per-type runtime subroutine
	/// (registered in BuildArtifacts, emitted as a unit-global root); the
	/// wrapper synthesizes any bodies registered during this emission.
	bool clearAggregate(
		Addr const& _a,
		solidity::frontend::Type const* _t,
		std::vector<std::shared_ptr<awst::Statement>>& _out,
		ClearMode _mode);

	/// A storage-ref VALUE (bare biguint slot handle) flowing into a
	/// value-typed use — memory param binding, memory return, ternary-to-value —
	/// must MATERIALIZE the referenced aggregate; the handle can never coerce to
	/// the struct/array value type. solc's equivalent lives in CONVERSION
	/// (convert-to-common-type performs the storage→memory copy), so this is the
	/// one site-independent hook: a no-op unless `_value` is a slot handle
	/// (a biguint slot), `_targetW` is an
	/// ARC4 aggregate or bytes/string, and `_srcSolType` is a storage struct or
	/// array. Sites that then convert to a declared type use convertOperand.
	static std::shared_ptr<awst::Expression> materializeRefValue(
		ContractContext& _ctx,
		Context& _scope,
		std::shared_ptr<awst::Expression> _value,
		solidity::frontend::Type const* _srcSolType,
		awst::WType const* _targetW,
		awst::SourceLocation const& _loc);

	/// Convenience for call sites that only hold a ContractContext (the itxn
	/// arg encoders): uses _ctx.currentScope; no-op when unset.
	static std::shared_ptr<awst::Expression> materializeRefValue(
		ContractContext& _ctx,
		std::shared_ptr<awst::Expression> _value,
		solidity::frontend::Type const* _srcSolType,
		awst::WType const* _targetW,
		awst::SourceLocation const& _loc);

	/// The implicit conversion of a BUILT Solidity operand: solc's
	/// convertType, including its storage->memory copy. materializeRefValue,
	/// then convertValue; a tuple converts per component (a storage component
	/// of a tuple conditional or tuple return is materialized too, unless its
	/// target is itself a storage handle). Every site that converts a built
	/// operand to a declared type uses this, never convertValue alone: a slot
	/// handle can never convert to a value. Effects go to the current frame
	/// (a storage read joins the frame the operand was built in).
	static std::shared_ptr<awst::Expression> convertOperand(
		ContractContext& _ctx,
		Context& _scope,
		std::shared_ptr<awst::Expression> _value,
		solidity::frontend::Type const* _source,
		solidity::frontend::Type const* _target,
		awst::WType const* _targetW,
		ConversionContext _context,
		awst::SourceLocation const& _loc);

	/// Leaf write: statements appended to `_out`. `_value` must already be the
	/// native repr of Addr::wtype (sub-word writes read-modify-write the word).
	void writeValue(
		Addr const& _a,
		std::shared_ptr<awst::Expression> _value,
		std::vector<std::shared_ptr<awst::Statement>>& _out);

	/// Dynamic array/bytes data region base: slotHash(slot32), a biguint
	/// (folded at compile time for a constant slot).
	static std::shared_ptr<awst::Expression> dynDataBase(
		std::shared_ptr<awst::Expression> _slot, TargetProfile const& _profile, awst::SourceLocation const& _loc);

private:
	/// A 32-byte account (algorand addresses) in a 20-byte window: an error.
	void checkAddressWindow(Addr const& _a) const;

	/// Coerce a built value to the leaf's native carrier (numeric casts, ARC4
	/// decode, unsized-bytes relabel) — what writeValue expects.
	std::shared_ptr<awst::Expression> coerceToNative(
		std::shared_ptr<awst::Expression> _value, Addr const& _a);

	/// Whole bytes/string value at `_a.slot` via __evm_bytes_read (short/long
	/// format). Returns `string`-typed when the leaf is a string.
	std::shared_ptr<awst::Expression> readBytesValue(Addr const& _a);

	/// Whole bytes/string write via __evm_bytes_write (clears stale chunks).
	void writeBytesValue(
		Addr const& _a,
		std::shared_ptr<awst::Expression> _value,
		std::vector<std::shared_ptr<awst::Statement>>& _out);

	/// keccak256(slot32) as 32 bytes when `_slot` is a constant handle, else
	/// empty (the bytes runtime derives it).
	std::shared_ptr<awst::Expression> bytesDataBase(std::shared_ptr<awst::Expression> const& _slot);

	/// The mapping-entry slot: keccak256(encodedKey ++ slot32). `_key` is the
	/// BUILT key expression; encoding is the EVM one (value types → their
	/// 32-byte word; string/bytes → raw bytes).
	std::shared_ptr<awst::Expression> mappingEntrySlot(
		std::shared_ptr<awst::Expression> _base,
		std::shared_ptr<awst::Expression> _key,
		solidity::frontend::Type const* _keyType);

	std::optional<Addr> resolveIdentifier(solidity::frontend::Identifier const& _id);
	std::optional<Addr> resolveIndexAccess(solidity::frontend::IndexAccess const& _ia);
	std::optional<Addr> resolveMemberAccess(solidity::frontend::MemberAccess const& _ma);

	/// Leaf window for a type at `slot`: full-slot `account` widens to 32 bytes
	/// so real 32-byte AVM addresses round-trip (the trailing-20 EVM packing is
	/// only used when the address genuinely shares its slot).
	Addr makeLeafAddr(
		std::shared_ptr<awst::Expression> _slot,
		std::shared_ptr<awst::Expression> _byteOffset,
		unsigned _size,
		bool _aloneInSlot,
		solidity::frontend::Type const* _solType);
	/// The whole value of type `_type` (32 bytes when unknown) alone at `_slot`.
	Addr leafOfType(std::shared_ptr<awst::Expression> _slot, solidity::frontend::Type const* _type);

	/// `_keepPadding`: a struct's packed word keeps the bytes no member owns
	/// (legacy `delete`). `_spanFollows`: the caller zeroes the aggregate's own
	/// words afterwards (a struct's span), so a length word needs no write here.
	bool clearAggregateImpl(
		Addr const& _a,
		solidity::frontend::Type const* _t,
		std::vector<std::shared_ptr<awst::Statement>>& _out,
		bool _keepPadding,
		bool _spanFollows = false);
	/// clearAggregateImpl by type: a dynamic array, a fixed array, a struct.
	bool clearDynamicArray(Addr const& _a, solidity::frontend::ArrayType const* _at,
		std::vector<std::shared_ptr<awst::Statement>>& _out, bool _keepPadding, bool _spanFollows);
	bool clearFixedArray(Addr const& _a, solidity::frontend::ArrayType const* _at,
		std::vector<std::shared_ptr<awst::Statement>>& _out, bool _keepPadding);
	bool clearStruct(Addr const& _a, solidity::frontend::StructType const* _st,
		std::vector<std::shared_ptr<awst::Statement>>& _out, bool _keepPadding);
	/// Whether clearing `_st` writes zero to every one of its words and leaves nothing else to clear.
	bool clearsToZeroWords(solidity::frontend::StructType const* _st, bool _keepPadding);
	/// Pin the slot of `_a` once in a local of its own; the result reads it back.
	std::function<std::shared_ptr<awst::Expression>()> pinClearBase(
		Addr const& _a, char const* _prefix, char const* _key, std::vector<std::shared_ptr<awst::Statement>>& _out);
	/// Zero the `_span` words from `_base` (packed included: value elements never share a word with
	/// a packed account, and a struct's packed accounts were cleared through their typed leaf).
	bool zeroSpan(std::function<std::shared_ptr<awst::Expression>()> const& _base, solidity::u256 const& _span,
		std::vector<std::shared_ptr<awst::Statement>>& _out);
	/// Clear each element's own region of the aggregate-element dynamic array at `_a`.
	bool clearDynArrayElements(
		Addr const& _a,
		solidity::frontend::Type const* _et,
		std::vector<std::shared_ptr<awst::Statement>>& _out,
		bool _keepPadding);

	/// How one interval of a struct's words is cleared: `Zero` joins a run of
	/// zeroed words, `Keep` is a mapping's root word, `Partial` keeps the bytes
	/// its packed members do not own, `Owned` words are cleared by the member's
	/// own recursion.
	enum class WordClear
	{
		Zero,
		Keep,
		Partial,
		Owned
	};
	struct WordInterval
	{
		solidity::u256 count;
		WordClear clear = WordClear::Zero;
		unsigned used = 0;
	};
	/// A struct's static span, flattened through nested structs: its word
	/// intervals by first word, and the members cleared through their own
	/// recursion before the words are zeroed (`spanFollows` when a run zeroes
	/// the member's length word).
	struct StructClearPlan
	{
		struct Delegated
		{
			solidity::u256 offset;
			solidity::frontend::Type const* type;
			bool spanFollows;
		};
		std::map<solidity::u256, WordInterval> intervals;
		std::vector<Delegated> delegated;
	};
	/// The plan of `_st` placed at word `_base`; false for an unsupported member shape.
	bool planStructClear(
		solidity::frontend::StructType const* _st,
		solidity::u256 const& _base,
		bool _keepPadding,
		StructClearPlan& _plan);

	/// Build the queued per-type clear subroutines (BuildArtifacts) into
	/// pendingYulSubroutines. Runs only when no clear emission is in flight.
	void synthesizePendingClearSubs();

	/// Direction of a whole-aggregate (array, struct) lowering. One layout
	/// computation (dynamic-chain metrics, generic element shape, element and
	/// member addresses, unroll cap, pinned base) feeds both: reads
	/// materialise into `value` with temps queued to `out` (= ctx.preEffects());
	/// writes scatter `value` as statements into `out`.
	struct ValueDir
	{
		bool write;
		std::shared_ptr<awst::Expression> value;
		std::vector<std::shared_ptr<awst::Statement>>& out;
	};
	bool lowerArrayValue(
		Addr const& _a, solidity::frontend::ArrayType const* _at, ValueDir& _d);

	/// General array traversal, including larger fixed extents: the
	/// type-directed loop delegating each element to readAny/writeAny.
	bool lowerDynArrayGeneric(
		Addr const& _a,
		solidity::frontend::ArrayType const* _at,
		awst::WType const* _arrW,
		ValueDir& _d);
	struct GenericArray;
	Addr genericChild(GenericArray const& _g);
	bool readGenericArray(GenericArray const& _g, awst::WType const* _arrW, ValueDir& _d);
	bool writeGenericArray(GenericArray const& _g, unsigned _fixedLength, ValueDir& _d);

	/// Fixed array: tiny extents unroll, larger ones use the general loop.
	bool lowerFixedArray(
		Addr const& _a, solidity::frontend::ArrayType const* _at, ValueDir& _d);

	/// Struct at `_a.slot`: per-member recursion with shared main-word reads.
	bool lowerStructValue(Addr const& _a, ValueDir& _d);
	/// `_userFrame`: the statements land in a user's function, so the temps carry the generated mark.
	bool lowerStructMembers(Addr const& _a, ValueDir& _d, bool _userFrame = false);

	/// copyFrom of an array of values in memory.
	bool copyValueArrayFromMemory(Addr const& _to, std::shared_ptr<awst::Expression> _offset,
		solidity::frontend::ArrayType const* _toType, solidity::frontend::ArrayType const* _fromType,
		std::vector<std::shared_ptr<awst::Statement>>& _out);
	/// The outlined copy of a struct, or of an array of aggregates, from storage or (`_memory`) from memory.
	std::string structCopyHelper(solidity::frontend::StructType const* _type, bool _memory);
	std::string elementsCopyHelper(solidity::frontend::ArrayType const* _toType, solidity::frontend::ArrayType const* _fromType,
		bool _memory);
	/// The outlined copy of a storage array of values (solc's copy_array_to_storage): whole words of one element
	/// type, or each element converted into the destination's lanes.
	std::string valueArrayCopyHelper(solidity::frontend::ArrayType const* _toType,
		solidity::frontend::ArrayType const* _fromType);
	/// The outlined copy of assignFrom for two storage types.
	std::string guardedCopyHelper(solidity::frontend::Type const* _toType, solidity::frontend::Type const* _fromType);
	/// The outlined check of guardedCopyHelper, solc's target_contains_source: does a `_target` at one slot hold
	/// the slot a `_source` starts at? The slot is one of the target's own, or lies in the data area of an array
	/// below it, followed only through the members and elements whose type can hold a value of the source's.
	std::string holdsHelper(solidity::frontend::Type const* _target, solidity::frontend::Type const* _source);

	ContractContext& m_ctx;
	Context& m_scope;
	awst::SourceLocation m_loc;
	/// Struct type identifiers on the active clearAggregate emission path —
	/// re-entering one means a recursive type.
	std::vector<std::string> m_clearTypeStack;
};

} // namespace puyasol::builder
