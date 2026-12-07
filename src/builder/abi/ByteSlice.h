#pragma once

#include "awst/Node.h"

namespace puyasol::builder
{
class TypeMapper;

/// Padded source read: offsets may be EVM words; the checked output length
/// is uint64. Source bytes beyond the buffer are zero, without narrowing a
/// wide offset before comparing it to the source size.
std::shared_ptr<awst::Expression> readPaddedBytes(
	TypeMapper& types, std::shared_ptr<awst::Expression> bytes,
	std::shared_ptr<awst::Expression> offset, std::shared_ptr<awst::Expression> length,
	awst::SourceLocation const& loc);

/// The 32-byte word at `offset` of EVM calldata `bytes`, zero past the end.
std::shared_ptr<awst::Expression> calldataWord(
	TypeMapper& types, std::shared_ptr<awst::Expression> bytes,
	std::shared_ptr<awst::Expression> offset, awst::SourceLocation const& loc);

/// solc's calldata offset/length word at uint64 `offset`: at most 2^64-1,
/// else an empty revert (one shared helper).
std::shared_ptr<awst::Expression> calldataOffsetWord(
	TypeMapper& types, std::shared_ptr<awst::Expression> bytes,
	std::shared_ptr<awst::Expression> offset, awst::SourceLocation const& loc);

} // namespace puyasol::builder
