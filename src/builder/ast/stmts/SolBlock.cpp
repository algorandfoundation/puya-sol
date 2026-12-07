/// @file SolBlock.cpp
/// Block statement and SolStatementVisitor — central statement dispatcher.

#include "builder/ast/SolStatement.h"
#include "awst/Termination.h"
#include "builder/ast/stmts/SolExpressionStatement.h"
#include "builder/ast/stmts/SolControlFlow.h"
#include "builder/ast/stmts/SolEmitStatement.h"
#include "builder/ast/stmts/SolVariableDeclaration.h"
#include "builder/ast/stmts/SolInlineAssembly.h"
#include "builder/yul/AssemblyBoundary.h"
#include "builder/avm/EvmFeaturePolicy.h"
#include "builder/abi/CallBoundary.h"
#include "builder/context/ContractContext.h"
#include "builder/types/TypeMapper.h"
#include "builder/solc/SolcTypes.h"
#include "Logger.h"

#include <libsolidity/ast/AST.h>
#include <libsolidity/ast/ASTVisitor.h>
#include <libsolutil/Assertions.h>

namespace puyasol::builder
{

using namespace solidity::frontend;

namespace
{

/// Translates Solidity statements into AWST. Holds the BlockContext
/// (enclosing loop, modifier placeholder factory, effective unchecked flag).
/// Handlers own child lowering; returning false disables solc's child walk.
class SolStatementVisitor: public ASTConstVisitor
{
public:
	explicit SolStatementVisitor(BlockContext& _blk): m_blk(_blk) {}

	using ResultT = std::vector<std::shared_ptr<awst::Statement>>;

	ResultT build(Statement const& _n)
	{
		_n.accept(*this);
		return std::move(m_result);
	}

	/// Each construct lowers through its own handler class.
	template<class H, class N>
	bool lowerWith(N const& _n)
	{
		m_result = H(m_blk, _n, locOf(_n)).toAwst();
		return false;
	}

	bool visit(ExpressionStatement const& _n) override { return lowerWith<SolExpressionStatement>(_n); }
	bool visit(Return const& _n) override { return lowerWith<SolReturnStatement>(_n); }
	bool visit(RevertStatement const& _n) override { return lowerWith<SolRevertStatement>(_n); }
	bool visit(EmitStatement const& _n) override { return lowerWith<SolEmitStatement>(_n); }
	bool visit(VariableDeclarationStatement const& _n) override { return lowerWith<SolVariableDeclaration>(_n); }
	bool visit(IfStatement const& _n) override { return lowerWith<SolIfStatement>(_n); }
	bool visit(WhileStatement const& _n) override { return lowerWith<SolWhileStatement>(_n); }
	bool visit(ForStatement const& _n) override { return lowerWith<SolForStatement>(_n); }
	bool visit(InlineAssembly const& _n) override { return lowerWith<SolInlineAssembly>(_n); }

	bool visit(Continue const& _n) override
	{
		auto loc = locOf(_n);
		auto const* loop = m_blk.enclosingLoop;
		if (loop && loop->continuePrefix)
			if (auto prefix = loop->continuePrefix()) m_result.push_back(std::move(prefix));
		m_result.push_back(awst::makeLoopContinue(loc));
		return false;
	}

	bool visit(Break const& _n) override
	{
		m_result = {awst::makeLoopExit(locOf(_n))};
		return false;
	}

	bool visit(PlaceholderStatement const& _n) override
	{
		// The factory constructs a new call block for every `_;`. In particular,
		// a modifier containing more than one placeholder must not share mutable
		// AWST nodes or SingleEvaluation identities between expansions.
		if (m_blk.placeholderBody)
		{
			auto placeholder = m_blk.placeholderBody();
			auto block = awst::makeBlock(locOf(_n));
			if (placeholder)
				block->body = std::move(placeholder->body);
			m_result = {std::move(block)};
		}
		return false;
	}

	bool visit(TryStatement const& _n) override
	{
		m_result = buildTry(_n);
		return false;
	}

	bool visit(Block const& _n) override
	{
		// Plain lexical blocks flatten; their scope is owned by buildBlock.
		m_result = std::move(buildBlock(m_blk, _n)->body);
		return false;
	}

private:
	BlockContext& m_blk;
	ResultT m_result;

	bool visitNode(ASTNode const& _node) override
	{
		Logger::instance().error("unhandled statement type", locOf(_node));
		return false;
	}

	ResultT buildTry(TryStatement const& _n)
	{
		// Accepted AVM adaptation: a failed inner transaction aborts its caller.
		// Keep the call and success body; report the dropped catch behavior.
		auto loc = locOf(_n);
		EvmFeaturePolicy::report(
			EvmFeature::TryCatch,
			m_blk.builderCtx().typeMapper.profile(), loc);

		ResultT out;
		auto call = m_blk.builderCtx().buildExpr(_n.externalCall());
		if (!call)
			return out;
		// External calls lower to a value plus queued effects that submit the
		// inner transaction and capture its return log.  The success binding
		// consumes that captured value, so preserve the ordinary expression
		// order: pre-effects, value consumption, then post-effects.
		auto preEffects = m_blk.builderCtx().takePreEffects();
		auto postEffects = m_blk.builderCtx().takePostEffects();
		awst::appendAll(out, preEffects);
		auto const& success = *_n.successClause();
		auto const* params = success.parameters();

		if (params && !params->parameters().empty())
		{
			auto const& ps = params->parameters();
			// Solc checked the return declarations against the callee. Our
			// lowering must preserve that arity and adapt its physical carriers.
			auto const* tuple = wtypeAs<awst::WTuple>(call->wtype);
			solAssert(ps.size() == 1 || (tuple && tuple->types().size() == ps.size()),
				"try-success return arity changed during lowering");
			std::vector<awst::WType const*> types;
			std::vector<std::shared_ptr<awst::Expression>> targets;
			for (auto const& declaration: ps)
			{
				types.push_back(m_blk.typeMapper().map(declaration->type()));
				targets.push_back(awst::makeVarExpression(
					m_blk.scope.awstVarName(*declaration), types.back(), locOf(*declaration)));
			}
			std::shared_ptr<awst::Expression> target = targets.front();
			if (targets.size() > 1)
				target = awst::makeTupleExpression(
					m_blk.typeMapper().createType<awst::WTuple>(std::move(types)), loc, std::move(targets));
			call = decodeCallResult(std::move(call), target->wtype, loc);
			solAssert(call && awst::structurallyEquivalent(call->wtype, target->wtype),
				"try-success return type changed during lowering");
			out.push_back(awst::makeAssignmentStatement(std::move(target), std::move(call), loc));
			// A return variable that Yul references reads through its raw-word
			// carrier (AssemblyBoundary): bind that too. A memory
			// pointer local is bound as a declaration's is.
			for (auto const& declaration: ps)
			{
				auto value = awst::makeVarExpression(m_blk.scope.awstVarName(*declaration),
					m_blk.typeMapper().map(declaration->type()), locOf(*declaration));
				if (auto store = writeAssemblyScalar(m_blk.scope, m_blk.typeMapper(), *declaration, value, loc))
					out.push_back(std::move(store));
				else
					bindMemoryValue(m_blk, *declaration, std::move(value), loc, out);
			}
		}
		else
			out.push_back(awst::makeExpressionStatement(std::move(call), loc));
		awst::appendAll(out, postEffects);

		out.push_back(buildBlock(m_blk, success.block()));
		return out;
	}

	awst::SourceLocation locOf(solidity::frontend::ASTNode const& _n) const
	{
		return m_blk.makeLoc(_n.location());
	}
};

} // anonymous namespace

// ── Free-function entry points ──

std::vector<std::shared_ptr<awst::Statement>> buildStatementMulti(
	BlockContext& _blk,
	solidity::frontend::Statement const& _stmt)
{
	LoweringSite site(_blk.makeLoc(_stmt.location()));
	SolStatementVisitor visitor(_blk);
	auto lowered = _blk.builderCtx().lowerOperand(
		[&] { return visitor.build(_stmt); });
	std::vector<std::shared_ptr<awst::Statement>> result;
	result.reserve(lowered.effects.pre.size() + lowered.value.size()
		+ lowered.effects.post.size());
	awst::appendAll(result, lowered.effects.pre);
	awst::appendAll(result, lowered.value);
	awst::appendAll(result, lowered.effects.post);
	return result;
}

std::shared_ptr<awst::Statement> buildStatement(
	BlockContext& _blk,
	solidity::frontend::Statement const& _stmt)
{
	auto results = buildStatementMulti(_blk, _stmt);
	if (results.size() == 1) return results[0];
	if (results.empty()) return nullptr;
	auto block = awst::makeBlock(_blk.makeLoc(_stmt.location()));
	for (auto& s: results)
		if (s) block->body.push_back(std::move(s));
	return block;
}

bool appendUntilTerminated(std::vector<std::shared_ptr<awst::Statement>>& _out,
	std::vector<std::shared_ptr<awst::Statement>> _statements)
{
	for (auto& statement: _statements)
		if (statement)
		{
			bool const terminates = awst::statementAlwaysTerminates(*statement);
			_out.push_back(std::move(statement));
			if (terminates) return false;
		}
	return true;
}

std::shared_ptr<awst::Block> buildBlock(
	BlockContext const& _parent,
	solidity::frontend::Statement const& _body)
{
	auto child = _parent.nest();
	auto const* sourceBlock = dynamic_cast<Block const*>(&_body);
	child.scope.unchecked |= sourceBlock && sourceBlock->unchecked();
	auto guard = child.builderCtx().pushScopeRaii(&child.scope);
	auto block = awst::makeBlock(child.makeLoc(_body.location()));
	if (sourceBlock) appendStatements(child, sourceBlock->statements(), sourceBlock->statements().size(), block->body);
	else appendUntilTerminated(block->body, buildStatementMulti(child, _body));
	return block;
}

bool appendStatements(BlockContext& _blk, std::vector<ASTPointer<Statement>> const& _statements, size_t _count,
	std::vector<std::shared_ptr<awst::Statement>>& _out)
{
	for (size_t i = 0; i < _count; ++i)
	{
		// `uint256 i = ...; while (i < bound) { ...; i++ }` as one uint64 counter loop.
		auto const* init = i + 1 < _count
			? dynamic_cast<VariableDeclarationStatement const*>(_statements[i].get()) : nullptr;
		auto const* loop = init ? dynamic_cast<WhileStatement const*>(_statements[i + 1].get()) : nullptr;
		if (loop)
		{
			// Every statement the counter's scope still holds, lowered by this call or not.
			std::vector<Statement const*> rest;
			for (size_t j = i + 2; j < _statements.size(); ++j) rest.push_back(_statements[j].get());
			if (auto narrowed = tryNarrowedWhile(_blk, *init, *loop, rest))
			{
				if (!appendUntilTerminated(_out, std::move(*narrowed))) return false;
				++i;
				continue;
			}
		}
		if (!appendUntilTerminated(_out, buildStatementMulti(_blk, *_statements[i]))) return false;
	}
	return true;
}

} // namespace puyasol::builder
