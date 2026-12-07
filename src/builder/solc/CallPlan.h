#pragma once

/// @file CallPlan.h
/// Source-level call classification from solc annotations alone.

#include "builder/solc/SolcFwd.h"

#include <libsolidity/ast/ASTForward.h>

namespace puyasol::builder
{

/// Source-level call classification computed from solc annotations. Argument
/// binding and target emission consume this shared plan instead of each call
/// builder re-inspecting the callee syntax.
struct CallPlan
{
	solidity::frontend::FunctionType const* functionType = nullptr;
	solidity::frontend::Expression const* callee = nullptr;
	solidity::frontend::FunctionDefinition const* declaration = nullptr;
	bool isSelfCall = false;
	bool isFunctionPointer = false;
};

/// Classify an already type-checked call: callee, declaration (of an identifier or a member access), self-call,
/// function pointer.
CallPlan planCall(solidity::frontend::FunctionCall const& _call);

} // namespace puyasol::builder
