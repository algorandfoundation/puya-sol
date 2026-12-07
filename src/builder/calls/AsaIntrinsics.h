#pragma once

#include "builder/context/ContractContext.h"
#include "awst/Node.h"

#include <libsolidity/ast/ASTForward.h>

#include <memory>
#include <optional>

namespace puyasol::builder
{

struct Intrinsic;

/// Intercepts calls to the libraries in `libs/AVM.sol` and maps them to
/// AVM-native AWST. Short-circuits before CallResolver so fail-fast Solidity
/// bodies are not used as runtime subroutines.
class AsaIntrinsics
{
public:
	/// Validate the canonical source unit, library and resolved signature once
	/// during program analysis. Call sites use the resulting declaration IDs.
	/// `_anyUnit` skips the source-unit check (finds copies of AVM.sol).
	static Intrinsic const* descriptor(solidity::frontend::FunctionDefinition const& _function, bool _anyUnit = false);
	/// Native scratch stores can overwrite the arena without a Yul opcode.
	static bool writesScratch(Intrinsic const& _intrinsic);
	static bool accessesScratch(Intrinsic const& _intrinsic);
	/// Try to handle a call whose solc declaration is a known intrinsic, however it is
	/// spelled (`L.f(...)`, `x.f()` through `using`, `f(...)` inside its library).
	/// Returns nullopt to fall through to the generic resolver.
	static std::optional<std::shared_ptr<awst::Expression>> tryHandleCall(
		ContractContext& _ctx,
		solidity::frontend::FunctionDefinition const& _function,
		solidity::frontend::FunctionCall const& _call,
		awst::SourceLocation const& _loc);
};

} // namespace puyasol::builder
