#pragma once

/// @file Arc4Defaults.h
/// ARC4 type analysis + default-value helpers — pure WType→bytes/size
/// reasoning, no expression building (except makeZeroBytesRuntime).

#include "awst/Node.h"
#include "builder/types/EncodedSize.h"

#include <cstdint>
#include <functional>
#include <memory>
#include <optional>
#include <vector>

namespace puyasol::builder
{

/// True for every WType that is already an ARC4 wire value. Centralises the
/// classification so bool/tuple/fixed-point additions cannot fall through a
/// container-specific kind list.
bool isArc4EncodedType(awst::WType const* _type);

/// Runtime `bzero(_n)` cast to `_targetType`; avoids baking large zero
/// regions as pushbytes constants (puya ~4KB limit).
std::shared_ptr<awst::Expression> makeZeroBytesRuntime(
	int _n,
	awst::WType const* _targetType,
	awst::SourceLocation const& _loc);

/// True if T's ARC4 encoding contains any variable-length component
/// (DynamicArray, dynamic Bytes, or any container of such).
bool arc4IsDynamic(awst::WType const* _type);

/// ARC4 zero/empty encoding for T. Returns std::nullopt when not statically
/// computable within the bounded materialization limit. Used to initialise box-stored static
/// arrays of dynamic-element types so splice writes see a valid head/tail layout.
std::optional<std::vector<uint8_t>> arc4DefaultEncoding(awst::WType const* _type);

/// Analyze a byte-aligned element's encoded size without narrowing or allocating.
/// Fixed zero, dynamic, bit-packed, unsupported and overflow are distinct results.
EncodedSize computeEncodedElementSize(awst::WType const* _type);

/// The head of an ARC4 struct or tuple of `_fields`, in encoding order: `_run(offset, first, count)` after each run
/// of packed bools (fields first..first+count-1, whose bytes start at `offset`), `_member(index, offset, size)` at
/// every other field. A callback that returns false ends the walk: nullopt; else the head's size. A field with
/// neither a fixed nor a dynamic size takes no head bytes.
std::optional<uint64_t> walkArc4Head(std::vector<awst::WType const*> const& _fields,
	std::function<bool(uint64_t, size_t, uint64_t)> const& _run,
	std::function<bool(size_t, uint64_t, EncodedSize const&)> const& _member);

/// Bit index of ARC4-struct field `_name` when it is an ARC4 bool: bool runs are bit-packed from the MSB of
/// their byte, every other head entry is its fixed size or a 2-byte tail offset. nullopt when `_structure`
/// is not an ARC4 struct, the field is not a bool, or an earlier field has no static head size.
std::optional<uint64_t> arc4BoolFieldBit(awst::WType const* _structure, std::string const& _name);

/// Single control point for "this memory aggregate lives in the scratch
/// arena (a uint64 (region,offset) pointer) rather than as an ARC4
/// value". Currently true when the statically encoded size exceeds one 4-KiB
/// memory slot. Every arena-vs-value threshold site funnels through here so the
/// rule stays consistent; MemoryRepresentationPlan adds the alias and
/// observation proofs.
bool memoryUsesArena(awst::WType const* _type);

/// `new T[](n)` as one ARC4 value: a length header and n default elements
/// (bit-packed for bool[]). Shared by SolNewExpression's capacity check and
/// the memory representation plan.
struct Arc4ArrayAllocation
{
	uint64_t header = 0;
	uint64_t elementBytes = 0;
	bool packedBool = false;

	uint64_t bytes(uint64_t _count) const;
	/// Largest n that fits one 4 KB AVM value.
	uint64_t capacity() const;
};
/// nullopt when the element has no static default encoding.
std::optional<Arc4ArrayAllocation> arc4ArrayAllocation(awst::WType const* _arrayType, awst::WType const* _elementType);

} // namespace puyasol::builder
