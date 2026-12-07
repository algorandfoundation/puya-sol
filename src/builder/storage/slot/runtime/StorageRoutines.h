#pragma once

/// @file StorageRoutines.h
/// The subroutines of the storage runtime (EvmSlotCodec), each declared once: its name, the part of the runtime it
/// belongs to, what a call of it does to storage, and whether it stays a subroutine of its own. The emitter makes
/// every subroutine id from a row, and the passes over a finished program (StorageAccessSpecializer,
/// StorageWordCache) compare an id with one: nothing reads a property out of a name.

#include <optional>
#include <span>
#include <string>
#include <string_view>

namespace puyasol::builder
{

/// The rows: routine, name (its id is genericSlotPrefix, then the name), family, storage use, own subroutine.
/// A subroutine that has no row is an ordinary one to the passes: a call of it may read and write storage.
#define PUYASOL_STORAGE_ROUTINES(X) \
	X(StorageRead,      "__storage_read",         Word,     Reads,  false) \
	X(StorageWrite,     "__storage_write",        Word,     Writes, false) \
	X(StorageReadSpan,  "__storage_read_span",    Word,     Reads,  true) \
	X(StorageWriteSpan, "__storage_write_span",   Word,     Writes, true) \
	X(PageRead,         "__page_read",            Word,     Reads,  false) \
	X(PageWrite,        "__page_write",           Word,     Writes, true) \
	X(PageReadSpan,     "__page_read_span",       Word,     Reads,  false) \
	X(PageWriteSpan,    "__page_write_span",      Word,     Writes, true) \
	X(FarRead,          "__far_read",             Word,     Reads,  true) \
	X(FarWrite,         "__far_write",            Word,     Writes, true) \
	X(FarReadSpan,      "__far_read_span",        Word,     Reads,  true) \
	X(FarAt,            "__far_at",               Word,     None,   false) \
	X(BytesRead,        "__evm_bytes_read",       Bytes,    Reads,  false) \
	X(BytesWrite,       "__evm_bytes_write",      Bytes,    Writes, false) \
	X(BytesLength,      "__evm_bytes_length",     Bytes,    Reads,  false) \
	X(BytesGet,         "__evm_bytes_get",        Bytes,    Reads,  true) \
	X(BytesSet,         "__evm_bytes_set",        Bytes,    Writes, true) \
	X(BytesPush,        "__evm_bytes_push",       Bytes,    Writes, true) \
	X(BytesPushEmpty,   "__evm_bytes_push_empty", Bytes,    Writes, true) \
	X(BytesPop,         "__evm_bytes_pop",        Bytes,    Writes, true) \
	X(DynArrayRead,     "__evm_dynarr_read",      DynArray, Reads,  false) \
	X(DynArrayWrite,    "__evm_dynarr_write",     DynArray, Writes, false) \
	X(WordArrayLoad,    "__evm_words_load",       DynArray, Reads,  false) \
	X(WordArrayStore,   "__evm_words_store",      DynArray, Writes, false)

enum class StorageRoutine
{
#define PUYASOL_STORAGE_ROUTINE_ENUMERATOR(Routine, Name, Family, Use, OwnSubroutine) Routine,
	PUYASOL_STORAGE_ROUTINES(PUYASOL_STORAGE_ROUTINE_ENUMERATOR)
#undef PUYASOL_STORAGE_ROUTINE_ENUMERATOR
};

/// The part of the runtime a routine belongs to.
enum class StorageRoutineFamily
{
	/// A word method (EvmSlotCodec_Words.cpp). StorageAccessSpecializer rewrites the calls of the slot forms to the
	/// page and far forms and leaves the bodies of all of them as they are.
	Word,
	/// The bytes/string codec and its element operations (EvmSlotCodec_Bytes.cpp). Each has a keyed flavour, which
	/// takes the header word's page key and position in place of the slot.
	Bytes,
	/// A dynamic-array codec (EvmSlotCodec_DynArray.cpp). One is instantiated per element shape.
	DynArray,
};

/// What a call of a routine does to storage. A routine of use None reads and changes none: StorageWordCache keeps
/// its cached words across a call of it, and checks the routine's body against the declaration.
enum class StorageUse { None, Reads, Writes };

struct StorageRoutineInfo
{
	StorageRoutine routine;
	std::string_view name;
	StorageRoutineFamily family;
	StorageUse storage;
	/// One subroutine even with a single caller: Puya inlines a subroutine called once (O1 and up), and inlining
	/// these made programs larger.
	bool ownSubroutine;
};

StorageRoutineInfo const& storageRoutineInfo(StorageRoutine _routine);

/// The data-base parameter of the bytes routines that take one (every one but the length): the hash of the slot
/// where the caller folded it, else empty. StorageAccessSpecializer finds the argument by this name.
inline constexpr char kBytesBaseParam[] = "__base";

/// The name of the routine's subroutine. `_keyed` gives the keyed flavour of a bytes routine; `_shape` the instance
/// of a dynamic-array codec for these numbers of an element shape.
std::string storageRoutineName(StorageRoutine _routine, bool _keyed = false, std::span<unsigned const> _shape = {});
/// Its id: genericSlotPrefix, then the name.
std::string storageRoutineId(StorageRoutine _routine, bool _keyed = false, std::span<unsigned const> _shape = {});

/// The routine the subroutine id `_id` is the plain form of (not a keyed flavour, not an instance), if any.
std::optional<StorageRoutine> storageRoutineOf(std::string_view _id);

} // namespace puyasol::builder
