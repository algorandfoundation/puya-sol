#pragma once

/// @file Visit.h
/// Pre-order traversal of AWST expression graphs. The const walker is the
/// real one; the mutable overloads are a const_cast shim over it.

#include "awst/Node.h"

#include <functional>

namespace puyasol::awst
{

using ExpressionVisitor = std::function<void(Expression const&)>;
using MutableExpressionVisitor = std::function<void(Expression&)>;

/// Visit each distinct expression identity once, in pre-order. Shared children
/// are not revisited. Callbacks may edit fields but must not replace graph nodes.
void visitExpressions(Statement const& _statement, ExpressionVisitor const& _visitor);

/// Visit each distinct expression contained by `_method` once, in pre-order.
void visitExpressions(ContractMethod const& _method, ExpressionVisitor const& _visitor);

void visitExpressions(Statement& _statement, MutableExpressionVisitor const& _visitor);
void visitExpressions(ContractMethod& _method, MutableExpressionVisitor const& _visitor);

/// One node's direct expression children, in visiting order; a slot may be replaced.
void forEachChildSlot(Expression& _node, std::function<void(std::shared_ptr<Expression>&)> const& _slot);

/// One statement's direct child blocks, in visiting order: a bare block itself, the branches of an if,
/// the body of a loop (`_isLoopBody`), the cases and the default of a switch. A walker over the
/// statement containers is written on this.
void forEachChildBlock(Statement& _statement, std::function<void(Block&, bool _isLoopBody)> const& _block);

} // namespace puyasol::awst
