#include "builder/solc/CallPlan.h"
#include "builder/solc/SolcFacts.h"
#include "builder/solc/SolcTypes.h"

#include <libsolidity/ast/AST.h>

namespace puyasol::builder
{

CallPlan planCall(solidity::frontend::FunctionCall const& _call)
{
	using namespace solidity::frontend;
	CallPlan result;
	result.functionType = typeAs<FunctionType>(
		_call.expression().annotation().type);
	result.callee = &SolcFacts::functionExpression(_call.expression());
	if (!result.functionType)
		return result;

	auto kind = result.functionType->kind();

	if (auto const* member = SolcFacts::expressionAs<MemberAccess>(result.callee))
	{
		result.declaration = dynamic_cast<FunctionDefinition const*>(
			member->annotation().referencedDeclaration);

		result.isSelfCall = SolcFacts::isThis(member->expression());
		// Type-level inherited state pointers and function-valued struct fields
		// are data. Contract-instance members are getters/methods instead.
		auto const* baseType = member->expression().annotation().type;
		if (typeAs<TypeType>(baseType) || typeAs<StructType>(baseType))
			if (auto const* variable = dynamic_cast<VariableDeclaration const*>(
					member->annotation().referencedDeclaration);
				variable && typeAs<FunctionType>(variable->type()))
				result.isFunctionPointer = true;
	}
	else if (auto const* identifier = SolcFacts::expressionAs<Identifier>(result.callee))
	{
		result.declaration = dynamic_cast<FunctionDefinition const*>(
			identifier->annotation().referencedDeclaration);
		if (auto const* variable = SolcFacts::referencedVariable(result.callee);
			variable && typeAs<FunctionType>(variable->type()))
			result.isFunctionPointer = true;
	}
	else if (kind == FunctionType::Kind::Internal || kind == FunctionType::Kind::External)
		result.isFunctionPointer = true;

	return result;
}

} // namespace puyasol::builder
