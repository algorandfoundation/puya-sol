/// @file SolUnaryOperation.cpp — unary operation translation.

#include "builder/types/IntCoercion.h"
#include "builder/ast/exprs/SolUnaryOperation.h"
#include "builder/ast/ResolvedLValue.h"
#include "builder/ast/values/SolValueBuilders.h"
#include "builder/avm/BuilderOps.h"
#include "builder/ast/values/AssignmentHelper.h"
#include "builder/avm/BigUIntMathHelpers.h"
#include "builder/types/TypeMapper.h"
#include "builder/calls/CallResolver.h"
#include "builder/solc/SolcTypes.h"

#include <libsolidity/ast/AST.h>
#include <stdexcept>

namespace puyasol::builder
{

using namespace solidity::frontend;
using Token = solidity::frontend::Token;

SolUnaryOperation::SolUnaryOperation(
	ContractContext& _ctx, UnaryOperation const& _node)
	: SolExpression(_ctx, _node), m_unaryOp(_node)
{
}

std::shared_ptr<awst::Expression> SolUnaryOperation::toAwst()
{
	if (auto const* function = *m_unaryOp.annotation().userDefinedFunction)
		return CallResolver::buildOperatorCall(m_ctx, *function,
			{&m_unaryOp.subExpression()}, m_loc);

	// The canonical constant path: solc folded the WHOLE
	// expression (non-fractional rational annotation, e.g. `-2`, `~5`) → emit
	// its value directly; never fold built AWST downstream. Runtime-typed
	// expressions (incl. AWST-constant operands like a lowered type(intN).min)
	// take the full checked paths below.
	if (auto folded = builder::IntCoercion::foldAnnotated(m_unaryOp, m_ctx.typeMapper, m_loc))
		return folded;
	// intN-typed constant expression (e.g. `-M` over a constant variable) —
	// foldTyped's in-range guard keeps `-intN.min` on the checked path.
	if (auto folded = builder::IntCoercion::foldTyped(m_unaryOp, m_loc))
		return folded;

	auto const op = m_unaryOp.getOperator();
	bool const modifies = op == Token::Inc || op == Token::Dec || op == Token::Delete;
	// Addressed destinations are resolved by the shared lvalue, not first read
	// as expressions and then resolved again for the write.
	auto resolution = modifies ? ResolvedLValue::classify(m_ctx, m_unaryOp.subExpression()) : ResolvedLValue::Resolution{};
	auto operand = resolution.isAddressed()
		? nullptr : m_ctx.buildExpr(m_unaryOp.subExpression());
	// Try value builder dispatch for Not/Sub/BitNot
	if (op == Token::Not || op == Token::Sub || op == Token::BitNot)
	{
		// Checked negate references the operand in the overflow assert AND
		// the negation (verified: -g() ran g 3×); biguint ~ references it
		// in len + extract. Pin once — the same wrapped node also feeds the
		// fixed-bytes complement fallback below. Inc/Dec/
		// Delete never enter this block (their operand must stay an
		// lvalue-shaped tree).
		operand = awst::makeEvalOnce(std::move(operand), m_loc);
		if (auto result = unaryOperation(m_ctx, m_unaryOp.subExpression().annotation().type, operand, op, m_loc))
			return result;
	}

	switch (m_unaryOp.getOperator())
	{
	case Token::BitNot:
		// Integer/bool operations are owned by their registered value builders.
		// Fixed bytes have a bytewise complement, without integer width conversion.
		solAssert(typeAs<FixedBytesType>(m_unaryOp.subExpression().annotation().type),
			"bitwise complement reached the fixed-bytes path with another type");
		return awst::makeBitInvert(operand, operand->wtype, m_loc);
	case Token::Not:
	case Token::Sub:
		throw std::logic_error("Missing sol-eb unary operation for solc-checked type");
	case Token::Inc:
	case Token::Dec:
	{
		ResolvedLValue target(m_ctx, m_unaryOp.subExpression(), m_loc, std::move(resolution), std::move(operand));
		auto old = m_ctx.emitSequencedOperand({}, target.read(), true, m_loc);
		// `x++` is `x + 1` at x's type: the same checked/unchecked arithmetic as `x += 1`.
		auto const* type = m_unaryOp.subExpression().annotation().type;
		auto value = AssignmentHelper::computeCompound(m_ctx,
			m_unaryOp.getOperator() == Token::Inc ? Token::AssignAdd : Token::AssignSub, type, old,
			type, awst::makeIntegerConstant("1", m_loc, old->wtype), m_loc);
		auto assigned = target.write(std::move(value));
		return m_unaryOp.isPrefixOperation() ? assigned : old;
	}
	case Token::Delete:
		ResolvedLValue(m_ctx, m_unaryOp.subExpression(), m_loc, std::move(resolution), std::move(operand)).clear();
		return awst::makeVoidConstant(m_loc);
	default:            return operand;
	}
}

} // namespace puyasol::builder
