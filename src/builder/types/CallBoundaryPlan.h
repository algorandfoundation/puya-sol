#pragma once

/// @file CallBoundaryPlan.h
/// How the parameters of one function are carried: the data. TypeMapper keeps a plan per function; what fills its
/// ABI side and what encodes and decodes by it is in abi/CallBoundary.h.

#include <cstddef>
#include <set>
#include <string>
#include <vector>
#include "awst/NameGen.h"

namespace solidity::frontend { class VariableDeclaration; }
namespace puyasol::awst { class WType; }

namespace puyasol::builder
{

enum class RefParamPassing { SlotHandle, BlobOffset, Value };

struct CallParameterPlan
{
	solidity::frontend::VariableDeclaration const* declaration = nullptr;
	std::string name;
	awst::WType const* type = nullptr;
	awst::WType const* wireType = nullptr;
	awst::WType const* abiNativeType = nullptr;
	unsigned signedDecodeBits = 0;
	RefParamPassing passing = RefParamPassing::Value;
	/// The parameter takes the whole Yul word (ProgramPlan::wordBoundaries): `type` is biguint; the ABI entry
	/// takes the value (`abiNativeType`) and passes its clean word.
	bool word = false;

	/// A decoded parameter's still-encoded wire argument is `~arc4_<name>` while lowering; once the program is built,
	/// publishArc4ArgumentNames gives it `<name>` (the ABI's) and the decoded value `<name>~`.
	std::string wireName() const
	{
		return wireType == (abiNativeType ? abiNativeType : type) ? name : awst::generatedName("arc4_") + name;
	}
};

/// One declaration/host-specific physical signature. All indices address
/// source parameters.
struct CallBoundaryPlan
{
	bool calldataFrame = false;
	/// Frame coordinates are uint64 (ProgramPlan::narrowCalldata).
	bool narrowCalldata = false;
	/// EVM profile: the ABI entry takes the frame from the router, which
	/// checks only what solc checks at entry.
	bool entryFrame = false;
	std::vector<CallParameterPlan> parameters;
	std::set<size_t> slotParams, blobParams;
};

} // namespace puyasol::builder
