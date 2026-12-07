/// @file SolcConstFold.cpp
/// See SolcConstFold.h — the one place builders get compile-time constants.

#include "builder/solc/SolcConstFold.h"
#include "builder/solc/SolcFacts.h"
#include "builder/solc/SolcTypes.h"

#include <libsolidity/analysis/ConstantEvaluator.h>
#include <libsolidity/ast/AST.h>
#include <libsolidity/ast/Types.h>
#include <libsolutil/Keccak256.h>

#include <functional>

namespace puyasol::builder
{

using namespace solidity::frontend;

/// Solc checks every intermediate in its operand type, including in unchecked
/// source. Overflow, effects and unsupported expressions fail speculatively;
/// normal lowering then retains the source's checked/wrapping semantics.
std::optional<solidity::bigint> SolcConstFold::integerValue(Expression const& _e)
{
	auto tv = ConstantEvaluator::tryEvaluate(_e);
	auto const* value = std::get_if<rational>(&tv.value());
	if (!value || value->denominator() != 1)
		return std::nullopt;
	if (auto const* type = typeAs<IntegerType>(_e.annotation().type);
		type && (value->numerator() < type->minValue() || value->numerator() > type->maxValue()))
		return std::nullopt;
	return value->numerator();
}

std::optional<solidity::u256> SolcConstFold::constantVarEvmWord(
	VariableDeclaration const& _varDecl)
{
	if (!_varDecl.isConstant() || !_varDecl.value())
		return std::nullopt;

	auto const* initExpr = _varDecl.value().get();

	// Let solc distinguish numeric and string literals (including text beginning
	// with "0x") and evaluate constant arithmetic before encoding the EVM word.
	auto evaluated = ConstantEvaluator::tryEvaluate(*initExpr);
	if (auto const* rat = std::get_if<rational>(&evaluated.value()))
	{
		if (rat->denominator() != 1)
			return std::nullopt;
		// bytesN declarations view their value left-aligned in the 32-byte word.
		auto const* fixedBytes = typeAs<FixedBytesType>(_varDecl.type());
		return solidity::u256(solidity::u256(rat->numerator()) << (fixedBytes ? (32 - fixedBytes->numBytes()) * 8 : 0));
	}
	if (auto const* text = std::get_if<std::string>(&evaluated.value()))
	{
		if (text->size() > 32)
			return std::nullopt;
		solidity::u256 word = 0;
		for (unsigned char byte: *text)
			word = (word << 8) | byte;
		return word << ((32 - text->size()) * 8);
	}

	// The evaluator does not handle bool/address literals. Their annotated solc
	// types already expose the literal's canonical value; do not parse spelling.
	if (auto const* literal = SolcFacts::expressionAs<Literal>(initExpr))
	{
		auto const* exprType = initExpr->annotation().type;
		if (typeAs<BoolType>(exprType)
			|| typeAs<AddressType>(exprType))
			return exprType->literalValue(literal);
	}

	// Solc accepted the implicit conversion at this reference. Non-numeric
	// constant chains preserve the canonical word: fixed-bytes widening pads on
	// the RIGHT, so the already left-aligned inner word must not be shifted again.
	if (auto const* refDecl = SolcFacts::referencedVariable(initExpr))
		return constantVarEvmWord(*refDecl);
	// keccak256 constants (ERC-1967/7201 slots) do not fold here: assembly can
	// only name literal-rooted constants.
	return std::nullopt;
}

std::optional<solidity::u256> SolcConstFold::constantAddress(Expression const& expression, bool _throughContracts)
{
	using solidity::bigint;
	using solidity::u256;
	if (!typeAs<AddressType>(expression.annotation().type)
		&& !(_throughContracts && typeAs<ContractType>(expression.annotation().type))) return std::nullopt;
	std::function<std::optional<bigint>(Expression const&)> value = [&](Expression const& input) -> std::optional<bigint> {
		auto const& source = SolcFacts::unparenthesized(input);
		if (auto const* literal = SolcFacts::expressionAs<Literal>(&source);
			literal && typeAs<AddressType>(source.annotation().type))
			return bigint(source.annotation().type->literalValue(literal));
		if (auto const* declaration = dynamic_cast<VariableDeclaration const*>(ASTNode::referencedDeclaration(source));
			declaration && declaration->isConstant() && declaration->value())
			return value(*declaration->value());
		if (auto const* call = SolcFacts::expressionAs<FunctionCall>(&source);
			call && *call->annotation().kind == FunctionCallKind::TypeConversion && call->arguments().size() == 1)
		{
			auto result = value(*call->arguments()[0]);
			if (!result) return std::nullopt;
			if (typeAs<AddressType>(source.annotation().type))
				return *result >= 0 && *result < (bigint(1) << 160) ? result : std::nullopt;
			if (_throughContracts && typeAs<ContractType>(source.annotation().type)) return result;
			if (auto const* integer = typeAs<IntegerType>(source.annotation().type))
				return *result >= integer->minValue() && *result <= integer->maxValue() ? result : std::nullopt;
			return std::nullopt;
		}
		return integerValue(source);
	};
	auto result = value(expression);
	return result && *result >= 0 && *result < (bigint(1) << 160)
		? std::optional<u256>(u256(*result)) : std::nullopt;
}

} // namespace puyasol::builder
