#include "builder/router/LifecycleRoutes.h"
#include "builder/solc/SolcFacts.h"

#include <libsolidity/ast/AST.h>
#include <libsolidity/ast/TypeProvider.h>

namespace puyasol::builder
{

std::string lifecycleName(LifecycleRoute _route)
{
	static char const* const names[] = {"__postInit", "__provisionChildProg"};
	return names[static_cast<size_t>(_route)];
}

std::optional<LifecycleRoute> lifecycleRoute(std::string const& _name)
{
	for (auto route: {LifecycleRoute::PostInit, LifecycleRoute::ProvisionChildProg})
		if (_name == lifecycleName(route))
			return route;
	return std::nullopt;
}

std::vector<solidity::frontend::Type const*> lifecycleParameterTypes(
	LifecycleRoute _route, solidity::frontend::FunctionDefinition const* _constructor)
{
	using namespace solidity::frontend;
	std::vector<Type const*> types;
	if (_route == LifecycleRoute::PostInit && _constructor)
		for (auto const& parameter: _constructor->parameters())
			types.push_back(parameter->type());
	else if (_route == LifecycleRoute::ProvisionChildProg)
		types = {TypeProvider::bytesMemory(), TypeProvider::uint(64), TypeProvider::uint(64), TypeProvider::bytesMemory()};
	return types;
}

std::string lifecycleSignature(std::string const& _name,
	std::vector<solidity::frontend::Type const*> const& _parameters)
{
	std::string signature = _name + "(";
	for (size_t i = 0; i < _parameters.size(); ++i)
	{
		if (i) signature += ",";
		auto const* abiType = _parameters[i]->interfaceType(false).get();
		signature += (abiType ? abiType : _parameters[i])->signatureInExternalFunction(false);
	}
	return signature + ")";
}

std::vector<uint8_t> lifecycleSelector(LifecycleRoute _route,
	std::vector<solidity::frontend::Type const*> const& _parameters)
{
	return SolcFacts::externalSelector(lifecycleSignature(lifecycleName(_route), _parameters));
}

} // namespace puyasol::builder
