#include "builder/abi/SelectorSemantics.h"
#include "builder/abi/CallBoundary.h"
#include "builder/router/ConstructorWirePlan.h"
#include "builder/types/TypeMapper.h"
#include "builder/types/TypeCoercion.h"
#include "builder/types/SolIntType.h"
#include "builder/abi/AbiValidation.h"
#include "builder/router/LifecycleRoutes.h"
#include <stdexcept>
#include "builder/solc/SolcTypes.h"
#include <libsolidity/ast/AST.h>

namespace puyasol::builder
{

ConstructorWirePlan::ConstructorWirePlan(TypeMapper& types,
	solidity::frontend::FunctionDefinition const* constructor)
	: m_types(types)
{
	if (!constructor) return;
	for (auto const& declaration: constructor->parameters())
	{
		CallParameterPlan parameter;
		parameter.declaration = declaration.get();
		parameter.name = declaration->name().empty()
			? awst::generatedName("param") + std::to_string(parameters.size()) : declaration->name();
		parameter.type = types.map(declaration->type());
		setAbiWireType(parameter, types, declaration->type());
		parameters.push_back(std::move(parameter));
	}
}

std::string ConstructorWirePlan::postInitSignature() const
{
	std::vector<awst::WType const*> types;
	for (auto const& parameter: parameters)
		types.push_back(parameter.wireType);
	return buildArc4Selector(lifecycleName(LifecycleRoute::PostInit), types, {});
}

ConstructorWirePlan::Expr ConstructorWirePlan::encode(
	size_t index, Expr value, awst::SourceLocation const& loc) const
{
	auto const& parameter = parameters.at(index);
	if (parameter.type == awst::WType::uint64Type())
	{
		// The child decodes the 64-bit sign extension; arithmetic leaves any residue.
		auto const* type = parameter.declaration->type();
		if (auto integer = SolIntType::fromSol(type); integer && integer->isSigned)
			value = IntCoercion::convertInteger(std::move(value), type, type, parameter.type, loc, true);
		return awst::makeItob(std::move(value), loc);
	}
	value = encodeArgument(parameter, std::move(value), loc);
	auto const* encodedType = m_types.mapToARC4Type(parameter.wireType);
	if (!awst::structurallyEquivalent(value->wtype, encodedType))
		value = awst::makeARC4Encode(std::move(value), encodedType, loc);
	return awst::makeAsBytes(std::move(value), loc);
}

awst::WType const* ConstructorWirePlan::arc4Type(size_t index) const
{
	return m_types.mapToARC4Type(parameters.at(index).wireType);
}

ConstructorWirePlan::Expr ConstructorWirePlan::decodeParameter(
	size_t index, Expr wire, awst::SourceLocation const& loc, Statements& out) const
{
	auto const& parameter = parameters.at(index);
	// The same entry checks as a method's arguments, on the wire value.
	if (auto const* var = dynamic_cast<awst::VarExpression const*>(wire.get()))
		appendArc4Validation(m_types, parameter.declaration->type(),
			awst::makeVarExpression(var->name, var->wtype, loc), loc, out);
	else throw std::logic_error("constructor argument is not a wire variable");
	return awst::structurallyEquivalent(wire->wtype, parameter.type) ? wire : decodeArgument(parameter, std::move(wire), loc);
}

} // namespace puyasol::builder
