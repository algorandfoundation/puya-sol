#include "builder/ast/SolExpression.h"
#include "builder/types/TypeMapper.h"
#include "builder/types/ConversionPlan.h"
#include "builder/storage/slot/EvmSlotLowering.h"
#include "builder/solc/SolcTypes.h"

// Uses solc AST/Type definitions directly; the hub headers only
// forward-declare them.
#include <libsolidity/ast/AST.h>
#include <libsolidity/ast/Types.h>

namespace puyasol::builder
{

SolExpression::SolExpression(
	ContractContext& _ctx,
	solidity::frontend::Expression const& _node)
	: m_ctx(_ctx),
	  m_scope(_ctx.scope()),
	  m_node(_node),
	  m_solType(_node.annotation().type),
	  m_wtype(_ctx.typeMapper.mapCarrier(_node.annotation().type)),
	  m_loc(_ctx.makeLoc(_node.location()))
{
}

std::shared_ptr<awst::Expression> SolExpression::buildConstantValue(
	solidity::frontend::VariableDeclaration const& declaration)
{
	auto const& initializer = *declaration.value();
	return convertValue(initializer.annotation().type, declaration.type(), m_ctx.typeMapper.map(declaration.type()),
		ConversionContext::Initialization, m_ctx.buildExpr(initializer), m_loc, &m_ctx.preEffects());
}

std::shared_ptr<awst::Expression> SolExpression::lowerConditional(solidity::frontend::Conditional const& _conditional)
{
	auto const* solType = _conditional.annotation().type;
	auto const* wtype = m_ctx.typeMapper.map(solType);
	// Each branch owns its lowering, materialization and conversion (per
	// component for a tuple: `return c ? (p, 1) : (q, 2)` with storage locals).
	auto select = m_ctx.lowerSelect(_conditional, [&](solidity::frontend::Expression const& expression) {
		auto value = m_ctx.buildExpr(expression);
		auto const* sourceType = expression.annotation().type;
		// TypeChecker::visit(Conditional) combines mobile types. A literal
		// becomes string memory here even for non-UTF8 bytes; this is not
		// the ordinary implicit literal-to-string assignment rule.
		if (typeAs<solidity::frontend::StringLiteralType>(sourceType))
			sourceType = sourceType->mobileType();
		return EvmSlotLowering::convertOperand(m_ctx, m_scope, std::move(value), sourceType, solType, wtype,
			ConversionContext::Initialization, m_loc);
	}, m_loc);

	return m_ctx.emitConditional(std::move(select.condition), std::move(select.whenTrue),
		std::move(select.whenFalse), wtype, m_loc);
}

} // namespace puyasol::builder
