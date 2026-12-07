/// @file SolControlFlow.cpp
/// if/while/for lowering with sequenced conditions and fresh continue prefixes.

#include "builder/ast/stmts/SolControlFlow.h"
#include "awst/Termination.h"
#include "builder/context/ContractContext.h"
#include "builder/storage/slot/EvmSlotLowering.h"
#include "builder/storage/slot/SlotHandleAccess.h"
#include "awst/NameGen.h"
#include "builder/solc/SolcFacts.h"
#include "builder/solc/SolcTypes.h"
#include <libsolidity/ast/AST.h>
#include <libsolidity/ast/ASTVisitor.h>
#include <functional>
#include <iterator>
#include <map>
#include <set>

namespace puyasol::builder
{

using namespace solidity::frontend;

namespace
{

/// Complete condition write-backs before entering a branch/body, retaining
/// the condition's value if those write-backs can change a referenced local.
std::shared_ptr<awst::Expression> lowerCondition(
	BlockContext& blk, Expression const* source,
	std::vector<std::shared_ptr<awst::Statement>>& effects, awst::SourceLocation const& loc)
{
	auto& bc = blk.builderCtx();
	auto condition = source ? bc.pinIfWriteBacks(bc.lower(*source), loc) : awst::makeTrue(loc);
	bc.appendEffectsTo(effects);
	return condition;
}

std::shared_ptr<awst::Block> loopTest(
	std::shared_ptr<awst::Expression> condition,
	std::vector<std::shared_ptr<awst::Statement>> effects, awst::SourceLocation const& loc)
{
	auto test = awst::makeBlock(loc);
	test->body = std::move(effects);
	auto exit = awst::makeBlock(loc, {awst::makeLoopExit(loc)});
	test->body.push_back(awst::makeIfElse(
		awst::makeNot(std::move(condition), loc), std::move(exit), nullptr, loc));
	return test;
}

/// The writes and assembly of a statement subtree.
struct LoopWrites: ASTConstVisitor
{
	std::set<int64_t> written;
	bool assembly = false;
	bool visit(InlineAssembly const&) override { assembly = true; return false; }
	bool visit(Identifier const& _identifier) override
	{
		if (_identifier.annotation().willBeWrittenTo)
			if (auto const* declaration = _identifier.annotation().referencedDeclaration)
				written.insert(declaration->id());
		return true;
	}
};

/// A loop's storage dynamic-array bases that no iteration can move: a storage
/// pointer or mapping entry whose keys are literals or unwritten locals, and
/// struct members of those. Array indexing is excluded (its bounds check could
/// revert before a zero-trip loop), as is any loop containing assembly.
struct InvariantArrayBases: LoopWrites
{
	std::set<int64_t> declared;
	/// Array bases indexed in the loop (true) or only measured (`.length`).
	std::vector<std::pair<Expression const*, bool>> candidates;

	using LoopWrites::visit;
	bool visit(VariableDeclaration const& _declaration) override { declared.insert(_declaration.id()); return true; }
	bool visit(IndexAccess const& _access) override
	{
		if (dynamicStorageArray(_access.baseExpression()))
			candidates.emplace_back(&_access.baseExpression(), true);
		return true;
	}
	bool visit(MemberAccess const& _access) override
	{
		if (_access.memberName() == "length" && dynamicStorageArray(_access.expression()))
			candidates.emplace_back(&_access.expression(), false);
		return true;
	}
	static bool dynamicStorageArray(Expression const& _expression)
	{
		auto const* array = dynamic_cast<ArrayType const*>(_expression.annotation().type);
		return array && array->isDynamicallySized() && !array->isByteArrayOrString()
			&& array->dataStoredIn(DataLocation::Storage);
	}

	VariableDeclaration const* stable(Expression const& _expression) const
	{
		auto const* declaration = SolcFacts::referencedVariable(&_expression);
		return declaration && !declared.contains(declaration->id()) && !written.contains(declaration->id())
			? declaration : nullptr;
	}
	/// A canonical key for an invariant base, or nullopt. A state array root
	/// (its data base folds already) is kept only for `_stateRoot`.
	std::optional<std::string> key(Expression const& _expression, bool _root, bool _stateRoot = false) const
	{
		if (auto const* identifier = SolcFacts::expressionAs<Identifier>(&_expression))
		{
			auto const* declaration = stable(*identifier);
			if (!declaration) return std::nullopt;
			// A state array's base folds already; a state mapping only roots a path.
			bool const ok = declaration->isStateVariable()
				? (_root ? _stateRoot : dynamic_cast<MappingType const*>(declaration->type()) != nullptr)
				: declaration->referenceLocation() == VariableDeclaration::Location::Storage;
			if (!ok) return std::nullopt;
			return "#" + std::to_string(declaration->id());
		}
		if (auto const* access = SolcFacts::expressionAs<IndexAccess>(&_expression))
		{
			if (!dynamic_cast<MappingType const*>(access->baseExpression().annotation().type) || !access->indexExpression())
				return std::nullopt;
			auto base = key(access->baseExpression(), false);
			auto const& index = *access->indexExpression();
			std::optional<std::string> at;
			if (auto const* literal = SolcFacts::expressionAs<Literal>(&index))
				// solc's literal type (a rational's value, a string's hash) plus
				// the length-prefixed spelling and unit: `1` vs `1 ether`, "a]['b".
				at = "'" + literal->annotation().type->identifier() + "/"
					+ std::to_string(static_cast<int>(literal->subDenomination())) + "/"
					+ std::to_string(literal->value().size()) + ":" + literal->value();
			else if (auto const* local = stable(index); local && !local->isStateVariable() && local->type()->isValueType())
				at = "#" + std::to_string(local->id());
			if (!base || !at) return std::nullopt;
			return *base + "[" + *at + "]";
		}
		if (auto const* member = SolcFacts::expressionAs<MemberAccess>(&_expression))
		{
			if (!dynamic_cast<StructType const*>(member->expression().annotation().type)) return std::nullopt;
			auto base = key(member->expression(), false);
			if (!base) return std::nullopt;
			return *base + "." + member->memberName();
		}
		return std::nullopt;
	}
};

/// Compute each invariant base's data-region hash once before the loop; index
/// accesses in the loop read it (puya has no loop-invariant code motion). In a
/// view/pure function the length word is read once as well. Unregisters the
/// bases when the loop's lowering ends.
class HoistedDataBases
{
public:
	HoistedDataBases(BlockContext& blk, std::vector<ASTNode const*> const& _parts,
		std::vector<std::shared_ptr<awst::Statement>>& _out, awst::SourceLocation const& loc)
		: m_bindings(blk.builderCtx().scope().bindings)
	{
		InvariantArrayBases scan;
		for (auto const* part: _parts)
			if (part) part->accept(scan);
		if (scan.assembly) return;
		auto& bc = blk.builderCtx();
		auto const* function = bc.scope().function ? bc.scope().function->sourceFunction : nullptr;
		// A view or pure function writes no storage, and no other call can while its loop runs: the AVM refuses a
		// call back into a running application. Under --reentrant-calls one gets in and may change the length.
		bool const readOnly = function && !bc.typeMapper.profile().reentrantCalls
			&& (function->stateMutability() == StateMutability::View
				|| function->stateMutability() == StateMutability::Pure);
		struct Hoisted { std::shared_ptr<awst::Expression> slot; std::string data, length; };
		std::map<std::string, Hoisted> hoisted;
		auto const bind = [&](std::shared_ptr<awst::Expression> _value, char const* _prefix) {
			return awst::makePinned(_out, _prefix, "SolControlFlow.hoist", std::move(_value), loc)->name;
		};
		for (auto const& [base, indexed]: scan.candidates)
		{
			if (!indexed && !readOnly) continue;
			auto key = scan.key(*base, true, readOnly);
			if (!key) continue;
			auto [it, fresh] = hoisted.try_emplace(*key);
			if (fresh)
			{
				EvmSlotLowering low(bc, bc.scope(), loc);
				auto address = low.resolve(*base);
				if (!address) { hoisted.erase(it); continue; }
				bc.appendEffectsTo(_out);
				it->second.slot = address->slot;
			}
			auto& entry = it->second;
			if (indexed && !m_bindings.loopDataBases.contains(base))
			{
				if (entry.data.empty())
					entry.data = bind(EvmSlotLowering::dynDataBase(entry.slot, bc.typeMapper.profile(), loc),
						"__loop_base_");
				m_bindings.loopDataBases.emplace(base, entry.data);
				m_data.push_back(base);
			}
			if (readOnly && !m_bindings.loopLengths.contains(base))
			{
				if (entry.length.empty())
					entry.length = bind(SlotHandleAccess::readSlot(entry.slot, loc), "__loop_length_");
				m_bindings.loopLengths.emplace(base, entry.length);
				m_lengths.push_back(base);
			}
		}
	}
	~HoistedDataBases()
	{
		for (auto const* base: m_data) m_bindings.loopDataBases.erase(base);
		for (auto const* base: m_lengths) m_bindings.loopLengths.erase(base);
	}
	HoistedDataBases(HoistedDataBases const&) = delete;
	HoistedDataBases& operator=(HoistedDataBases const&) = delete;

private:
	ScopeState& m_bindings;
	std::vector<Expression const*> m_data;
	std::vector<Expression const*> m_lengths;
};

/// Effectful tests run at the top of EVERY iteration, including after continue.
std::shared_ptr<awst::Statement> lowerLoop(
	std::shared_ptr<awst::Expression> condition,
	std::vector<std::shared_ptr<awst::Statement>> effects,
	std::shared_ptr<awst::Block> body, awst::SourceLocation const& loc)
{
	if (!effects.empty())
	{
		auto test = loopTest(std::move(condition), std::move(effects), loc);
		awst::prependAll(body->body, test->body);
		condition = awst::makeTrue(loc);
	}
	return awst::makeWhileLoop(std::move(condition), std::move(body), loc);
}

} // namespace

// ── IfStatement ──

std::vector<std::shared_ptr<awst::Statement>> SolIfStatement::toAwst()
{
	std::vector<std::shared_ptr<awst::Statement>> result;
	auto cond = lowerCondition(m_blk, &m_node.condition(), result, m_loc);
	auto ifBranch = buildBlock(m_blk, m_node.trueStatement());
	auto elseBranch = m_node.falseStatement() ? buildBlock(m_blk, *m_node.falseStatement()) : nullptr;

	result.push_back(awst::makeIfElse(std::move(cond), std::move(ifBranch), std::move(elseBranch), m_loc));
	return result;
}

// ── WhileStatement ──

std::vector<std::shared_ptr<awst::Statement>> SolWhileStatement::toAwst()
{
	auto& bc = m_blk.builderCtx();

	if (m_node.isDoWhile())
	{
		LoopContext loopCtx{[&] {
			// A continue may be nested in unchecked; the test belongs to the
			// loop's original scope. Rebuild from solc so each site has fresh IDs.
			auto guard = bc.pushScopeRaii(&m_blk.scope);
			std::vector<std::shared_ptr<awst::Statement>> effects;
			auto cond = lowerCondition(m_blk, &m_node.condition(), effects, m_loc);
			return loopTest(std::move(cond), std::move(effects), m_loc);
		}};
		auto body = buildBlock(m_blk.withLoop(loopCtx), m_node.body());
		if (!awst::blockAlwaysTerminates(*body)) body->body.push_back(loopCtx.continuePrefix());
		return {awst::makeWhileLoop(awst::makeTrue(m_loc), std::move(body), m_loc)};
	}
	std::vector<std::shared_ptr<awst::Statement>> result;
	HoistedDataBases hoisted(m_blk, {&m_node.condition(), &m_node.body()}, result, m_loc);
	std::vector<std::shared_ptr<awst::Statement>> condPre;
	auto cond = lowerCondition(m_blk, &m_node.condition(), condPre, m_loc);
	// Empty LoopContext (no for-post / doWhile break); still needed so
	// continue/break inside the body know they're in a loop.
	LoopContext loopCtx;
	auto body = buildBlock(m_blk.withLoop(loopCtx), m_node.body());
	result.push_back(lowerLoop(std::move(cond), std::move(condPre), std::move(body), m_loc));
	return result;
}

// ── ForStatement ──

namespace
{
/// A `for` counter that can run as a uint64: `uint256 i [= <literal>]; i < bound; i++ | ++i | i += <literal>`
/// with no write to `i` and no assembly in the loop (the bound is checked when lowered). Literals stay below 2^32,
/// so `i + step` passing 2^64 takes ~2^32 iterations, beyond any opcode budget.
struct NarrowedCounter
{
	VariableDeclaration const* counter = nullptr;
	solidity::u256 start, step;
	Expression const* bound = nullptr;
};

/// The counter shape of `_init; _condition; _step` (writes not checked).
std::optional<NarrowedCounter> counterShape(VariableDeclarationStatement const& _init, Expression const* _condition,
	Statement const* _step)
{
	NarrowedCounter out;
	if (_init.declarations().size() != 1 || !_init.declarations()[0]) return std::nullopt;
	out.counter = _init.declarations()[0].get();
	auto const* integer = typeAs<IntegerType>(out.counter->type());
	if (!integer || integer->isSigned() || integer->numBits() <= 64) return std::nullopt;
	auto literal = [](Expression const& _e) -> std::optional<solidity::u256> {
		auto const* rational = typeAs<RationalNumberType>(_e.annotation().type);
		if (!rational || rational->isFractional()) return std::nullopt;
		auto const value = rational->literalValue(nullptr);
		return value < (solidity::u256(1) << 32) ? std::optional(value) : std::nullopt;
	};
	auto refersToCounter = [&](Expression const& _e) {
		auto const* identifier = SolcFacts::expressionAs<Identifier>(&_e);
		return identifier && identifier->annotation().referencedDeclaration == out.counter;
	};
	// `uint256 i;` starts at zero.
	auto const start = _init.initialValue() ? literal(*_init.initialValue()) : std::optional<solidity::u256>(0);
	auto const* condition = SolcFacts::expressionAs<BinaryOperation>(_condition);
	if (!start || !condition || condition->getOperator() != Token::LessThan || !refersToCounter(condition->leftExpression()))
		return std::nullopt;
	out.start = *start;
	out.bound = &condition->rightExpression();
	// A bound that reads the counter is lowered differently for each form of the counter: the loop stays as written.
	struct Reads: ASTConstVisitor
	{
		VariableDeclaration const* declaration;
		bool found = false;
		bool visit(Identifier const& _identifier) override
		{
			found = found || _identifier.annotation().referencedDeclaration == declaration;
			return true;
		}
	} reads;
	reads.declaration = out.counter;
	out.bound->accept(reads);
	if (reads.found) return std::nullopt;
	auto const* step = dynamic_cast<ExpressionStatement const*>(_step);
	if (!step) return std::nullopt;
	if (auto const* unary = SolcFacts::expressionAs<UnaryOperation>(&step->expression());
		unary && unary->getOperator() == Token::Inc && refersToCounter(unary->subExpression()))
		out.step = 1;
	else if (auto const* assignment = SolcFacts::expressionAs<Assignment>(&step->expression());
		assignment && assignment->assignmentOperator() == Token::AssignAdd && refersToCounter(assignment->leftHandSide()))
	{
		auto const amount = literal(assignment->rightHandSide());
		if (!amount || *amount == 0) return std::nullopt;
		out.step = *amount;
	}
	else
		return std::nullopt;
	return out;
}

std::optional<NarrowedCounter> narrowedCounterOf(ForStatement const& _for)
{
	auto const* init = dynamic_cast<VariableDeclarationStatement const*>(_for.initializationExpression());
	if (!init) return std::nullopt;
	auto out = counterShape(*init, _for.condition(), _for.loopExpression());
	if (!out) return std::nullopt;
	LoopWrites writes;
	_for.body().accept(writes);
	out->bound->accept(writes);
	if (writes.assembly || writes.written.contains(out->counter->id())) return std::nullopt;
	return out;
}

/// The loop as written, after its counter's declaration and the hoisted bases: the test, the body in the loop's
/// context, the step.
std::shared_ptr<awst::Statement> writtenLoop(BlockContext& _blk, Expression const* _condition,
	std::function<std::shared_ptr<awst::Block>(LoopContext&)> const& _body,
	std::function<std::shared_ptr<awst::Statement>()> const& _step, awst::SourceLocation const& loc)
{
	std::vector<std::shared_ptr<awst::Statement>> condPre;
	auto cond = lowerCondition(_blk, _condition, condPre, loc);
	LoopContext loopCtx;
	if (_step) loopCtx.continuePrefix = _step;
	auto loopBody = _body(loopCtx);
	if (loopCtx.continuePrefix && !awst::blockAlwaysTerminates(*loopBody))
		if (auto post = loopCtx.continuePrefix()) loopBody->body.push_back(std::move(post));
	return lowerLoop(std::move(cond), std::move(condPre), std::move(loopBody), loc);
}

/// What the loop as written needs beside its hoisted bases.
struct WrittenForm
{
	/// The statements that declare the counter.
	std::function<std::vector<std::shared_ptr<awst::Statement>>()> declare;
	Expression const* condition;
	std::function<std::shared_ptr<awst::Block>(LoopContext&)> body;
	std::function<std::shared_ptr<awst::Statement>()> step;
	/// Whether the statements stand in a block of their own (a `for`) or among their block's (a `while`).
	bool ownBlock;
};

/// A loop whose counter has the narrowed shape. Its bound is lowered once, under the bases hoisted for the loop,
/// before the form is known. When the bound carries a uint64 (a memory length, a uint64 local, a literal) the
/// counter runs as a uint64 and `_narrow` builds the body in the loop's context; otherwise the loop is built as
/// written, and its condition's lowering takes the bound that is already lowered.
std::vector<std::shared_ptr<awst::Statement>> lowerCounted(BlockContext& _blk, NarrowedCounter const& _shape,
	std::vector<ASTNode const*> const& _parts, awst::SourceLocation const& loc,
	std::function<std::shared_ptr<awst::Block>(LoopContext&)> const& _narrow, WrittenForm const& _written)
{
	auto& bc = _blk.builderCtx();
	auto const* u64 = awst::WType::uint64Type();
	std::string const name = _blk.scope.awstVarName(*_shape.counter) + "_u64";
	auto counter = [&] { return awst::makeVarExpression(name, u64, loc); };
	std::vector<std::shared_ptr<awst::Statement>> hoists;
	HoistedDataBases hoisted(_blk, _parts, hoists, loc);
	// Its effects run every iteration, before the test (as lowerCondition).
	auto test = bc.lower(*_shape.bound);
	auto const width = test.value ? awst::maxByteWidth(*test.value) : std::optional<int>();
	if (!test.value || !test.effects.post.empty() || (test.value->wtype != u64 && !(width && *width <= 8)))
	{
		auto statements = _written.declare();
		awst::appendAll(statements, hoists);
		bc.handLowering(*_shape.bound, std::move(test));
		statements.push_back(writtenLoop(_blk, _written.condition, _written.body, _written.step, loc));
		if (bc.handedLoweringLeft())
			Logger::instance().internalError("a loop's condition did not lower its bound", loc);
		if (!_written.ownBlock) return statements;
		auto outerBlock = awst::makeBlock(loc);
		outerBlock->body = std::move(statements);
		return {outerBlock};
	}
	// Bindings are shared by the function's blocks: the body sees the remap, and it is erased below.
	auto& remaps = _blk.scope.bindings.paramRemaps;
	remaps.set(_shape.counter->id(), ParamRemap{name, u64});
	auto outerBlock = awst::makeBlock(loc);
	outerBlock->body.push_back(awst::makeAssignmentStatement(counter(),
		awst::makeIntegerConstant(_shape.start.str(), loc), loc));
	awst::appendAll(outerBlock->body, hoists);
	std::vector<std::shared_ptr<awst::Statement>> condPre;
	bc.restoreOperandDeltas(std::move(test.effects));
	bc.appendEffectsTo(condPre);
	auto bound = test.value->wtype == u64 ? test.value : awst::makeBiguintToUInt64(test.value, loc);
	auto cond = awst::makeNumericCompare(counter(), awst::NumericComparison::Lt, std::move(bound), loc);
	LoopContext loopCtx;
	loopCtx.continuePrefix = [&] {
		return std::shared_ptr<awst::Statement>(awst::makeAssignmentStatement(counter(),
			awst::makeUInt64BinOp(counter(), awst::UInt64BinaryOperator::Add,
				awst::makeIntegerConstant(_shape.step.str(), loc), loc), loc));
	};
	auto loopBody = _narrow(loopCtx);
	if (!awst::blockAlwaysTerminates(*loopBody))
		if (auto post = loopCtx.continuePrefix()) loopBody->body.push_back(std::move(post));
	remaps.erase(_shape.counter->id());
	outerBlock->body.push_back(lowerLoop(std::move(cond), std::move(condPre), std::move(loopBody), loc));
	return {outerBlock};
}
} // namespace

std::vector<std::shared_ptr<awst::Statement>> SolForStatement::toAwst()
{
	auto& bc = m_blk.builderCtx();
	std::vector<ASTNode const*> const parts{m_node.condition(), m_node.loopExpression(), &m_node.body()};
	auto const declare = [&] {
		std::vector<std::shared_ptr<awst::Statement>> out;
		if (m_node.initializationExpression())
			if (auto init = buildStatement(m_blk, *m_node.initializationExpression())) out.push_back(std::move(init));
		return out;
	};
	auto const body = [&](LoopContext& _loop) { return buildBlock(m_blk.withLoop(_loop), m_node.body()); };
	std::function<std::shared_ptr<awst::Statement>()> step;
	if (auto const* post = m_node.loopExpression())
		step = [&, post] {
			auto guard = bc.pushScopeRaii(&m_blk.scope);
			return buildStatement(m_blk, *post);
		};
	// The uint64 counter form, when the loop has the shape narrowedCounterOf recognises and its bound allows it.
	if (auto const shape = narrowedCounterOf(m_node))
		return lowerCounted(m_blk, *shape, parts, m_loc, body, {declare, m_node.condition(), body, step, true});
	auto outerBlock = awst::makeBlock(m_loc);
	outerBlock->body = declare();
	HoistedDataBases hoisted(m_blk, parts, outerBlock->body, m_loc);
	outerBlock->body.push_back(writtenLoop(m_blk, m_node.condition(), body, step, m_loc));
	return {outerBlock};
}

namespace
{
/// Every declaration an expression tree refers to, and whether it continues a loop.
struct References: ASTConstVisitor
{
	std::set<int64_t> ids;
	bool continues = false;
	bool visit(Identifier const& _identifier) override
	{
		if (auto const* declaration = _identifier.annotation().referencedDeclaration) ids.insert(declaration->id());
		return true;
	}
	bool visit(InlineAssembly const& _assembly) override
	{
		for (auto const& [_, reference]: _assembly.annotation().externalReferences)
			if (reference.declaration) ids.insert(reference.declaration->id());
		return false;
	}
	bool visit(Continue const&) override { continues = true; return true; }
};

/// The `for` rule's shape on `_init; while (...) { ...; step }`: the counter, its start, the bound and the step.
/// The loop's body is a block whose last statement is the step.
std::optional<NarrowedCounter> narrowedWhileOf(VariableDeclarationStatement const& _init, WhileStatement const& _loop)
{
	auto const* block = dynamic_cast<Block const*>(&_loop.body());
	if (_loop.isDoWhile() || !block || block->statements().empty()) return std::nullopt;
	auto counter = counterShape(_init, &_loop.condition(), block->statements().back().get());
	if (!counter) return std::nullopt;
	LoopWrites writes;
	References uses;
	for (size_t i = 0; i + 1 < block->statements().size(); ++i)
	{
		block->statements()[i]->accept(writes);
		block->statements()[i]->accept(uses);
	}
	counter->bound->accept(writes);
	if (writes.assembly || writes.written.contains(counter->counter->id()) || uses.continues) return std::nullopt;
	return counter;
}
} // namespace

std::optional<std::vector<std::shared_ptr<awst::Statement>>> tryNarrowedWhile(BlockContext& _blk,
	VariableDeclarationStatement const& _init, WhileStatement const& _loop, std::vector<Statement const*> const& _rest)
{
	auto const shape = narrowedWhileOf(_init, _loop);
	if (!shape) return std::nullopt;
	References after;
	for (auto const* statement: _rest) statement->accept(after);
	if (after.ids.contains(shape->counter->id())) return std::nullopt;
	auto const loc = _blk.makeLoc(_loop.location());
	auto const narrow = [&](LoopContext& _ctx) {
		// The body without its trailing step (the step is the loop's continue prefix).
		auto child = _blk.withLoop(_ctx).nest();
		child.scope.unchecked |= static_cast<Block const&>(_loop.body()).unchecked();
		auto loopBody = awst::makeBlock(child.makeLoc(_loop.body().location()));
		auto const& statements = static_cast<Block const&>(_loop.body()).statements();
		{
			auto guard = child.builderCtx().pushScopeRaii(&child.scope);
			appendStatements(child, statements, statements.size() - 1, loopBody->body);
		}
		return loopBody;
	};
	// As written: the declaration, then the loop with its step as the body's last statement.
	return lowerCounted(_blk, *shape, {&_loop.condition(), &_loop.body()}, loc, narrow,
		{[&] { return buildStatementMulti(_blk, _init); }, &_loop.condition(),
			[&](LoopContext& _ctx) { return buildBlock(_blk.withLoop(_ctx), _loop.body()); }, nullptr, false});
}

} // namespace puyasol::builder
