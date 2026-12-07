/// @file ControlFlowOps.cpp
/// Yul control-flow translation: `if`, `for`, `break`, `continue`,
/// `leave`, `switch`. Extracted from StatementOps.cpp; the
/// `buildStatement` dispatcher there delegates each constructor's
/// variant arm to one of these.

#include "builder/yul/AssemblyBuilder.h"

#include <libsolutil/Numeric.h>
// yul nodes BY VALUE (the AST aliases are std::variant, which needs
// complete types). Kept out of AssemblyBuilder.h so only the TUs that
// actually instantiate them pay the ~223k lines.
#include <libyul/AST.h>
#include <libyul/Dialect.h>

#include <limits>
#include <set>

namespace puyasol::builder
{

void AssemblyBuilder::drainPendingStatements(
	std::vector<std::shared_ptr<awst::Statement>>& _out, size_t _from)
{
	if (&_out == &m_frame.pendingStatements)
		return;
	for (size_t i = _from; i < m_frame.pendingStatements.size(); ++i)
		_out.push_back(std::move(m_frame.pendingStatements[i]));
	m_frame.pendingStatements.resize(_from);
}

void AssemblyBuilder::buildIfStatement(
	solidity::yul::If const& _node,
	std::vector<std::shared_ptr<awst::Statement>>& _out
)
{
	auto loc = makeLoc(_node.debugData);

	// Condition may produce pending statements; drain before the if (same as buildForLoop).
	size_t pendingBefore = m_frame.pendingStatements.size();
	auto cond = ensureBool(buildExpression(*_node.condition), loc);
	drainPendingStatements(_out, pendingBefore);
	// A body that only reverts is a branch to a failing block, which the backend turns into an assert.
	auto ifBlock = awst::makeBlock(loc);
	// Don't latch m_frame.haltEmitted for a conditional body: post-block code stays reachable.
	bool savedHalt = m_frame.haltEmitted;
	for (auto const& innerStmt: _node.body.statements)
		buildStatement(innerStmt, ifBlock->body);
	m_frame.haltEmitted = savedHalt;
	// Memory-content constants recorded inside the conditional body must not
	// fold in code after the if.
	m_frame.memWords.clear();

	_out.push_back(awst::makeIfElse(
		std::move(cond), std::move(ifBlock), nullptr, loc));
}

void AssemblyBuilder::buildForLoop(
	solidity::yul::ForLoop const& _node,
	std::vector<std::shared_ptr<awst::Statement>>& _out
)
{
	auto loc = makeLoc(_node.debugData);
	for (auto const& preStmt: _node.pre.statements)
		buildStatement(preStmt, _out);

	// Cond/body re-execute per iteration: memory-content constants from before
	// the loop (or its pre) must not fold inside it.
	m_frame.memWords.clear();

	// Condition may produce pending statements (e.g. sideeffect() inside cond);
	// they must run before every check, not leak into the body.
	size_t pendingBefore = m_frame.pendingStatements.size();
	auto cond = ensureBool(buildExpression(*_node.condition), loc);
	std::vector<std::shared_ptr<awst::Statement>> condStmts;
	drainPendingStatements(condStmts, pendingBefore);

	auto* savedPost = m_frame.forLoopPost;
	m_frame.forLoopPost = &_node.post.statements;

	auto body = awst::makeBlock(loc);
	bool savedHalt = m_frame.haltEmitted; // loop body halts are conditional
	for (auto const& bodyStmt: _node.body.statements)
		buildStatement(bodyStmt, body->body);
	// Post statements at end of body (normal iteration path)
	for (auto const& postStmt: _node.post.statements)
		buildStatement(postStmt, body->body);
	m_frame.haltEmitted = savedHalt;

	m_frame.forLoopPost = savedPost;
	// Body/post recordings must not survive the loop.
	m_frame.memWords.clear();

	if (condStmts.empty())
		_out.push_back(awst::makeWhileLoop(std::move(cond), std::move(body), loc));
	else
	{
		// Side-effecting condition: while(true){ <cond-stmts>; if(!cond) break; body; post }
		auto outerBody = awst::makeBlock(loc);
		awst::appendAll(outerBody->body, condStmts);
		auto breakBlock = awst::makeBlock(loc, {awst::makeLoopExit(loc)});
		outerBody->body.push_back(awst::makeIfElse(
			awst::makeNot(std::move(cond), loc),
			std::move(breakBlock), nullptr, loc));
		awst::appendAll(outerBody->body, body->body);
		_out.push_back(awst::makeWhileLoop(
			awst::makeTrue(loc), std::move(outerBody), loc));
	}
}

void AssemblyBuilder::buildBreakStatement(
	solidity::yul::Break const& _node,
	std::vector<std::shared_ptr<awst::Statement>>& _out
)
{
	_out.push_back(awst::makeLoopExit(makeLoc(_node.debugData)));
}

void AssemblyBuilder::buildContinueStatement(
	solidity::yul::Continue const& _node,
	std::vector<std::shared_ptr<awst::Statement>>& _out
)
{
	// Yul `continue` jumps to the post expression, not the condition.
	if (m_frame.forLoopPost)
	{
		for (auto const& postStmt: *m_frame.forLoopPost)
			buildStatement(postStmt, _out);
	}
	_out.push_back(awst::makeLoopContinue(makeLoc(_node.debugData)));
}

void AssemblyBuilder::buildLeaveStatement(
	solidity::yul::Leave const& _node,
	std::vector<std::shared_ptr<awst::Statement>>& _out
)
{
	// Yul admits `leave` only inside a function, and every function is a subroutine.
	emitYulSubroutineReturn(makeLoc(_node.debugData), _out);
}

void AssemblyBuilder::buildSwitchStatement(
	solidity::yul::Switch const& _node,
	std::vector<std::shared_ptr<awst::Statement>>& _out
)
{
	auto loc = makeLoc(_node.debugData);
	size_t pendingBefore = m_frame.pendingStatements.size();
	auto value = buildExpression(*_node.expression);
	drainPendingStatements(_out, pendingBefore);
	if (!value) return;

	// Yul compares words, including when the producer has a bool carrier. AVM match compares stack values
	// exactly, so both sides take one form: a uint64 when every case literal fits one, else the 32-byte word.
	std::set<uint64_t> literals;
	bool narrow = true;
	for (auto const& yulCase: _node.cases)
		if (yulCase.value && (narrow = yulCase.value->value.value() <= std::numeric_limits<uint64_t>::max()))
			literals.insert(static_cast<uint64_t>(yulCase.value->value.value()));
		else if (yulCase.value) break;
	narrow = narrow && !literals.empty();
	auto switchNode = std::make_shared<awst::Switch>();
	switchNode->sourceLocation = loc;
	if (!narrow) switchNode->value = padTo32Bytes(ensureBiguint(std::move(value), loc), loc);
	else if (value->wtype == awst::WType::boolType())
		switchNode->value = awst::makeReinterpretCast(std::move(value), awst::WType::uint64Type(), loc);
	else if (value->wtype == awst::WType::uint64Type()) switchNode->value = std::move(value);
	else
	{
		// A word over 64 bits equals no case: it selects a number no case has.
		uint64_t unused = 0;
		while (literals.count(unused)) ++unused;
		auto word = awst::makePinned(_out, "__yul_switch_", "ControlFlowOps.switch", ensureBiguint(std::move(value), loc), loc);
		switchNode->value = awst::makeConditional(awst::makeNumericCompare(awst::makeIntrinsicCall("bitlen",
				awst::WType::uint64Type(), loc, {}, {word}), awst::NumericComparison::Lte, awst::makeIntegerConstant(64, loc), loc),
			awst::makeBiguintToUInt64(word, loc), awst::makeIntegerConstant(unused, loc), awst::WType::uint64Type(), loc);
	}
	bool savedHalt = m_frame.haltEmitted;
	for (auto const& yulCase: _node.cases)
	{
		m_frame.haltEmitted = savedHalt;
		// Sibling bodies do not share runtime memory facts.
		m_frame.memWords.clear();
		auto body = awst::makeBlock(makeLoc(yulCase.debugData));
		for (auto const& stmt: yulCase.body.statements)
			buildStatement(stmt, body->body);
		if (!yulCase.value)
			switchNode->defaultCase = std::move(body);
		else
		{
			auto const caseLoc = makeLoc(yulCase.value->debugData);
			auto word = solidity::toBigEndian(yulCase.value->value.value());
			switchNode->cases.emplace_back(narrow
				? std::shared_ptr<awst::Expression>(awst::makeIntegerConstant(static_cast<uint64_t>(yulCase.value->value.value()), caseLoc))
				: awst::makeBytesConstant(std::vector<uint8_t>(word.begin(), word.end()), caseLoc), std::move(body));
		}
	}
	m_frame.haltEmitted = savedHalt;
	m_frame.memWords.clear();
	_out.push_back(std::move(switchNode));
}

} // namespace puyasol::builder
