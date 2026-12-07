#pragma once

#include "awst/Node.h"

#include <functional>

namespace puyasol::builder
{
class TypeMapper;

/// EVM ecrecover (precompile 1) of one (hash, v, r, s), shared by the precompile
/// adapters and the `ecrecover` builtin: the recovered address as a left-padded
/// 32-byte word, or `invalid` unless v is 27 or 28 and r, s lie in [1, N-1].
/// `readV` yields uint64 or biguint, `readR`/`readS` 32-byte words; each reader
/// is invoked at every use (several times), so callers own pinning.
std::shared_ptr<awst::Expression> ecRecover(
	TypeMapper& types, std::shared_ptr<awst::Expression> hash,
	std::function<std::shared_ptr<awst::Expression>()> const& readV,
	std::function<std::shared_ptr<awst::Expression>()> const& readR,
	std::function<std::shared_ptr<awst::Expression>()> const& readS,
	std::shared_ptr<awst::Expression> invalid, awst::SourceLocation const& loc,
	std::vector<std::shared_ptr<awst::Statement>>& out);

/// An EVM precompile address: 1..0x11 through Prague (BLS12-381 from 0x0b) and
/// 0x100 (Osaka P256VERIFY). Unsupported ones (9, 10) are compile errors, not app calls.
inline bool isPrecompileAddress(uint64_t _address)
{
	return (_address >= 1 && _address <= 0x11) || _address == 0x100;
}

/// A precompile's output bytes (null: unsupported, already an error) and its
/// success (null: always succeeds; a failure has empty output).
struct PrecompileResult
{
	std::shared_ptr<awst::Expression> data;
	std::shared_ptr<awst::Expression> ok;
};

/// Shared EVM-precompile byte semantics. Adapters own operand evaluation,
/// memory copies, and publishing the resulting external return-data buffer.
/// Unsupported operations are compile errors, never application calls.
PrecompileResult evaluatePrecompile(
	TypeMapper& types, uint64_t address, std::shared_ptr<awst::Expression> input,
	awst::SourceLocation const& loc, std::vector<std::shared_ptr<awst::Statement>>& out);

} // namespace puyasol::builder
