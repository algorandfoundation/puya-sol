#pragma once

#include "builder/context/TranslationContext.h"
#include "builder/context/ContractContext.h"
#include "awst/Node.h"

#include <libsolidity/ast/ASTForward.h>
#include "builder/solc/SolcFwd.h"

#include <memory>

namespace puyasol::builder
{

/// What every Solidity expression lowering starts from: the node, solc's type
/// annotation, the AWST carrier type and the location. A construct with state
/// of its own (an assignment, a reference, a call that plans its operands)
/// derives from it; the leaf constructs are lowering functions on it or on
/// SolMemberAccess / SolFunctionCall.
///
/// Dispatch: lowerFunctionCall/lowerMemberAccess pick the lowering from
/// FunctionCallKind, FunctionType::Kind, and Type::Category.
class SolExpression
{
public:
	SolExpression(
		ContractContext& _ctx,
		solidity::frontend::Expression const& _node);

	/// Number, bool, string, and hex literal expressions.
	std::shared_ptr<awst::Expression> lowerLiteral(solidity::frontend::Literal const& _literal);

	/// Ternary conditional: a ? b : c.
	std::shared_ptr<awst::Expression> lowerConditional(solidity::frontend::Conditional const& _conditional);

protected:
	ContractContext& m_ctx;
	/// Scope active when this visitor was created (from m_ctx.currentScope).
	/// Prefer m_scope.findX/setX over the m_ctx bridge.
	Context& m_scope;
	solidity::frontend::Expression const& m_node;
	/// The Solidity type of this expression (from annotation).
	solidity::frontend::Type const* m_solType;
	/// The AWST target type (TypeMapper::mapCarrier: a storage-located
	/// expression is carried by its slot handle).
	awst::WType const* m_wtype;
	awst::SourceLocation m_loc;

	/// Inline a constant in its declared Solidity type, for bare and qualified access.
	std::shared_ptr<awst::Expression> buildConstantValue(
		solidity::frontend::VariableDeclaration const& _declaration);
};

/// Build a Solidity expression into AWST by dispatching to the class of its construct.
/// Dispatch is a solc ASTConstVisitor with one handler class per construct.
std::shared_ptr<awst::Expression> buildExpression(
	ContractContext& _ctx,
	solidity::frontend::Expression const& _expr);

/// The lowering of a FunctionCall node, picked from FunctionCallKind,
/// FunctionType::Kind and Type::Category; a call kind that is not handled is
/// reported and lowers to a void constant.
std::shared_ptr<awst::Expression> lowerFunctionCall(ContractContext& _ctx,
	solidity::frontend::FunctionCall const& _node);

/// The lowering of a MemberAccess node; nullptr when the construct has no
/// runtime value (the dispatcher diagnoses what remains).
std::shared_ptr<awst::Expression> lowerMemberAccess(ContractContext& _ctx,
	solidity::frontend::MemberAccess const& _node);

} // namespace puyasol::builder
