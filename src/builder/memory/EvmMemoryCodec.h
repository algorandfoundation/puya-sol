#pragma once

#include "awst/Node.h"

#include "builder/solc/SourceAnalysis.h"
#include "builder/solc/SolcFwd.h"

#include <memory>
#include <string>
#include <vector>

namespace puyasol::builder
{
class TypeMapper;

/// A length or pointer word as uint64 (one shared subroutine per program).
/// Shared by recursive materialisation and AST path resolution so field
/// validation cannot drift between them.
std::shared_ptr<awst::Expression> readEvmMemoryWord(
	TypeMapper& typeMapper,
	std::shared_ptr<awst::Expression> offset,
	awst::SourceLocation const& loc);
/// The checked offset of element `index` of a dynamic memory array at `base`:
/// one shared subroutine per (stride, header) reads the length, asserts the
/// bound and returns the slot.
std::shared_ptr<awst::Expression> evmMemoryElementOffset(
	TypeMapper& typeMapper,
	solidity::frontend::ArrayType const& array,
	std::shared_ptr<awst::Expression> base,
	std::shared_ptr<awst::Expression> index,
	awst::SourceLocation const& loc);
void writeEvmMemoryPointer(
	TypeMapper& typeMapper,
	std::shared_ptr<awst::Expression> offset,
	std::shared_ptr<awst::Expression> pointer,
	awst::SourceLocation const& loc,
	std::vector<std::shared_ptr<awst::Statement>>& out);

/// Materialise a value recursively from a Solidity EVM-memory region.  The
/// supplied offset points at the value's data (a length word for dynamic
/// arrays/bytes, element zero for fixed arrays, member zero for structs).
std::shared_ptr<awst::Expression> materializeEvmMemoryValue(
	TypeMapper& typeMapper,
	solidity::frontend::Type const* solType,
	awst::WType const* wtype,
	std::shared_ptr<awst::Expression> offset,
	awst::SourceLocation const& loc);

/// The form one result of a call, or one tuple component that stands for one, arrives in.
enum class ResultForm
{
	Value,               ///< the value itself: a value type, or an object held as one AVM value
	MemoryOffset,        ///< a memory object as its offset (uint64)
	CalldataCoordinates, ///< a calldata object as its coordinates in the call's input
	StorageSlot,         ///< a storage object as its slot (biguint)
};
/// The form of a result of Solidity type `type` carried as `carrier`.
ResultForm resultForm(solidity::frontend::Type const* type, awst::WType const* carrier);

/// One result of a call, of Solidity type `type`, as a value: a memory result that came as its offset is read
/// and a calldata result that came as its coordinates is decoded; any other carrier is returned as it is (a
/// value already, a storage handle, or a memory object too large for one value unless `valueBoundary`). The one
/// rule for every consumer that holds such a result as a value. `item` is read more than once: pass a variable
/// or an item of one.
std::shared_ptr<awst::Expression> materializeReferenceItem(
	TypeMapper& types, solidity::frontend::Type const* type, std::shared_ptr<awst::Expression> item,
	awst::SourceLocation const& loc, std::vector<std::shared_ptr<awst::Statement>>& out, bool valueBoundary = false);

/// The other direction, for a consumer that holds a memory reference: one result of a call, of Solidity type
/// `source`, that is not an offset, as the offset of a memory object of type `target`. Calldata coordinates are
/// decoded; the value (one AVM value: a result held as one, a decoded calldata item) is written to fresh memory,
/// whose offset is the local `name`. Null when reported. A storage slot does not come here:
/// MemoryReference::copyFromStorage copies it, streaming what may not fit one value.
std::shared_ptr<awst::Expression> spillValueItem(
	TypeMapper& types, solidity::frontend::Type const* source, solidity::frontend::Type const* target,
	std::shared_ptr<awst::Expression> item, std::string const& name, awst::SourceLocation const& loc,
	std::vector<std::shared_ptr<awst::Statement>>& out);

/// Internal return offsets become values only at a value/ABI consumer. Tuple
/// results are captured once before reading memory or calldata components.
/// Value boundaries also materialize large arrays; their readers check capacity.
std::shared_ptr<awst::Expression> materializeReferenceResult(
	TypeMapper& types, std::vector<solidity::frontend::Type const*> const& returns,
	std::shared_ptr<awst::Expression> value, awst::SourceLocation const& loc,
	std::vector<std::shared_ptr<awst::Statement>>& out, bool valueBoundary = false);

/// Allocate an EVM-memory region and recursively spill a native/ARC4 value into it: the new root pointer, read
/// from the local `offVar` it is assigned to, or null when reported. `fits` states why the value is one AVM value
/// (OneValue, solc/SourceAnalysis.h): an object that may not fit is created in the arena instead.
std::shared_ptr<awst::Expression> spillEvmMemoryValue(
	TypeMapper& typeMapper,
	solidity::frontend::Type const* solType,
	std::shared_ptr<awst::Expression> value,
	std::string const& offVar,
	awst::SourceLocation const& loc,
	std::vector<std::shared_ptr<awst::Statement>>& out,
	OneValue const& fits,
	bool abiInput = false);

/// A deep copy of the memory object at `offset` (uint64) into fresh memory: its offset, or null (reported). What an
/// ABI round trip gives, as across an in-place library call (on EVM a DELEGATECALL, whose callee has memory of its
/// own): the copy shares no reference with its source, nor two copies with each other. Memory to memory (ranges and
/// elements, never one AVM value), so it has no 4,096-byte bound. One helper per layout.
std::shared_ptr<awst::Expression> copyEvmMemoryValue(
	TypeMapper& typeMapper, solidity::frontend::Type const* solType,
	std::shared_ptr<awst::Expression> offset, awst::SourceLocation const& loc);

/// A call result whose memory parts that are offsets (uint64) are replaced by deep copies (copyEvmMemoryValue): an
/// in-place library call's results, which the caller decodes on EVM into objects of its own.
std::shared_ptr<awst::Expression> copyMemoryResults(
	TypeMapper& types, std::vector<solidity::frontend::Type const*> const& returns,
	std::shared_ptr<awst::Expression> value, awst::SourceLocation const& loc,
	std::vector<std::shared_ptr<awst::Statement>>& out);

/// solc's default memory value: dynamic references use the zero pointer;
/// fixed arrays and structs allocate and recursively initialize their heads.
std::shared_ptr<awst::Expression> defaultEvmMemoryValue(
	TypeMapper& typeMapper, solidity::frontend::Type const* solType,
	awst::SourceLocation const& loc,
	std::vector<std::shared_ptr<awst::Statement>>& out);

/// Default local/return value in its planned carrier, including observable
/// allocation effects when the stored bytes have been promoted away.
std::shared_ptr<awst::Expression> defaultDeclarationValue(
	TypeMapper& types, solidity::frontend::VariableDeclaration const& declaration,
	awst::SourceLocation const& loc, std::vector<std::shared_ptr<awst::Statement>>& out);

/// Allocate new T[](count) directly, initializing each child with solc's
/// default memory value instead of copying an ARC4 aggregate projection.
std::shared_ptr<awst::Expression> allocateEvmMemoryArray(
	TypeMapper& typeMapper, solidity::frontend::ArrayType const* array,
	std::shared_ptr<awst::Expression> count, awst::SourceLocation const& loc,
	std::vector<std::shared_ptr<awst::Statement>>& out);

/// Recursively overwrite an existing EVM-memory value region.  Static
/// aggregates are traversed using solc's memory layout; reference children
/// are freshly allocated and their pointer slots updated.  A dynamic root
/// cannot be resized without rebinding its owning pointer and returns false.
bool writeEvmMemoryValueAt(
	TypeMapper& typeMapper,
	solidity::frontend::Type const* solType,
	std::shared_ptr<awst::Expression> value,
	std::shared_ptr<awst::Expression> offset,
	awst::SourceLocation const& loc,
	std::vector<std::shared_ptr<awst::Statement>>& out);

} // namespace puyasol::builder
