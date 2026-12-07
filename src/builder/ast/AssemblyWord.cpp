/// @file AssemblyWord.cpp
/// The Yul word of a value solc moves without cleaning (ProgramPlan::assemblyWords).

#include "builder/context/ContractContext.h"
#include "builder/context/TranslationContext.h"
#include "builder/abi/EvmValueCodec.h"
#include "builder/ast/calls/SolInternalCall.h"
#include "builder/calls/CallResolver.h"
#include "builder/solc/SolcFacts.h"
#include "builder/solc/SolcTypes.h"
#include "builder/types/ConversionPlan.h"
#include "builder/types/TypeCoercion.h"
#include "builder/types/TypeMapper.h"
#include "builder/yul/AssemblyBoundary.h"

#include <libsolidity/ast/AST.h>
#include <libsolidity/ast/Types.h>

#include <algorithm>
#include <functional>

namespace puyasol::builder
{

using namespace solidity::frontend;

namespace
{
bool internalCall(FunctionCall const& call)
{
	auto const* type = typeAs<FunctionType>(call.expression().annotation().type);
	return call.annotation().kind.set() && *call.annotation().kind == FunctionCallKind::FunctionCall
		&& type && type->kind() == FunctionType::Kind::Internal;
}
}

std::shared_ptr<awst::Expression> ContractContext::assemblyWord(Type const* _type, Expression const& _expression,
	awst::SourceLocation const& _loc, bool _raw)
{
	// A value solc cleans, or one of another type that solc converts to `_type` implicitly (an argument, an initial
	// or returned value, a branch), which cleans: its clean word. The value is first in the type's representation:
	// `new C()` builds an application, a contract-typed variable is an account.
	auto const clean = [&](Expression const& expression) {
		auto value = buildExpr(expression);
		value = *expression.annotation().type == *_type
			? TypeCoercion::coerceScalar(std::move(value), typeMapper.map(_type), _loc)
			: convertValue(expression.annotation().type, _type, typeMapper.map(_type), ConversionContext::Argument,
				std::move(value), _loc, &preEffects());
		return awst::makeAsBiguint(valueToEvmWord(typeMapper, _type, std::move(value), _loc), _loc);
	};
	std::function<std::shared_ptr<awst::Expression>(Expression const&)> lower;
	lower = [&](Expression const& value) -> std::shared_ptr<awst::Expression> {
		auto const& expression = SolcFacts::unparenthesized(value);
		if (!_raw || *expression.annotation().type != *_type) return clean(expression);
		if (auto const* declaration = SolcFacts::referencedVariable(&expression))
			if (auto name = assemblyWordName(scope(), *declaration); !name.empty())
				return awst::makeVarExpression(name, awst::WType::biguintType(), _loc);
		if (auto const* conditional = SolcFacts::expressionAs<Conditional>(&expression))
		{
			auto select = lowerSelect(*conditional, lower, _loc);
			return emitConditional(std::move(select.condition), std::move(select.whenTrue),
				std::move(select.whenFalse), awst::WType::biguintType(), _loc);
		}
		if (auto const* assignment = SolcFacts::expressionAs<Assignment>(&expression);
			assignment && assignment->assignmentOperator() == Token::Assign)
			if (auto const* declaration = SolcFacts::referencedVariable(&assignment->leftHandSide()))
				if (auto name = assemblyWordName(scope(), *declaration); !name.empty())
				{
					auto word = emitSequencedOperand({}, lower(assignment->rightHandSide()), true, _loc);
					queuePreEffect(awst::makeAssignmentStatement(
						awst::makeVarExpression(name, awst::WType::biguintType(), _loc), word, _loc));
					return word;
				}
		// A user-defined operator whose result crosses as the word, as an internal call's does.
		if (auto const* function = SolcFacts::userDefinedOperator(expression))
			if (auto const& elements = typeMapper.functionReturnPlan(*function).callerElements;
				!elements.empty() && elements.front().word)
			{
				if (auto const* binary = SolcFacts::expressionAs<BinaryOperation>(&expression))
					return CallResolver::buildOperatorCall(*this, *function,
						{&binary->leftExpression(), &binary->rightExpression()}, _loc, true);
				if (auto const* unary = SolcFacts::expressionAs<UnaryOperation>(&expression))
					return CallResolver::buildOperatorCall(*this, *function, {&unary->subExpression()}, _loc, true);
			}
		if (auto const* call = SolcFacts::expressionAs<FunctionCall>(&expression))
		{
			// A conversion to the type the value has moves its word, in both pipelines. One from another type is
			// lowered whole (clean below): via-IR cleans there; legacy leaves a narrowing conversion's bits, which
			// puya-sol clears (documented in evm/other-entries.md).
			if (call->annotation().kind.set() && *call->annotation().kind == FunctionCallKind::TypeConversion
				&& call->arguments().size() == 1 && *call->arguments().front()->annotation().type == *_type)
				return lower(*call->arguments().front());
			// An internal call whose result crosses as the word (ReturnWireElem::word).
			if (internalCall(*call))
				if (auto const words = SolInternalCall::wordResults(*this, *call); words.size() == 1 && words.front())
					return SolInternalCall(*this, *call).toWordsAwst();
		}
		return clean(expression);
	};
	return lower(_expression);
}

std::shared_ptr<awst::Expression> ContractContext::assemblyWordResults(FunctionCall const& _call,
	std::vector<VariableDeclaration const*> const& _bindings)
{
	if (!internalCall(_call)) return nullptr;
	auto const& results = typeAs<FunctionType>(_call.expression().annotation().type)->returnParameterTypes();
	auto const words = SolInternalCall::wordResults(*this, _call);
	// A binding that keeps the word of a result that crosses as one.
	auto const keeps = [&](size_t i) {
		auto const* binding = i < _bindings.size() ? _bindings[i] : nullptr;
		return i < words.size() && words[i] && binding && scope().bindings.assemblyWords.find(binding->id())
			&& *binding->type() == *results[i];
	};
	bool kept = false;
	for (size_t i = 0; i < results.size(); ++i) kept |= keeps(i);
	if (results.size() < 2 || !kept) return nullptr;
	auto const loc = makeLoc(_call.location());
	auto& out = preEffects();
	auto items = awst::tupleItems(SolInternalCall(*this, _call).toWordsAwst(SolInternalCall::hasReferenceReturns(_call,
		typeMapper)), loc, &out);
	std::vector<std::shared_ptr<awst::Expression>> values;
	for (size_t i = 0; i < items.size(); ++i)
		values.push_back(keeps(i) ? asAssemblyScalarCopy(std::move(items[i]), loc)
			: convertAssemblyWords(typeMapper, {results[i]}, {i < words.size() && words[i]}, {}, std::move(items[i]),
				loc, out));
	return typeMapper.makeTuple(std::move(values), loc);
}

} // namespace puyasol::builder
