#include "builder/ast/SolMemberAccess.h"
#include "builder/solc/SolcFacts.h"
#include "builder/solc/SolcTypes.h"
#include "builder/avm/ExecutionContext.h"
#include "builder/types/ApplicationTarget.h"
#include "builder/solc/SourceAnalysis.h"
#include "builder/calls/CallResolver.h"
#include "builder/calls/FunctionPointerBuilder.h"
#include "builder/types/TypeMapper.h"
#include "Logger.h"

#include <libsolidity/ast/AST.h>

namespace puyasol::builder
{

SolMemberAccess::SolMemberAccess(
	ContractContext& _ctx,
	solidity::frontend::MemberAccess const& _node)
	: SolExpression(_ctx, _node),
	  m_memberAccess(_node)
{
}

solidity::frontend::Expression const& SolMemberAccess::baseExpression() const
{
	return SolcFacts::unparenthesized(m_memberAccess.expression());
}

std::shared_ptr<awst::Expression> SolMemberAccess::projectFunctionValue(
	ContractContext& ctx, solidity::frontend::Expression const& expression,
	awst::WType const* resultType, awst::SourceLocation const& loc,
	std::function<std::shared_ptr<awst::Expression>(solidity::frontend::Expression const&)> const& project)
{
	using namespace solidity::frontend;
	auto const& source = SolcFacts::unparenthesized(expression);
	if (auto const* options = SolcFacts::expressionAs<FunctionCallOptions>(&source))
	{
		auto value = ctx.emitSequencedOperand({}, projectFunctionValue(
			ctx, options->expression(), resultType, loc, project), true, loc);
		for (auto const& option: options->options())
			ctx.evaluateForEffects(*option, ctx.makeLoc(option->location()));
		return value;
	}
	if (auto const* conditional = SolcFacts::expressionAs<Conditional>(&source))
	{
		auto select = ctx.lowerSelect(*conditional, [&](Expression const& branch) {
			return projectFunctionValue(ctx, branch, resultType, loc, project);
		}, loc);
		return ctx.emitConditional(std::move(select.condition), std::move(select.whenTrue),
			std::move(select.whenFalse), resultType, loc);
	}
	return project(source);
}

std::shared_ptr<awst::Expression> SolMemberAccess::lowerEnumValue()
{
	auto const* type = typeAs<solidity::frontend::EnumType>(m_solType);
	if (!type) return nullptr;
	return awst::makeIntegerConstant(type->memberValue(memberName()), m_loc, awst::WType::biguintType());
}

std::shared_ptr<awst::Expression> SolMemberAccess::lowerFunctionAddress()
{
	return projectFunctionValue(m_ctx, baseExpression(), m_wtype, m_loc,
		[&](solidity::frontend::Expression const& source) -> std::shared_ptr<awst::Expression> {
			using namespace solidity::frontend;
			if (auto const* member = SolcFacts::expressionAs<MemberAccess>(&source))
				if (SolcFacts::isThis(member->expression()))
					return ExecutionContext::thisAddress(m_ctx.typeMapper.program(), awst::WType::accountType(), m_loc);
			auto pointer = m_ctx.pinIfWriteBacks(m_ctx.lower(source), m_loc);
			return ApplicationTarget::pointerAddress(awst::makeBtoi(awst::makeExtract(
				awst::makeAsBytes(std::move(pointer), m_loc), 0, 8, m_loc), m_loc), m_loc);
		});
}

std::shared_ptr<awst::Expression> SolMemberAccess::lowerFunctionPointer(
	solidity::frontend::FunctionDefinition const* _funcDef, solidity::frontend::FunctionType const* _callerFuncType)
{
	if (auto const& analysis = m_ctx.typeMapper.analysis(); CallResolver::loweredAtCall(analysis, *_funcDef))
	{
		Logger::instance().error(analysis.avmIntrinsics.contains(_funcDef->id())
			? _funcDef->annotation().contract->name() + "." + _funcDef->name()
				+ " cannot be used as a function value; call it directly"
			: "ARC4." + _funcDef->name()
				+ " cannot be used as a function value; use the documented ARC4 type-envelope form directly", m_loc);
		return awst::makeZero(m_loc);
	}

	auto resolved = CallResolver::resolveFunction(m_ctx, m_memberAccess);
	solAssert(resolved && resolved->funcDef, "Missing solc function-reference target");

	// `C(addr).fn`: receiver address must flow into the fn pointer so
	// its identity survives assignment and crossing a call boundary.
	std::shared_ptr<awst::Expression> receiverAddr;
	if (_callerFuncType
		&& _callerFuncType->kind() == solidity::frontend::FunctionType::Kind::External)
		receiverAddr = FunctionPointerBuilder::receiverAddress(m_ctx, m_memberAccess);

	return FunctionPointerBuilder::buildFunctionReference(
		m_ctx, resolved->funcDef, m_loc, _callerFuncType, receiverAddr);
}

} // namespace puyasol::builder
