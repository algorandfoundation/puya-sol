#pragma once

#include "awst/Node.h"

#include <memory>

namespace puyasol::builder
{

/// The address of an object in memory: a uint64 offset into the arena. A type of its own: a uint64 value does
/// not convert to one, and what reads or writes the object names `offset`.
struct MemoryAddress
{
	explicit MemoryAddress(std::shared_ptr<awst::Expression> _offset): offset(std::move(_offset)) {}
	std::shared_ptr<awst::Expression> offset;
};

} // namespace puyasol::builder
