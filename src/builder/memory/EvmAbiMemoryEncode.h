#pragma once

#include "builder/abi/EvmAbiEncode.h"

namespace puyasol::builder
{

/// An already evaluated operand. A memory operand carries its object pointer,
/// not a materialized ARC4 projection. Native operands retain their value form.
struct MemoryEncodeOperand
{
	solidity::frontend::Type const* sourceType;
	solidity::frontend::Type const* encodingType;
	std::shared_ptr<awst::Expression> value;
	bool memory = false;
	bool literal = false;
};

/// Encode into the arena and return the first byte after the encoding. Does
/// not allocate or commit the FMP: the caller owns the bytes header and selector.
std::shared_ptr<awst::Expression> encodeEvmAbiToMemory(
	TypeMapper&, std::vector<MemoryEncodeOperand>,
	std::shared_ptr<awst::Expression> destination, bool packed,
	awst::SourceLocation const&, std::vector<std::shared_ptr<awst::Statement>>&,
	/// Optional immediate value from bounded scalar/literal operands. Reuses
	/// the exact bytes written; all allocation/padding effects still execute.
	std::shared_ptr<awst::Expression>* value = nullptr);

} // namespace puyasol::builder
