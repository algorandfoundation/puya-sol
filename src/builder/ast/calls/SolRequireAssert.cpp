#include "builder/ast/SolFunctionCall.h"
#include "builder/ast/RevertBlob.h"
#include "builder/abi/SelectorSemantics.h"
#include "builder/storage/slot/EvmSlotLowering.h"
#include "builder/solc/SolcFacts.h"
#include "builder/solc/SolcTypes.h"

namespace puyasol::builder
{

std::shared_ptr<awst::Expression> SolFunctionCall::lowerRequireAssert()
{
	using namespace solidity::frontend;
	auto condition = CallOperands::evaluate(m_ctx, *arguments().at(0), m_loc);
	RevertPayload payload;
	if (arguments().size() > 1)
	{
		// The result type, not identifier/member syntax, distinguishes an
		// error constructor from an ordinary message-producing function.
		auto const* magic = typeAs<MagicType>(arguments()[1]->annotation().type);
		if (magic && magic->kind() == MagicType::Kind::Error)
			// `--revert-strings strip` keeps custom errors, as solc does.
			payload = RevertPayload(m_ctx, dynamic_cast<FunctionCall const&>(SolcFacts::unparenthesized(*arguments()[1])), m_loc);
		else
			payload = RevertPayload(m_ctx, CallOperands::evaluate(m_ctx, *arguments()[1], m_loc, [&] {
				return EvmSlotLowering::materializeRefValue(m_ctx, m_ctx.buildExpr(*arguments()[1]),
					arguments()[1]->annotation().type, awst::WType::stringType(), m_loc);
			}), m_loc);
	}
	auto const* type = typeAs<FunctionType>(m_call.expression().annotation().type);
	if (type && type->kind() == FunctionType::Kind::Assert)
		payload.blob = awst::makeBytesConstant(panicRevertBlobBytes(0x01), m_loc);

	if (!payload.blob)
		return awst::makeAssert(std::move(condition), m_loc);

	// All source operands are already evaluated, even when the condition is true. The condition is tested once:
	// the payload's log and the failure are in its false branch (a constant condition folds in the backend).
	auto failing = awst::makeBlock(m_loc);
	auto fail = payload.fail(failing->body, m_loc);
	failing->body.push_back(awst::makeExpressionStatement(std::move(fail), m_loc));
	m_ctx.preEffects().push_back(awst::makeIfElse(awst::makeNot(std::move(condition), m_loc), std::move(failing), nullptr, m_loc));
	return awst::makeVoidConstant(m_loc);
}

} // namespace puyasol::builder
