#include "builder/context/TranslationContext.h"
#include "builder/context/ContractContext.h"
#include "builder/solc/SourceAnalysis.h"
#include "awst/NameGen.h"
#include <libsolidity/ast/AST.h>
#include <algorithm>

namespace puyasol::builder
{

FunctionContext::FunctionContext(TranslationContext& _tr,
	solidity::frontend::FunctionDefinition const& function,
	std::vector<awst::SubroutineArgument> const& args,
	awst::WType const* _returnType)
	: FunctionContext(_tr, {}, _returnType)
{
	using solidity::frontend::VariableDeclaration;
	callableId = function.id();
	sourceFunction = &function;
	for (auto const& arg: args)
		params.emplace_back(arg.name, arg.wtype);
	auto& types = tr.typeMapper;
	auto const& plan = types.callBoundaryPlan(function);
	for (auto const& parameter: plan.parameters)
	{
		auto const& declaration = *parameter.declaration;
		switch (parameter.passing)
		{
		case RefParamPassing::SlotHandle:
			scope.bindings.slotStorageRefs.set(declaration.id(), awst::makeVarExpression(
				parameter.name, parameter.type, tr.makeLoc(declaration.location())));
			break;
		case RefParamPassing::BlobOffset:
			if (auto arg = std::find_if(args.begin(), args.end(), [&](auto const& arg) { return arg.name == parameter.name; });
				arg != args.end() && arg->wtype == awst::WType::uint64Type())
				scope.bindings.arenaAggregates.set(declaration.id(), parameter.name);
			break;
		case RefParamPassing::Value:
			// A parameter that passes the whole word holds it in its own variable.
			if (parameter.word && std::any_of(args.begin(), args.end(), [&](auto const& arg) {
					return arg.name == parameter.name && arg.wtype == awst::WType::biguintType(); }))
				scope.bindings.assemblyWords.set(declaration.id(), ScopeState::heldWord());
			break;
		}
	}
	for (auto const& result: function.returnParameters())
	{
		if (result->name().empty()) continue;
		if (result->referenceLocation() == VariableDeclaration::Location::Storage)
			scope.bindings.slotStorageRefs.set(result->id(), awst::makeVarExpression(
				result->name(), types.mapCarrier(*result), tr.makeLoc(result->location())));
		else if (types.program().memoryRepresentation.usesPointer(*result))
			scope.bindings.arenaAggregates.set(result->id(), awst::generatedName("__blobagg_off_") + std::to_string(result->id()));
	}
}

std::map<std::string, solidity::frontend::Type const*> FunctionContext::parameterSolTypes() const
{
	std::map<std::string, solidity::frontend::Type const*> result;
	if (sourceFunction)
		for (auto const& parameter: tr.typeMapper.callBoundaryPlan(*sourceFunction).parameters)
			result.emplace(parameter.name, parameter.declaration->type());
	return result;
}

std::vector<solidity::frontend::Type const*> FunctionContext::returnSolTypes() const
{
	std::vector<solidity::frontend::Type const*> result;
	if (sourceFunction)
		for (auto const& parameter: sourceFunction->returnParameters()) result.push_back(parameter->type());
	return result;
}

std::string const& ScopeState::heldWord()
{
	// No word variable is named this: each is this prefix followed by its declaration's name.
	static std::string const name = awst::generatedName("__asmword_");
	return name;
}

bool Context::isInConstructor() const
{
	return function && function->inConstructor;
}

int64_t Context::callableId() const
{
	return function ? function->callableId : 0;
}

void Context::bindMemory(solidity::frontend::VariableDeclaration const& declaration,
	std::shared_ptr<awst::Expression> offset, awst::SourceLocation const& loc,
	std::vector<std::shared_ptr<awst::Statement>>& out)
{
	solAssert(offset && offset->wtype == awst::WType::uint64Type(), "memory binding requires an offset");
	auto name = awst::generatedName("__blobagg_off_") + std::to_string(declaration.id());
	out.push_back(awst::makeAssignmentStatement(
		awst::makeVarExpression(name, awst::WType::uint64Type(), loc), std::move(offset), loc));
	bindings.arenaAggregates.set(declaration.id(), std::move(name));
}

std::string Context::awstVarName(solidity::frontend::VariableDeclaration const& _vd) const
{
	// Modifier-lowering remap wins (same modifier applied twice → unique per-instance
	// local names, keyed by decl id).
	if (auto const* remap = bindings.paramRemaps.find(_vd.id()))
		return remap->name;

	// Params/returns keep their bare name (unique in the fn, ABI-facing); locals and
	// catch params mangle to name~<declId> so shadows can't collide in the flat AWST
	// frame, nor with a parameter of any name: `~` is in no Solidity identifier
	// (awst::kGeneratedMark). Pure function of the decl — solc ids are globally unique.
	if (_vd.isCallableOrCatchParameter() && !_vd.isTryCatchParameter())
		return _vd.name();
	return _vd.name() + awst::kGeneratedMark + std::to_string(_vd.id());
}

} // namespace puyasol::builder
