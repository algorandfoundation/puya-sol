#pragma once

/// @file MemoryLayout.h
/// solc's geometry of Solidity memory objects in the scratch arena: 32-byte
/// words throughout. Reference-typed children are pointer words (element
/// assignment aliases, never copies); bytes/string keep a 32-byte length word
/// with the payload at +32.

#include "builder/solc/SolcTypes.h"

#include <libsolidity/ast/Types.h>
#include <cstdint>
#include <string>

namespace puyasol::builder
{
struct MemoryLayout
{
	/// Every scalar, length and pointer field; also the allocation granularity
	/// and the bytes/string header.
	static constexpr unsigned word = 32;
	/// Element stride; 1 for bytes/string.
	static uint64_t stride(solidity::frontend::ArrayType const& array)
	{
		return array.isByteArrayOrString() ? 1 : static_cast<uint64_t>(array.memoryStride());
	}
	static uint64_t memberOffset(solidity::frontend::StructType const& structure, std::string const& member)
	{
		return static_cast<uint64_t>(structure.memoryOffsetOfMember(member));
	}
	/// Whether an object of the type holds a pointer word: an element or a member of a reference type, which
	/// is another object (`bytes` and `string` hold bytes).
	static bool holdsPointers(solidity::frontend::Type const& type)
	{
		if (auto const* array = typeAs<solidity::frontend::ArrayType>(&type))
			return !array->isByteArrayOrString() && !array->baseType()->isValueType();
		if (auto const* structure = typeAs<solidity::frontend::StructType>(&type))
			for (auto const* member: structure->memoryMemberTypes())
				if (!member->isValueType()) return true;
		return false;
	}
	/// Bytes at an object's base: a static array or struct head, else one word.
	static uint64_t headSize(solidity::frontend::Type const& type)
	{
		if (auto const* array = typeAs<solidity::frontend::ArrayType>(&type))
			return static_cast<uint64_t>(array->memoryDataSize());
		if (auto const* structure = typeAs<solidity::frontend::StructType>(&type))
			return static_cast<uint64_t>(structure->memoryDataSize());
		return word;
	}
	/// Bytes solc's default value of a memory type allocates: static arrays and
	/// structs recursively, nothing for scalars and dynamic references.
	static uint64_t defaultAllocationSize(solidity::frontend::Type const& type)
	{
		if (auto const* array = typeAs<solidity::frontend::ArrayType>(&type))
		{
			if (array->isDynamicallySized()) return 0;
			return headSize(type) + static_cast<uint64_t>(array->length())
				* defaultAllocationSize(*array->baseType());
		}
		if (auto const* structure = typeAs<solidity::frontend::StructType>(&type))
		{
			uint64_t total = headSize(type);
			for (auto const& member: structure->members(nullptr))
				total += defaultAllocationSize(*member.type);
			return total;
		}
		return 0;
	}
};

} // namespace puyasol::builder
