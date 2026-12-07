#pragma once

#include "builder/ast/SolExpression.h"

#include <libsolidity/ast/ASTForward.h>

namespace puyasol::builder
{

/// Unary operations: !, ~, -, ++, --, delete.
/// Delegates to the value builders (ast/values) for Not/Sub/BitNot; handles inc/dec/delete inline.
class SolUnaryOperation: public SolExpression
{
public:
	SolUnaryOperation(ContractContext& _ctx, solidity::frontend::UnaryOperation const& _node);
	std::shared_ptr<awst::Expression> toAwst();

private:
	solidity::frontend::UnaryOperation const& m_unaryOp;
};

} // namespace puyasol::builder
