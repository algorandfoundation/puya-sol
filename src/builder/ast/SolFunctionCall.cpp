#include "builder/ast/SolFunctionCall.h"
#include "builder/avm/EvmFeaturePolicy.h"
#include "builder/types/TypeCoercion.h"
#include "builder/solc/SolcFacts.h"
#include "builder/avm/ExecutionContext.h"
#include "builder/ast/calls/InnerCallHandlers.h"
#include "builder/ast/RevertBlob.h"
#include "builder/storage/slot/EvmSlotLowering.h"
#include "builder/types/TypeMapper.h"
#include "builder/types/ConversionPlan.h"
#include "builder/solc/SolcTypes.h"
#include "builder/calls/Arc4Stdlib.h"
#include "builder/calls/CallOperands.h"
#include "builder/abi/EvmAbiDecode.h"

#include <libsolidity/ast/AST.h>
#include <libsolidity/ast/ASTAnnotations.h>
#include <libsolidity/ast/Types.h>
#include <stdexcept>

namespace puyasol::builder
{

SolFunctionCall::SolFunctionCall(
	ContractContext& _ctx,
	solidity::frontend::FunctionCall const& _call)
	: SolExpression(_ctx, _call),
	  m_call(_call),
	  m_arguments(_call.arguments())
{
}

solidity::frontend::Expression const& SolFunctionCall::funcExpression() const
{
	return SolcFacts::functionExpression(m_call.expression());
}

std::shared_ptr<awst::Expression> SolFunctionCall::extractCallValue(bool narrow)
{
	std::shared_ptr<awst::Expression> value;
	for (auto const* opts: SolcFacts::callOptions(m_call.expression()))
	{
		auto const options = opts->options();
		for (size_t i = 0; i < opts->names().size(); ++i)
		{
			auto const& option = *options[i];
			if (*opts->names()[i] == "value")
			{
				EvmFeaturePolicy::warnOfEtherUnits(option, m_loc);
				auto val = CallOperands::evaluate(m_ctx, option, m_loc);
				// {value: X}: assert X fits in uint64 before truncating (a >2^64
				// value would silently send `X mod 2^64` microAlgos).
				value = narrow ? IntCoercion::checkedAmountToUint64(
					m_ctx.preEffects(), std::move(val), m_loc) : std::move(val);
			}
			else if (*opts->names()[i] == "gas")
			{
				// The gas AMOUNT has no AVM analogue (opcode budget is pooled),
				// but solc EVALUATES option expressions — dropping the expression
				// unevaluated would lose `{gas: f()}` side effects. Evaluate and
				// discard; effect-free shapes (the common `{gas: 200}` literal,
				// a bare local) stay unemitted.
				m_ctx.evaluateForEffects(option, m_loc);
				EvmFeaturePolicy::report(EvmFeature::CallGas, m_ctx.typeMapper.profile(), m_loc);
			}
		}
	}
	return value;
}

std::shared_ptr<awst::Expression> SolFunctionCall::lowerBareCall(solidity::frontend::FunctionType::Kind _kind)
{
	// Every 0.8 bare call (call/staticcall/delegatecall/transfer/send) names an address member.
	auto const* memberAccess = SolcFacts::expressionAs<solidity::frontend::MemberAccess>(&funcExpression());
	solAssert(memberAccess, "bare call without a member callee");

	auto operand = m_ctx.lower(memberAccess->expression());
	// A self-call checks its value against the balance before narrowing it.
	bool const pin = !ExecutionContext::isAppAddress(operand.value.get());
	auto receiver = m_ctx.emitSequencedOperand(
		std::move(operand.effects), std::move(operand.value), pin, m_loc);

	auto result = tryHandleAddressCall(m_ctx, receiver, _kind,
		m_call, extractCallValue(/*narrow=*/pin), memberAccess->expression(), m_loc);
	solAssert(result, "unhandled bare call member " + memberAccess->memberName());
	return result;
}

std::shared_ptr<awst::Expression> SolFunctionCall::lowerRevert()
{
	// `revert()` / `revert(reason)`; `revert E(...)` is a RevertStatement.
	RevertPayload payload;
	payload.message = "revert";
	if (!arguments().empty())
		payload = RevertPayload(m_ctx, CallOperands::evaluate(m_ctx, *arguments()[0], m_loc, [&] {
			return EvmSlotLowering::materializeRefValue(m_ctx, m_ctx.buildExpr(*arguments()[0]),
				arguments()[0]->annotation().type, awst::WType::stringType(), m_loc);
		}), m_loc);
	return payload.fail(m_ctx.preEffects(), m_loc);
}

std::shared_ptr<awst::Expression> SolFunctionCall::lowerWrapUnwrap()
{
	auto const& argument = *m_call.arguments()[0];
	auto val = m_ctx.buildExpr(argument);
	auto* targetType = m_ctx.typeMapper.map(m_call.annotation().type);
	// wrap: the argument converts to the underlying type first (solc's
	// implicit conversion, so a narrower signed value sign-extends).
	if (auto const* udvt = typeAs<solidity::frontend::UserDefinedValueType>(m_call.annotation().type))
		return convertValue(argument.annotation().type, &udvt->underlyingType(), targetType,
			ConversionContext::Argument, std::move(val), m_loc, &m_ctx.preEffects());
	return TypeCoercion::coerceScalar(std::move(val), targetType, m_loc);
}

std::shared_ptr<awst::Expression> SolFunctionCall::lowerAbiDecode()
{
	if (auto arc4Result = Arc4Stdlib::tryHandleDecodeEnvelope(
			m_ctx, m_call, m_loc))
		return *arc4Result;
	// The EVM ABI.
	// `abi.decode(data, ())` decodes nothing: the payload is evaluated and no word of it is read.
	if (auto const* none = typeAs<solidity::frontend::TupleType>(m_call.annotation().type);
		none && none->components().empty() && m_call.arguments().size() == 2)
	{
		CallOperands::evaluate(m_ctx, *m_call.arguments()[0], m_loc);
		return awst::makeVoidConstant(m_loc);
	}
	auto const* target = m_ctx.typeMapper.map(m_call.annotation().type);
	if (!target || m_call.arguments().size() != 2)
		throw std::logic_error("Invalid solc ABI decode annotation");
	// Capture the payload and its effects ONCE, before any bounds/leaf reads.
	auto data = CallOperands::evaluate(m_ctx, *m_call.arguments()[0], m_loc);
	// `abi.decode(b, ...)` with `bytes storage b` (a slot handle) decodes the stored bytes:
	// as bytes, a biguint handle would decode the slot number.
	data = EvmSlotLowering::materializeRefValue(m_ctx, m_scope, std::move(data),
		m_call.arguments()[0]->annotation().type, awst::WType::bytesType(), m_loc);
	data = awst::makeAsBytesIfNeeded(std::move(data), m_loc);
	std::vector<solidity::frontend::Type const*> types;
	if (auto const* tuple = typeAs<solidity::frontend::TupleType>(m_call.annotation().type))
		types = tuple->components();
	else types.push_back(m_call.annotation().type);
	return decodeEvmAbi(m_ctx.typeMapper, std::move(data), types, target, m_loc, m_ctx.preEffects());
}

} // namespace puyasol::builder
