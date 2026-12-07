/// @file RevertBlob.h
/// EVM-compatible revert payloads logged before `err`.
/// AVM discards logs of failed txns on-chain, but simulate exposes them
/// (ARC-65-style); harness reads the last log entry.
///   Error(string):  0x08c379a0 ++ abi.encode(0x20, len, data…)
///   Panic(uint256): 0x4e487b71 ++ abi.encode(code)
#pragma once

#include "awst/Node.h"

#include <cstdint>
#include <string>
#include <vector>

namespace solidity::frontend { class FunctionCall; }
namespace puyasol::builder { class ContractContext; }

namespace puyasol::builder
{

/// Shared payload construction for require, revert(string), and revert Error.
/// Error/Panic use EVM bytes; custom errors retain the private ARC4 transport.
struct RevertPayload
{
	std::string message = "assertion failed";
	std::shared_ptr<awst::Expression> blob;
	RevertPayload() = default;
	RevertPayload(ContractContext& ctx, std::shared_ptr<awst::Expression> reason,
		awst::SourceLocation const& loc);
	RevertPayload(ContractContext& ctx, solidity::frontend::FunctionCall const& error,
		awst::SourceLocation const& loc);
	/// The failure: `log(blob)` queued on `out` when there is a payload, then
	/// `assert(false, message)`. The log carries the user-visible revert
	/// contract, so the fail is inexplicit: puya may strip it when provably
	/// unreachable.
	std::shared_ptr<awst::Expression> fail(
		std::vector<std::shared_ptr<awst::Statement>>& out, awst::SourceLocation const& loc);
};

} // namespace puyasol::builder
