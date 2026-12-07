#pragma once

#include "builder/ast/SolExpression.h"

#include <libsolidity/ast/ASTForward.h>

namespace puyasol::builder
{

/// Variable/constant/state variable identifier resolution.
class SolIdentifier: public SolExpression
{
public:
	SolIdentifier(ContractContext& _ctx, solidity::frontend::Identifier const& _node);
	std::shared_ptr<awst::Expression> toAwst();

private:
	solidity::frontend::Identifier const& m_ident;
};

} // namespace puyasol::builder
