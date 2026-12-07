#pragma once
/// @file LifecycleRoutes.h
/// The compiler-private lifecycle methods of a deferred constructor
/// (`__postInit`, `__provisionChildProg`): their parameter
/// types and, in the EVM profile, their Solidity-style signatures and keccak
/// selectors. The construction gate, the EVM arm switch, a parent's child
/// calls and the artifact manifest all read this one description.
#include <string>
#include <vector>
#include <cstdint>
#include <optional>

namespace solidity::frontend { class ContractDefinition; class FunctionDefinition; class Type; }

namespace puyasol::builder
{

/// The construction routes (callable while the constructor is pending).
enum class LifecycleRoute { PostInit, ProvisionChildProg };

/// The route's method name.
std::string lifecycleName(LifecycleRoute _route);

/// The route a method of this name is, if any.
std::optional<LifecycleRoute> lifecycleRoute(std::string const& _name);

/// The declared Solidity parameter types of a lifecycle route: the constructor's
/// for `__postInit`, `(bytes,uint64,uint64,bytes)` for
/// `__provisionChildProg`.
std::vector<solidity::frontend::Type const*> lifecycleParameterTypes(
	LifecycleRoute _route, solidity::frontend::FunctionDefinition const* _constructor);

/// `name(type,…)` as solc spells an external signature.
std::string lifecycleSignature(std::string const& _name,
	std::vector<solidity::frontend::Type const*> const& _parameters);

/// keccak256(signature)[0..4): the EVM profile's selector of the route.
std::vector<uint8_t> lifecycleSelector(LifecycleRoute _route,
	std::vector<solidity::frontend::Type const*> const& _parameters);

} // namespace puyasol::builder
