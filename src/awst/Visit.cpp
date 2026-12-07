#include "awst/Visit.h"

#include <stdexcept>
#include <typeinfo>
#include <unordered_set>

namespace puyasol::awst
{
namespace
{

struct Traversal;
void visitExpr(Expression const* _node, Traversal const& _visitor);
void visitStmt(Statement const* _node, Traversal const& _visitor);
struct Traversal
{
	ExpressionVisitor const& visitor;
	mutable std::unordered_set<void const*> seen;
	/// Set to enumerate one node's direct expression slots instead of descending.
	std::function<void(std::shared_ptr<Expression>&)> const* slots = nullptr;
	/// Set to enumerate one statement's direct child blocks instead of descending.
	std::function<void(Block&, bool)> const* blocks = nullptr;
	void operator()(Expression const& node) const { visitor(node); }
	void expr(std::shared_ptr<Expression> const& _e) const
	{
		if (blocks) return;
		if (slots) (*slots)(const_cast<std::shared_ptr<Expression>&>(_e));
		else visitExpr(_e.get(), *this);
	}
	void stmt(std::shared_ptr<Statement> const& _s) const { if (!slots && !blocks) visitStmt(_s.get(), *this); }
	/// A block a statement holds: a branch, a case, or a loop's body (`_isLoopBody`).
	void block(std::shared_ptr<Block> const& _b, bool _isLoopBody = false) const
	{
		if (blocks) { if (_b) (*blocks)(*_b, _isLoopBody); }
		else if (!slots) visitStmt(_b.get(), *this);
	}
};

// Per-node child traversal (one overload per PUYASOL_AWST_*_NODES entry).
// Leaves.
void visitChildren(IntegerConstant const&, Traversal const&) {}
void visitChildren(BoolConstant const&, Traversal const&) {}
void visitChildren(BytesConstant const&, Traversal const&) {}
void visitChildren(StringConstant const&, Traversal const&) {}
void visitChildren(VoidConstant const&, Traversal const&) {}
void visitChildren(VarExpression const&, Traversal const&) {}
void visitChildren(TemplateVar const&, Traversal const&) {}
void visitChildren(CompiledContract const&, Traversal const&) {}
void visitChildren(MethodConstant const&, Traversal const&) {}
void visitChildren(AddressConstant const&, Traversal const&) {}
void visitChildren(ARC4Router const&, Traversal const&) {}

void visitChildren(UInt64BinaryOperation const& _n, Traversal const& _v) { _v.expr(_n.left); _v.expr(_n.right); }
void visitChildren(BigUIntBinaryOperation const& _n, Traversal const& _v) { _v.expr(_n.left); _v.expr(_n.right); }
void visitChildren(BytesBinaryOperation const& _n, Traversal const& _v) { _v.expr(_n.left); _v.expr(_n.right); }
void visitChildren(BooleanBinaryOperation const& _n, Traversal const& _v) { _v.expr(_n.left); _v.expr(_n.right); }
void visitChildren(NumericComparisonExpression const& _n, Traversal const& _v) { _v.expr(_n.lhs); _v.expr(_n.rhs); }
void visitChildren(BytesComparisonExpression const& _n, Traversal const& _v) { _v.expr(_n.lhs); _v.expr(_n.rhs); }

void visitChildren(BytesUnaryOperation const& _n, Traversal const& _v) { _v.expr(_n.expr); }
void visitChildren(Not const& _n, Traversal const& _v) { _v.expr(_n.expr); }
void visitChildren(ReinterpretCast const& _n, Traversal const& _v) { _v.expr(_n.expr); }
void visitChildren(ConvertArray const& _n, Traversal const& _v) { _v.expr(_n.expr); }
void visitChildren(CheckedMaybe const& _n, Traversal const& _v) { _v.expr(_n.expr); }
void visitChildren(Copy const& _n, Traversal const& _v) { _v.expr(_n.value); }
void visitChildren(SingleEvaluation const& _n, Traversal const& _v) { _v.expr(_n.source); }
void visitChildren(ARC4Encode const& _n, Traversal const& _v) { _v.expr(_n.value); }
void visitChildren(ARC4Decode const& _n, Traversal const& _v) { _v.expr(_n.value); }
void visitChildren(ARC4FromBytes const& _n, Traversal const& _v) { _v.expr(_n.value); }
void visitChildren(Emit const& _n, Traversal const& _v) { _v.expr(_n.value); }
void visitChildren(ArrayLength const& _n, Traversal const& _v) { _v.expr(_n.array); }
void visitChildren(ArrayPop const& _n, Traversal const& _v) { _v.expr(_n.base); }
void visitChildren(TupleItemExpression const& _n, Traversal const& _v) { _v.expr(_n.base); }
void visitChildren(FieldExpression const& _n, Traversal const& _v) { _v.expr(_n.base); }
void visitChildren(AssertExpression const& _n, Traversal const& _v) { _v.expr(_n.condition); }

void visitChildren(IndexExpression const& _n, Traversal const& _v) { _v.expr(_n.base); _v.expr(_n.index); }
void visitChildren(ArrayConcat const& _n, Traversal const& _v) { _v.expr(_n.left); _v.expr(_n.right); }
void visitChildren(ArrayExtend const& _n, Traversal const& _v) { _v.expr(_n.base); _v.expr(_n.other); }
void visitChildren(AssignmentExpression const& _n, Traversal const& _v) { _v.expr(_n.target); _v.expr(_n.value); }

void visitChildren(ConditionalExpression const& _n, Traversal const& _v)
{
	_v.expr(_n.condition);
	_v.expr(_n.trueExpr);
	_v.expr(_n.falseExpr);
}

void visitChildren(TupleExpression const& _n, Traversal const& _v) { for (auto const& item: _n.items) _v.expr(item); }
void visitChildren(NewArray const& _n, Traversal const& _v) { for (auto const& value: _n.values) _v.expr(value); }
void visitChildren(IntrinsicCall const& _n, Traversal const& _v) { for (auto const& arg: _n.stackArgs) _v.expr(arg); }
void visitChildren(CommaExpression const& _n, Traversal const& _v) { for (auto const& item: _n.expressions) _v.expr(item); }
void visitChildren(SubmitInnerTransaction const& _n, Traversal const& _v) { for (auto const& txn: _n.itxns) _v.expr(txn); }
void visitChildren(SubroutineCallExpression const& _n, Traversal const& _v) { for (auto const& arg: _n.args) _v.expr(arg.value); }
void visitChildren(PuyaLibCall const& _n, Traversal const& _v) { for (auto const& arg: _n.args) _v.expr(arg.value); }

void visitChildren(NewStruct const& _n, Traversal const& _v) { for (auto const& [_, value]: _n.values) _v.expr(value); }
void visitChildren(NamedTupleExpression const& _n, Traversal const& _v) { for (auto const& [_, value]: _n.values) _v.expr(value); }
void visitChildren(CreateInnerTransaction const& _n, Traversal const& _v) { for (auto const& [_, value]: _n.fields) _v.expr(value); }

void visitChildren(AppStateExpression const& _n, Traversal const& _v) { _v.expr(_n.key); }
void visitChildren(AppAccountStateExpression const& _n, Traversal const& _v) { _v.expr(_n.key); _v.expr(_n.account); }
void visitChildren(BoxValueExpression const& _n, Traversal const& _v) { _v.expr(_n.key); }
void visitChildren(StateGet const& _n, Traversal const& _v) { _v.expr(_n.field); _v.expr(_n.defaultValue); }
void visitChildren(StateGetEx const& _n, Traversal const& _v) { _v.expr(_n.field); }
void visitChildren(StateExists const& _n, Traversal const& _v) { _v.expr(_n.field); }
void visitChildren(StateDelete const& _n, Traversal const& _v) { _v.expr(_n.field); }
void visitChildren(InnerTransactionField const& _n, Traversal const& _v) { _v.expr(_n.itxn); _v.expr(_n.arrayIndex); }

void visitChildren(Block const& _n, Traversal const& _v) { for (auto const& statement: _n.body) _v.stmt(statement); }
void visitChildren(ExpressionStatement const& _n, Traversal const& _v) { _v.expr(_n.expr); }
void visitChildren(ReturnStatement const& _n, Traversal const& _v) { _v.expr(_n.value); }
void visitChildren(AssignmentStatement const& _n, Traversal const& _v) { _v.expr(_n.target); _v.expr(_n.value); }
void visitChildren(IfElse const& _n, Traversal const& _v)
{
	_v.expr(_n.condition);
	_v.block(_n.ifBranch);
	_v.block(_n.elseBranch);
}
void visitChildren(WhileLoop const& _n, Traversal const& _v) { _v.expr(_n.condition); _v.block(_n.loopBody, true); }
void visitChildren(ForInLoop const& _n, Traversal const& _v)
{
	_v.expr(_n.sequence);
	_v.expr(_n.items);
	_v.block(_n.loopBody, true);
}
void visitChildren(Switch const& _n, Traversal const& _v)
{
	_v.expr(_n.value);
	for (auto const& [value, block]: _n.cases)
	{
		_v.expr(value);
		_v.block(block);
	}
	_v.block(_n.defaultCase);
}
void visitChildren(UInt64AugmentedAssignment const& _n, Traversal const& _v) { _v.expr(_n.target); _v.expr(_n.value); }
void visitChildren(BigUIntAugmentedAssignment const& _n, Traversal const& _v) { _v.expr(_n.target); _v.expr(_n.value); }
void visitChildren(Goto const&, Traversal const&) {}
void visitChildren(LoopExit const&, Traversal const&) {}
void visitChildren(LoopContinue const&, Traversal const&) {}

#define PUYASOL_AWST_VISIT_ARM(Node) \
	if (auto const* node = dynamic_cast<Node const*>(_node)) \
	{ \
		visitChildren(*node, _visitor); \
		return; \
	}

void childrenOf(Expression const* _node, Traversal const& _visitor)
{
	PUYASOL_AWST_EXPRESSION_NODES(PUYASOL_AWST_VISIT_ARM)

	throw std::logic_error(
		std::string("unhandled AWST expression in const visitor: ")
		+ typeid(*_node).name());
}
void visitExpr(Expression const* _node, Traversal const& _visitor)
{
	if (!_node || !_visitor.seen.insert(_node).second)
		return;
	_visitor(*_node);
	childrenOf(_node, _visitor);
}

void childrenOf(Statement const* _node, Traversal const& _visitor)
{
	PUYASOL_AWST_STATEMENT_NODES(PUYASOL_AWST_VISIT_ARM)

	throw std::logic_error(
		std::string("unhandled AWST statement in const visitor: ")
		+ typeid(*_node).name());
}
void visitStmt(Statement const* _node, Traversal const& _visitor)
{
	if (!_node || !_visitor.seen.insert(_node).second)
		return;
	childrenOf(_node, _visitor);
}

#undef PUYASOL_AWST_VISIT_ARM

} // namespace

void visitExpressions(Statement const& _statement, ExpressionVisitor const& _visitor)
{
	visitStmt(&_statement, Traversal{_visitor, {}});
}
void forEachChildSlot(Expression& _node, std::function<void(std::shared_ptr<Expression>&)> const& _slot)
{
	ExpressionVisitor const none = [](Expression const&) {};
	childrenOf(&_node, Traversal{none, {}, &_slot});
}

void forEachChildBlock(Statement& _statement, std::function<void(Block&, bool _isLoopBody)> const& _block)
{
	if (auto* block = dynamic_cast<Block*>(&_statement))
		return _block(*block, false);
	ExpressionVisitor const none = [](Expression const&) {};
	childrenOf(&_statement, Traversal{none, {}, nullptr, &_block});
}

void visitExpressions(ContractMethod const& _method, ExpressionVisitor const& _visitor)
{
	visitStmt(_method.body.get(), Traversal{_visitor, {}});
}

void visitExpressions(Statement& _statement, MutableExpressionVisitor const& _visitor)
{
	visitExpressions(static_cast<Statement const&>(_statement),
		[&_visitor](Expression const& expression) {
			_visitor(const_cast<Expression&>(expression));
		});
}

void visitExpressions(ContractMethod& _method, MutableExpressionVisitor const& _visitor)
{
	if (_method.body)
		visitExpressions(*_method.body, _visitor);
}

} // namespace puyasol::awst
