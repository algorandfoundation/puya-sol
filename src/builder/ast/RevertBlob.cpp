#include "builder/ast/RevertBlob.h"
#include "builder/calls/CallOperands.h"
#include "builder/solc/SolcFacts.h"
#include "builder/abi/SelectorSemantics.h"
#include "builder/avm/BuildArtifacts.h"
#include "builder/calls/Arc4Stdlib.h"
#include "builder/types/ConversionPlan.h"
#include "builder/storage/slot/EvmSlotLowering.h"
#include "builder/types/TypeMapper.h"
#include "builder/context/ContractContext.h"

namespace puyasol::builder
{

std::shared_ptr<awst::Expression> RevertPayload::fail(
	std::vector<std::shared_ptr<awst::Statement>>& out, awst::SourceLocation const& loc)
{
	auto failNode = awst::makeAssert(awst::makeFalse(loc), loc, message);
	if (blob)
	{
		out.push_back(awst::makeLogStatement(std::move(blob), loc));
		failNode->isExplicit = false;
	}
	return failNode;
}

RevertPayload::RevertPayload(
	ContractContext& ctx, std::shared_ptr<awst::Expression> reason,
	awst::SourceLocation const& loc)
{
	if (auto const* literal = dynamic_cast<awst::StringConstant const*>(reason.get()))
		message = literal->value;
	if (ctx.typeMapper.profile().stripRevertStrings) return;

	// Keep only the message at each call site, not a complete padded ABI blob.
	// CallOperands already evaluates message expressions on the success path;
	// the caller places this payload expression exclusively on the failure path.
	std::string const id = "__puyasol_error_string";
	auto const* bytes = awst::WType::bytesType();
	auto call = awst::makeSubroutineCall(awst::SubroutineID{id}, bytes, loc, {
		{std::nullopt, awst::makeAsBytesIfNeeded(std::move(reason), loc)}});
	blob = std::move(call);
	outlinedHelper(ctx.typeMapper.artifacts(), id, [&] { return id; }, {{"message", bytes, loc}},
		bytes, true, loc, [&](awst::Block& body) {
		auto text = awst::makeVarExpression("message", bytes, loc);
		std::vector<uint8_t> head = {0x08, 0xc3, 0x79, 0xa0};
		appendRevertWord(head, 0x20);
		auto length = awst::makeUInt64Word(awst::makeLen(text, loc), loc);
		auto payload = awst::makeConcat(
			awst::makeConcat(awst::makeBytesConstant(std::move(head), loc),
				std::move(length), loc), awst::makeRightPadTo32Multiple(text, loc), loc);
		body.body.push_back(awst::makeReturnStatement(std::move(payload), loc));
	});
}

RevertPayload::RevertPayload(ContractContext& ctx,
	solidity::frontend::FunctionCall const& error, awst::SourceLocation const& loc)
{
	using namespace solidity::frontend;
	auto const* definition = dynamic_cast<ErrorDefinition const*>(
		ASTNode::referencedDeclaration(SolcFacts::functionExpression(error.expression())));
	solAssert(definition, "a revert payload names no error definition");
	auto const* type = definition->functionType(true);
	message = definition->name();
	blob = SelectorSemantics::functionSelector(ctx, *type, type->externalSignature(), loc);
	auto values = CallOperands::buildAbiArguments(ctx, ctx.scope(), error, loc,
		[&](std::shared_ptr<awst::Expression> value, Expression const& source, size_t i) {
			auto const* param = type->parameterTypes().at(i);
			return convertValue(source.annotation().type, param, ctx.typeMapper.map(param),
				ConversionContext::AbiArgument, EvmSlotLowering::materializeRefValue(ctx, std::move(value),
					source.annotation().type, ctx.typeMapper.map(param), loc), loc);
		});
	if (!values.empty())
		blob = awst::makeConcat(std::move(blob),
			Arc4Stdlib::arc4EncodeValues(ctx, std::move(values), loc), loc);
}

} // namespace puyasol::builder
