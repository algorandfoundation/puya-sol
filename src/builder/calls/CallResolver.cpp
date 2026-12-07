/// @file CallResolver.cpp
/// Resolves function call targets from Solidity AST nodes.

#include "builder/calls/CallResolver.h"
#include "builder/calls/Arc4Stdlib.h"
#include "builder/abi/EvmValueCodec.h"
#include "builder/solc/FunctionNames.h"
#include "builder/solc/SolcFacts.h"
#include "builder/types/ConversionPlan.h"
#include "builder/types/TypeMapper.h"
#include "builder/solc/SourceAnalysis.h"
#include "builder/solc/SolcTypes.h"
#include "Logger.h"

#include <algorithm>

namespace puyasol::builder
{

std::shared_ptr<awst::Expression> CallResolver::buildOperatorCall(
	ContractContext& _ctx,
	solidity::frontend::FunctionDefinition const& _function,
	std::initializer_list<solidity::frontend::Expression const*> _operands,
	awst::SourceLocation const& _loc, bool _resultWord)
{
	auto target = libraryOrFreeTarget(_ctx, _function);
	if (!target)
	{
		Logger::instance().error("unresolved user-defined operator function", _loc);
		return nullptr;
	}
	// The function's internal convention, as for any internal call: a free function takes and returns its
	// carriers, a parameter or result that passes the whole Yul word a biguint (CallParameterPlan::word,
	// ReturnWireElem::word).
	auto const& boundary = _ctx.typeMapper.callBoundaryPlan(_function);
	auto const& returns = _ctx.typeMapper.functionReturnPlan(_function);
	auto call = awst::makeSubroutineCall(std::move(*target), returns.callerType, _loc);
	size_t index = 0;
	for (auto const* operand: _operands)
	{
		auto const& parameter = *_function.parameters().at(index);
		bool const word = index < boundary.parameters.size() && boundary.parameters[index].word;
		auto lowered = _ctx.lowerOperand([&]() -> std::shared_ptr<awst::Expression> {
			// solc moves the operand into the parameter as it is.
			if (word) return _ctx.assemblyWord(parameter.type(), *operand, _loc);
			return convertValue(operand->annotation().type, parameter.type(), _ctx.typeMapper.map(parameter.type()),
				ConversionContext::Argument, _ctx.buildExpr(*operand), _loc);
		});
		// Each operand is taken where it is evaluated, left to right in both pipelines.
		// Operators only take value types, so this cannot break reference aliases.
		auto value = _ctx.takeOperand(std::move(lowered), _loc);
		awst::pushCallArg(call->args,
			parameter.name().empty() ? awst::generatedName("param") + std::to_string(index) : parameter.name(),
			std::move(value));
		++index;
	}
	// A result returned as the whole word stays it where `_resultWord` asks; a Solidity use cleans it.
	if (_resultWord) return call;
	std::vector<bool> words;
	for (auto const& element: returns.callerElements) words.push_back(element.word);
	return convertAssemblyWords(_ctx.typeMapper, {_function.returnParameters().front()->type()}, words, {},
		std::move(call), _loc, _ctx.preEffects());
}

std::optional<awst::InstanceMethodTarget> CallResolver::libraryOrFreeTarget(ContractContext& _ctx,
	solidity::frontend::FunctionDefinition const& _funcDef)
{
	// A free or library function is a method of the contract, keyed by solc
	// declaration identity.
	// An ARC-4 facade function or an AVM intrinsic has no method: it is lowered
	// at a call that names it through its library.
	if (auto const hostBound = _ctx.internalizedFunctionNames.find(_funcDef.id());
		hostBound != _ctx.internalizedFunctionNames.end())
		return awst::InstanceMethodTarget{hostBound->second};
	return std::nullopt;
}

std::string CallResolver::resolveMethodName(
	ContractContext& _ctx,
	solidity::frontend::FunctionDefinition const& _func)
{
	return methodName(_func, _ctx.overloadedNames.count(_func.name()) > 0);
}

bool CallResolver::needsPrivateCarrier(
	ContractContext& _ctx,
	solidity::frontend::FunctionDefinition const& _func)
{
	if (!_func.isPartOfExternalInterface())
		return false;
	auto const& plan = _ctx.typeMapper.callBoundaryPlan(_func);
	auto const& returns = _ctx.typeMapper.functionReturnPlan(_func);
	// Internal calls pass and return what the ABI entry does not: a memory offset, calldata coordinates, a whole
	// Yul word.
	if (plan.calldataFrame || !plan.blobParams.empty() || returns.internalType != returns.nativeType
		|| std::any_of(plan.parameters.begin(), plan.parameters.end(),
			[](auto const& parameter) { return parameter.word; }))
		return true;
	// ARC4 non-payable entry: the guard lives in the ABI entry alone, so the
	// body is the carrier whatever calls it (a payable function, an initializer,
	// nothing); the backend inlines a carrier only its entry calls.
	auto const* contract = _func.annotation().contract;
	return _ctx.typeMapper.profile().contractAbi != ContractAbi::Evm
		&& !_func.isPayable() && !_func.isReceive() && !_func.isFallback()
		&& contract && !contract->isLibrary();
}

std::string CallResolver::baseImplementationName(
	ContractContext& _ctx,
	solidity::frontend::FunctionDefinition const& _func)
{
	solAssert(_func.isImplemented(), "Unimplemented solc base target");
	if (_ctx.baseImplementationIds.insert(_func.id()).second)
		_ctx.pendingBaseImplementations.push_back(&_func);
	return _func.name() + "__impl_" + std::to_string(_func.id());
}

bool CallResolver::loweredAtCall(
	SourceAnalysis const& _analysis, solidity::frontend::FunctionDefinition const& _function)
{
	return Arc4Stdlib::isFacadeFunction(_function) || _analysis.avmIntrinsics.contains(_function.id());
}

std::optional<ResolvedCall> CallResolver::resolveFunction(
	ContractContext& _ctx,
	solidity::frontend::Expression const& _expression)
{
	using namespace solidity::frontend;
	auto const& expression = SolcFacts::functionExpression(_expression);
	auto const* function = SolcFacts::resolveFunction(expression, &_ctx.currentContract);
	if (!function)
		return std::nullopt;

	ResolvedCall result;
	result.funcDef = function;
	if (auto target = libraryOrFreeTarget(_ctx, *function))
	{
		result.target = std::move(*target);
		return result;
	}

	// Type-level contract members are super.f or explicit Base.f. The solc
	// declaration is already concrete, so give it an internal copy even if its
	// public entrypoint is overridden or carries ABI-boundary checks.
	if (auto const* member = SolcFacts::expressionAs<MemberAccess>(&expression))
	{
		if (auto const* type = typeAs<TypeType>(member->expression().annotation().type);
			type && typeAs<ContractType>(type->actualType()))
		{
			result.target = awst::InstanceMethodTarget{baseImplementationName(_ctx, *function)};
			return result;
		}
	}
	result.target = awst::InstanceMethodTarget{resolveMethodName(_ctx, *function)};
	return result;
}

} // namespace puyasol::builder
