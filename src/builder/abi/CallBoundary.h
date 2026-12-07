#pragma once

/// @file CallBoundary.h
/// The values of a call at its boundary: the wire side of a parameter plan (types/CallBoundaryPlan.h), the
/// encoding and decoding of an argument, and the decoding of a call's result.

#include <memory>
#include <utility>
#include <vector>
#include "builder/types/CallBoundaryPlan.h"
#include "builder/types/ReturnWirePlan.h"

namespace solidity::frontend { class Type; class FunctionType; }
namespace puyasol::awst { class WType; struct CallArg; struct Expression; struct Statement; struct SourceLocation; }

namespace puyasol::builder
{
class TypeMapper;

/// Set the ABI side of `parameter` (wireType, abiNativeType, signedDecodeBits) for a value of `solType`.
void setAbiWireType(
	CallParameterPlan& parameter, TypeMapper& types, solidity::frontend::Type const* solType, bool assembly = false);
std::shared_ptr<awst::Expression> encodeArgument(
	CallParameterPlan const& parameter, std::shared_ptr<awst::Expression> value, awst::SourceLocation const& loc);
std::shared_ptr<awst::Expression> decodeArgument(
	CallParameterPlan const& parameter, std::shared_ptr<awst::Expression> value, awst::SourceLocation const& loc);
/// Pass `arg` to the ABI entry body: wire value under its wire name.
void encodeEntryArgument(CallParameterPlan const& parameter, awst::CallArg& arg, awst::SourceLocation const& loc);

/// The ABI boundary of a function type without a definition (a public state
/// variable's accessor): its wire parameters and return elements from the one
/// recipe explicit functions use, so the selector and the route agree.
struct AccessorPlan
{
	std::vector<CallParameterPlan> parameters;
	std::vector<ReturnWireElem> returns;
};
AccessorPlan planAccessor(TypeMapper& types, solidity::frontend::FunctionType const& type);

/// Adapt the actual emitted callee return to its caller's native carrier.
std::shared_ptr<awst::Expression> decodeCallResult(
	std::shared_ptr<awst::Expression> value, awst::WType const* native,
	awst::SourceLocation const& loc);

/// Decode an external return payload (without its log prefix) using the same
/// declared return elements and native adaptation as direct calls/getters.
/// ARC4: a malformed record reverts, unless `validated` (externalCallResultValid held).
std::shared_ptr<awst::Expression> decodeExternalCallResult(
	TypeMapper& types, std::shared_ptr<awst::Expression> bytes,
	std::vector<solidity::frontend::Type const*> const& returns,
	awst::WType const* native, awst::SourceLocation const& loc,
	std::vector<std::shared_ptr<awst::Statement>>& out, bool validated = false);
/// The same at the native carrier of `returns`; void when there are none.
std::shared_ptr<awst::Expression> decodeExternalCallResult(
	TypeMapper& types, std::shared_ptr<awst::Expression> bytes,
	std::vector<solidity::frontend::Type const*> const& returns,
	awst::SourceLocation const& loc, std::vector<std::shared_ptr<awst::Statement>>& out,
	bool validated = false);
/// ARC4 (non-empty `returns`): whether `bytes` is a record the decode above accepts, as
/// a bool that never fails.
std::shared_ptr<awst::Expression> externalCallResultValid(
	TypeMapper& types, std::shared_ptr<awst::Expression> bytes,
	std::vector<solidity::frontend::Type const*> const& returns, awst::SourceLocation const& loc);

} // namespace puyasol::builder
