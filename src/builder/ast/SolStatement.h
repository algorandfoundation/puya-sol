#pragma once

/// @file SolStatement.h
/// Base class for Solidity statement wrappers + buildStatement/buildBlock entry points.
///
/// Wrappers take a BlockContext& (enclosing loop, placeholder factory, etc.).
/// Expression children compose through m_blk.builderCtx().buildExpr(...).

#include "awst/Node.h"
#include "builder/context/TranslationContext.h"

#include <libsolidity/ast/ASTForward.h>
#include "builder/solc/SolcFwd.h"

#include <memory>
#include <vector>

namespace puyasol::builder
{

/// Base class for Solidity statement wrappers.
class SolStatement
{
public:
	virtual ~SolStatement() = default;

	/// Translate this statement to AWST. May expand to multiple AWST
	/// statements (e.g., when pre/post-pending statements are flushed).
	virtual std::vector<std::shared_ptr<awst::Statement>> toAwst() = 0;

protected:
	SolStatement(BlockContext& _blk, awst::SourceLocation _loc)
		: m_blk(_blk), m_loc(std::move(_loc)) {}

	BlockContext& m_blk;
	awst::SourceLocation m_loc;
};

/// Build a single Solidity statement, possibly producing multiple AWST
/// statements (e.g., pending statement flushes).
std::vector<std::shared_ptr<awst::Statement>> buildStatementMulti(
	BlockContext& _blk,
	solidity::frontend::Statement const& _stmt);

/// Convenience: build one statement, wrapping multi-result into a Block.
std::shared_ptr<awst::Statement> buildStatement(
	BlockContext& _blk,
	solidity::frontend::Statement const& _stmt);

/// Lower the first `_count` of a block's statements into `_out`, in order, until one always terminates (false
/// then). `uint256 i = ...; while (i < bound) { ...; i++; }` among them is one loop with a uint64 counter where the
/// rule holds (tryNarrowedWhile).
bool appendStatements(BlockContext& _blk,
	std::vector<solidity::frontend::ASTPointer<solidity::frontend::Statement>> const& _statements, size_t _count,
	std::vector<std::shared_ptr<awst::Statement>>& _out);

/// Append the non-null `_statements` to `_out` up to the first that always
/// terminates; false once one did.
bool appendUntilTerminated(std::vector<std::shared_ptr<awst::Statement>>& _out,
	std::vector<std::shared_ptr<awst::Statement>> _statements);

/// Build a block or brace-less body in a child scope. Stop translating source
/// statements once the emitted AWST guarantees no fallthrough.
std::shared_ptr<awst::Block> buildBlock(
	BlockContext const& _parent,
	solidity::frontend::Statement const& _body);

} // namespace puyasol::builder
