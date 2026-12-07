#pragma once

#include "builder/ast/SolStatement.h"

namespace puyasol::builder
{

class SolIfStatement: public SolStatement
{
public:
	SolIfStatement(BlockContext& _blk, solidity::frontend::IfStatement const& _node, awst::SourceLocation _loc)
		: SolStatement(_blk, std::move(_loc)), m_node(_node) {}
	std::vector<std::shared_ptr<awst::Statement>> toAwst() override;
private:
	solidity::frontend::IfStatement const& m_node;
};

class SolWhileStatement: public SolStatement
{
public:
	SolWhileStatement(BlockContext& _blk, solidity::frontend::WhileStatement const& _node, awst::SourceLocation _loc)
		: SolStatement(_blk, std::move(_loc)), m_node(_node) {}
	std::vector<std::shared_ptr<awst::Statement>> toAwst() override;
private:
	solidity::frontend::WhileStatement const& m_node;
};

class SolForStatement: public SolStatement
{
public:
	SolForStatement(BlockContext& _blk, solidity::frontend::ForStatement const& _node, awst::SourceLocation _loc)
		: SolStatement(_blk, std::move(_loc)), m_node(_node) {}
	std::vector<std::shared_ptr<awst::Statement>> toAwst() override;
private:
	solidity::frontend::ForStatement const& m_node;
};

/// `uint256 i [= <literal>]; while (i < bound) { ...; i++ | ++i | i += <literal> }`: the `for` rule's shape on a
/// declaration followed by a while loop whose body ends with the step, has no other write to `i`, no assembly and
/// no `continue` (which would skip the step), with `i` unused after the loop. Both statements are lowered: with a
/// uint64 counter when the bound carries a uint64, else as written. nullopt (not the shape) keeps both statements
/// to their own lowering.
std::optional<std::vector<std::shared_ptr<awst::Statement>>> tryNarrowedWhile(BlockContext& _blk,
	solidity::frontend::VariableDeclarationStatement const& _init, solidity::frontend::WhileStatement const& _loop,
	std::vector<solidity::frontend::Statement const*> const& _rest);

} // namespace puyasol::builder
