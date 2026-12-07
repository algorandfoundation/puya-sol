#pragma once

#include "awst/Node.h"

#include "builder/solc/SolcFwd.h"

#include <memory>
#include <vector>

namespace puyasol::builder
{
class TypeMapper;

/// Encode a tuple of values using Solidity's canonical ABI head/tail layout.
/// solc owns every layout decision (dynamic predicate and calldata head size);
/// this adapter only materialises those facts as AWST. Runtime loops make array
/// rank and length irrelevant to the implementation. `values` must already be
/// evaluated: a dynamic value's tail is read where its offset is first needed.
std::shared_ptr<awst::Expression> encodeEvmAbi(
	TypeMapper& typeMapper,
	std::vector<solidity::frontend::Type const*> const& components,
	std::vector<std::shared_ptr<awst::Expression>> values,
	awst::SourceLocation const& loc,
	std::vector<std::shared_ptr<awst::Statement>>& out);

/// solc's in-place encoding of one value (ABIFunctions' dynamicInplace, the
/// keccak preimage of an indexed array or struct event parameter): members and
/// elements inline with no offsets or length words, nested `bytes`/`string`
/// contents right-padded to a multiple of 32 bytes, value types as ABI words.
std::shared_ptr<awst::Expression> encodeEvmAbiInPlace(
	TypeMapper& typeMapper,
	solidity::frontend::Type const* type,
	std::shared_ptr<awst::Expression> value,
	awst::SourceLocation const& loc,
	std::vector<std::shared_ptr<awst::Statement>>& out);

} // namespace puyasol::builder
