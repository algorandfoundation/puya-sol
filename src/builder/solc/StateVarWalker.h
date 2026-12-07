#pragma once

/// @file StateVarWalker.h
/// MRO-order iteration helpers (most-derived first).
/// Use `return;` in the lambda as `continue;`.

#include <libsolidity/ast/AST.h>

namespace puyasol::builder
{

/// Walk state variables, most-derived first.
template <typename F>
inline void forEachStateVar(
	solidity::frontend::ContractDefinition const& _contract,
	F&& _fn)
{
	for (auto const* base: _contract.annotation().linearizedBaseContracts)
		for (auto const* var: base->stateVariables())
			_fn(var);
}

/// Walk all defined functions, most-derived first.
template <typename F>
inline void forEachDefinedFunction(
	solidity::frontend::ContractDefinition const& _contract,
	F&& _fn)
{
	for (auto const* base: _contract.annotation().linearizedBaseContracts)
		for (auto const* func: base->definedFunctions())
			_fn(func);
}

} // namespace puyasol::builder
