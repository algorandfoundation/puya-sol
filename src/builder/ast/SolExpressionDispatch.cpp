/// @file SolExpressionDispatch.cpp
/// Central expression dispatcher using solc's ASTConstVisitor. Handlers own
/// child lowering and evaluation order; returning false disables the child walk.

#include "builder/solc/SolcFacts.h"
#include "builder/ast/MemoryOperand.h"
#include "builder/memory/MemoryReference.h"
#include "builder/ast/ResolvedLValue.h"
#include "builder/ast/SolExpression.h"
#include "builder/ast/SolMemberAccess.h"
#include "builder/ast/SolFunctionCall.h"
#include "builder/ast/exprs/SolIdentifier.h"
#include "builder/ast/exprs/SolTupleExpression.h"
#include "builder/ast/exprs/SolBinaryOperation.h"
#include "builder/ast/exprs/SolUnaryOperation.h"
#include "builder/ast/exprs/SolIndexAccess.h"
#include "builder/ast/exprs/SolAssignment.h"
#include "builder/types/TypeMapper.h"
#include "builder/solc/SolcTypes.h"
#include "Logger.h"

#include <libsolidity/ast/AST.h>
#include <libsolidity/ast/ASTVisitor.h>
#include <algorithm>

namespace puyasol::builder
{

using namespace solidity::frontend;

namespace
{

class SolExpressionVisitor: public ASTConstVisitor
{
public:
	explicit SolExpressionVisitor(ContractContext& _ctx): m_ctx(_ctx) {}

	std::shared_ptr<awst::Expression> build(Expression const& _n)
	{
		SolcFacts::unparenthesized(_n).accept(*this);
		return std::move(m_result);
	}

	/// A construct with lowering state of its own lowers through its class.
	template<class H, class N>
	bool lowerWith(N const& _n)
	{
		m_result = H(m_ctx, _n).toAwst();
		return false;
	}

	bool visit(Literal const& _n) override
	{
		m_result = SolExpression(m_ctx, _n).lowerLiteral(_n);
		return false;
	}
	bool visit(Identifier const& _n) override { return lowerWith<SolIdentifier>(_n); }
	bool visit(BinaryOperation const& _n) override { return lowerWith<SolBinaryOperation>(_n); }
	bool visit(UnaryOperation const& _n) override { return lowerWith<SolUnaryOperation>(_n); }
	bool visit(Conditional const& _n) override
	{
		m_result = SolExpression(m_ctx, _n).lowerConditional(_n);
		return false;
	}
	bool visit(Assignment const& _n) override { return lowerWith<SolAssignment>(_n); }
	bool visit(IndexAccess const& _n) override { return lowerWith<SolIndexAccess>(_n); }
	bool visit(IndexRangeAccess const& _n) override { return lowerWith<SolIndexRangeAccess>(_n); }
	bool visit(TupleExpression const& _n) override { return lowerWith<SolTupleExpression>(_n); }

	bool visit(FunctionCall const& _n) override
	{
		m_result = lowerFunctionCall(m_ctx, _n);
		return false;
	}

	bool visit(MemberAccess const& _n) override
	{
		m_result = buildMemberAccess(_n);
		return false;
	}

	bool visit(FunctionCallOptions const& _n) override
	{
		// Call handlers consume options directly; a standalone function value
		// must still evaluate its options even without invoking the function.
		m_result = SolMemberAccess::projectFunctionValue(m_ctx, _n,
			m_ctx.typeMapper.map(_n.annotation().type), makeLoc(_n),
			[&](Expression const& source) { return buildExpression(m_ctx, source); });
		return false;
	}

	bool visit(ElementaryTypeNameExpression const& _n) override
	{
		m_result = makeVoid(_n);
		return false;
	}

	/// `new C` / `new T[]` that is not applied: a call lowers its own callee, so this one is named and no more.
	bool visit(NewExpression const& _n) override
	{
		m_result = makeVoid(_n);
		return false;
	}

private:
	ContractContext& m_ctx;
	std::shared_ptr<awst::Expression> m_result;

	bool visitNode(ASTNode const& _node) override
	{
		Logger::instance().error("unhandled expression type", makeLoc(_node));
		m_result = makeVoid(_node);
		return false;
	}

	std::shared_ptr<awst::Expression> buildMemberAccess(MemberAccess const& _n)
	{
		// Scalar-leaf read on an arena-backed memory aggregate (`p.w1.x`): read it
		// from the arena. resolveArenaOffset no-ops for other roots.
		if (auto const* nt = _n.annotation().type; m_ctx.currentScope && nt)
		{
			auto loc0 = makeLoc(_n);
			if (auto off = MemoryOperand::resolveArenaOffset(m_ctx, *m_ctx.currentScope, _n, loc0))
				if (auto val = MemoryReference::readArenaValue(m_ctx, std::move(off), nt, loc0))
					return val;
		}

		if (auto result = lowerMemberAccess(m_ctx, _n))
			return result;

		auto loc = makeLoc(_n);

		// LVALUE position (solc's willBeWrittenTo): a placeholder here becomes
		// an assignment target and the write silently goes nowhere — fail loud
		// at the source instead (the assignment factories carry a second net).
		if (_n.annotation().willBeWrittenTo)
		{
			Logger::instance().error(
				"unsupported member access '." + _n.memberName()
				+ "' in assignment-target position — the write cannot be "
				"resolved to a storage or memory location", loc);
			return awst::makeBytesConstant({}, loc);
		}
		// A qualified type name (L.Struct, L.Enum) has no runtime value.
		if (typeAs<TypeType>(_n.annotation().type))
			return awst::makeVoidConstant(loc);
		// A function that is named and not called: a declaration (`C.f` in abi.encodeCall), a library method,
		// a UDVT's wrap/unwrap, a bound function (`a.double;`), a member of an array, an address, a type
		// or `abi` (`arr.pop;`, `bytes.concat;`, `abi.encode;`). A call lowers its own callee and an internal or external function
		// used as a value is a pointer (lowerMemberAccess), so what arrives here has a type solc lets no
		// variable hold: it has no value. What it is taken from still runs.
		if (auto const* function = typeAs<FunctionType>(_n.annotation().type);
			function && (function->hasBoundFirstArgument()
				|| (function->kind() != FunctionType::Kind::Internal && function->kind() != FunctionType::Kind::External)))
		{
			// Also when it runs no code: an index can still be out of range.
			if (auto const* base = _n.expression().annotation().type;
				base && base->category() != Type::Category::TypeType && base->category() != Type::Category::Magic
				&& base->category() != Type::Category::Module)
				m_ctx.evaluateForEffects(_n.expression(), loc);
			return awst::makeVoidConstant(loc);
		}
		Logger::instance().error(
			"unsupported runtime member access '." + _n.memberName() + "'", loc);
		return awst::makeVoidConstant(loc);
	}

	awst::SourceLocation makeLoc(solidity::frontend::ASTNode const& _node)
	{
		return m_ctx.makeLoc(_node.location());
	}

	std::shared_ptr<awst::Expression> makeVoid(solidity::frontend::ASTNode const& _node)
	{
		return awst::makeVoidConstant(makeLoc(_node));
	}
};

} // anonymous namespace

std::shared_ptr<awst::Expression> buildExpression(
	ContractContext& _ctx,
	Expression const& _expr)
{
	int const errors = Logger::instance().errorCalls();
	auto value = SolExpressionVisitor(_ctx).build(_expr);
	// A builder that reports an error returns no value, and the consumers of an
	// expression assume one (a comparison pads it, an assignment writes it, an
	// argument encodes it): unwind instead of handing them null. The compile fails
	// with the reported error(s).
	if (!value && Logger::instance().errorCalls() != errors)
		throw ReportedError("an expression could not be built after a reported error");
	return value;
}

} // namespace puyasol::builder
