/// @file SolBinaryOperation.cpp — binary operation translation.

#include "builder/types/IntCoercion.h"
#include "builder/types/TypeCoercion.h"
#include "builder/types/ConversionPlan.h"
#include "builder/ast/exprs/SolBinaryOperation.h"
#include "builder/ast/values/SolValueBuilders.h"
#include "builder/avm/BuilderOps.h"
#include "builder/types/TypeMapper.h"
#include "Logger.h"

#include <libsolidity/ast/AST.h>

#include "builder/calls/CallResolver.h"
#include "builder/solc/SolcTypes.h"

namespace puyasol::builder
{


using namespace solidity::frontend;
using Token = solidity::frontend::Token;

SolBinaryOperation::SolBinaryOperation(
	ContractContext& _ctx,
	BinaryOperation const& _node)
	: SolExpression(_ctx, _node), m_binOp(_node)
{
}

std::shared_ptr<awst::Expression> SolBinaryOperation::trySolShortCircuit()
{
	auto op = m_binOp.getOperator();
	if (op != Token::And && op != Token::Or)
		return nullptr;

	// The left operand is evaluated first and always: it is taken before the right one is built
	// (`bump(s) > 0 && s.f == 6`: the right side reads s.f as the call left it).
	auto left = m_ctx.takeOperand(m_ctx.lower(m_binOp.leftExpression()), m_loc);

	// Build the RHS, capturing any side effects it pushes (a checked op's overflow/zero assert, a
	// `**` square-and-multiply loop, a nested short-circuit, a call's write-back). They must run
	// ONLY when the RHS is evaluated, else `b != 0 && a / b > x` divides by zero when b == 0
	// (EVM short-circuits). lowerOperand owns the explicit effect capture.
	auto rhs = m_ctx.lower(m_binOp.rightExpression());
	if (rhs.effects.empty())
		return awst::makeBoolBinOp(std::move(left), op == Token::And ? awst::BinaryBooleanOperator::And
			: awst::BinaryBooleanOperator::Or, std::move(rhs.value), m_loc);
	ContractContext::LoweredExpression skipped{awst::makeBoolConstant(op == Token::Or, m_loc), {}};
	return op == Token::And
		? m_ctx.emitConditional(std::move(left), std::move(rhs), std::move(skipped),
			awst::WType::boolType(), m_loc)
		: m_ctx.emitConditional(std::move(left), std::move(skipped), std::move(rhs),
			awst::WType::boolType(), m_loc);
}

std::shared_ptr<awst::Expression> SolBinaryOperation::trySolEbDispatch(
	std::shared_ptr<awst::Expression> left,
	std::shared_ptr<awst::Expression> right)
{
	auto const op = m_binOp.getOperator();
	auto const comparison = comparisonOpFor(op);
	auto const binary = binaryOpFor(op);
	if (!comparison && !binary) return nullptr;
	auto const* leftType = m_binOp.leftExpression().annotation().type;
	auto const* rightType = m_binOp.rightExpression().annotation().type;
	auto const* common = m_binOp.annotation().commonType;
	bool const independentRight = op == Token::Exp || TokenTraits::isShiftOp(op);

	// Solc supplies the operation's common type. Shifts and exponentiation
	// convert only the base to it: their RHS keeps its own mobile type.
	if (typeAs<IntegerType>(common))
	{
		auto convert = [&](auto& value, Type const*& type, Type const* destination) {
			IntCoercion::assertImplicitlyConvertible(type, destination, m_loc, "binop common-type");
			if (type != destination)
				value = IntCoercion::coerceToCommonInt(
					std::move(value), type, m_ctx.typeMapper.map(destination), m_loc);
			type = destination;
		};
		convert(left, leftType, common);
		if (independentRight) rightType = ownTypedRightOperand(m_ctx, common, rightType, right, m_loc);
		else convert(right, rightType, common);
	}
	else if (typeAs<FixedBytesType>(common))
	{
		leftType = common;
		if (independentRight) rightType = ownTypedRightOperand(m_ctx, common, rightType, right, m_loc);
		else if (typeAs<StringLiteralType>(rightType) || typeAs<RationalNumberType>(rightType))
		{
			// A literal RHS has no operators of its own: convert it (a string keeps
			// bytesN's right padding); the bytesN operations handle other bytes widths.
			right = convertValue(rightType, common, m_ctx.typeMapper.map(common),
				ConversionContext::Argument, std::move(right), m_loc, &m_ctx.preEffects());
			rightType = common;
		}
	}

	return comparison
		? compareValues(m_ctx, leftType, std::move(left), rightType, std::move(right), *comparison, m_loc)
		: binaryOperation(m_ctx, leftType, std::move(left), rightType, std::move(right), *binary, m_loc);
}

std::shared_ptr<awst::Expression> SolBinaryOperation::toAwst()
{
	// 1. User-defined operator overloading
	if (auto const* userFunc = *m_binOp.annotation().userDefinedFunction)
		if (auto result = CallResolver::buildOperatorCall(m_ctx, *userFunc,
				{&m_binOp.leftExpression(), &m_binOp.rightExpression()}, m_loc))
			return result;

	// 2. Constant folding: solc folded the whole op, or an intN-typed constant
	// expression under foldTyped's every-node-in-range guard (no swallowed wraps).
	if (auto folded = builder::IntCoercion::foldAnnotated(m_binOp, m_ctx.typeMapper, m_loc)) return folded;
	if (auto folded = builder::IntCoercion::foldTyped(m_binOp, m_loc)) return folded;

	// 2b. Short-circuit && / || whose RHS has side effects: gate them behind the condition.
	if (auto result = trySolShortCircuit())
		return result;

	// 3. The operands, each taken where it is evaluated (ContractContext::takeOperand), in the order of the
	// selected pipeline. solc's IR generator visits the left operand first; its legacy ExpressionCompiler the
	// right one (visit(BinaryOperation)): `x + (x = 2)` with x = 1 is 3 under via-IR and 4 under legacy.
	std::shared_ptr<awst::Expression> left, right;
	auto const takeLeft = [&] { left = m_ctx.takeOperand(m_ctx.lower(m_binOp.leftExpression()), m_loc); };
	auto const takeRight = [&] { right = m_ctx.takeOperand(m_ctx.lower(m_binOp.rightExpression()), m_loc); };
	if (m_ctx.viaIRSequencing())
	{
		takeLeft();
		takeRight();
	}
	else
	{
		takeRight();
		takeLeft();
	}
	// 4. Typed operation dispatch: an eb builder owns every built-in operator.
	if (auto result = trySolEbDispatch(left, right))
		return result;
	Logger::instance().error(std::string("internal: no builder for binary operator ")
		+ TokenTraits::toString(m_binOp.getOperator()), m_loc);
	return left;
}


} // namespace puyasol::builder
