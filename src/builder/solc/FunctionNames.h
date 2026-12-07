#pragma once

/// @file FunctionNames.h
/// What a Solidity function is called in the AWST. Every name is derived from solc's declaration: no
/// registration order or symbol cache takes part, so a naming site and a lookup site always agree.

// The inline bodies dynamic_cast to the concrete Type subclasses and read FunctionDefinition members,
// so this header needs the definitions.
#include "builder/solc/SolcTypes.h"

#include <libsolidity/ast/AST.h>
#include <libsolidity/ast/Types.h>

#include <optional>
#include <string>

namespace puyasol::builder
{

/// A free function or a function of a library.
inline bool isFreeOrLibraryFunction(solidity::frontend::FunctionDefinition const& function)
{
	auto const* owner = function.annotation().contract;
	return function.isFree() || (owner && owner->isLibrary());
}

/// The opaque symbol (`__solfn_<declaration id>`) of an implemented function that no caller outside the
/// program names: a free or library function, or an internal or private contract function. Public and
/// external contract functions keep their ABI name (std::nullopt), as do constructors and unimplemented functions.
inline std::optional<std::string> functionSymbol(solidity::frontend::FunctionDefinition const& function)
{
	using solidity::frontend::Visibility;
	if (!function.isImplemented() || function.isConstructor()) return {};
	if (isFreeOrLibraryFunction(function) || function.visibility() == Visibility::Internal
		|| function.visibility() == Visibility::Private)
		return "__solfn_" + std::to_string(function.id());
	return {};
}

/// The source name of `_func`, with its overload suffix when its contract has another function of that
/// name (`_overloaded`): `(t0,t1,...)`, a short tag per parameter type (b, u<N>/i<N>, addr, b<N>, else
/// solc's Type::identifier()). Tags come from the TYPE, never from declaration ids: a base body's call sees
/// the base declaration while the name comes from the most-derived override. Short tags rather than
/// canonicalName() keep method names (bytecblock entries) small.
inline std::string overloadedName(solidity::frontend::FunctionDefinition const& _func, bool _overloaded)
{
	std::string name = _func.name();
	if (!_overloaded) return name;
	name += "(";
	bool first = true;
	for (auto const& p: _func.parameters())
	{
		if (!first) name += ",";
		auto const* solType = p->type();
		if (typeAs<solidity::frontend::BoolType>(solType))
			name += "b";
		else if (auto const* intType = typeAs<solidity::frontend::IntegerType>(solType))
			name += (intType->isSigned() ? "i" : "u") + std::to_string(intType->numBits());
		else if (typeAs<solidity::frontend::AddressType>(solType))
			name += "addr";
		else if (auto const* fixedBytes = typeAs<solidity::frontend::FixedBytesType>(solType))
			name += "b" + std::to_string(fixedBytes->numBytes());
		else
			name += solType->identifier();
		first = false;
	}
	name += ")";
	return name;
}

/// The member name of a contract method: its symbol when internal or private, else overloadedName.
inline std::string methodName(solidity::frontend::FunctionDefinition const& _func, bool _overloaded)
{
	using solidity::frontend::Visibility;
	if (_func.visibility() == Visibility::Internal || _func.visibility() == Visibility::Private)
		if (auto symbol = functionSymbol(_func))
			return *symbol;
	return overloadedName(_func, _overloaded);
}

} // namespace puyasol::builder
