/// @file SolEmitStatement.cpp

#include "builder/ast/stmts/SolEmitStatement.h"
#include "builder/calls/CallOperands.h"
#include "builder/solc/SolcFacts.h"
#include "builder/context/ContractContext.h"
#include "builder/types/ConversionPlan.h"
#include "builder/storage/slot/EvmSlotLowering.h"
#include "builder/types/TypeCoercion.h"
#include "builder/abi/SelectorSemantics.h"
#include "builder/abi/EvmAbiEncode.h"
#include "builder/solc/SolcTypes.h"
#include "Logger.h"

#include <libsolidity/ast/AST.h>
#include <libsolidity/ast/Types.h>
#include <stdexcept>

namespace puyasol::builder
{

using namespace solidity::frontend;

std::vector<std::shared_ptr<awst::Statement>> SolEmitStatement::toAwst()
{
	auto const& call = m_node.eventCall();
	auto const* event = dynamic_cast<EventDefinition const*>(
		ASTNode::referencedDeclaration(SolcFacts::functionExpression(call.expression())));
	if (!event) throw std::logic_error("Event has no resolved solc declaration");
	auto& ctx = m_blk.builderCtx();
	auto& types = m_blk.typeMapper();
	auto log = [&](std::shared_ptr<awst::Expression> bytes) {
		return awst::makeIntrinsicCall("log", awst::WType::voidType(), m_loc, {}, {std::move(bytes)});
	};
	auto finish = [&](std::shared_ptr<awst::Expression> emitted) {
		std::vector<std::shared_ptr<awst::Statement>> result;
		ctx.appendEffectsTo(result);
		result.push_back(awst::makeExpressionStatement(std::move(emitted), m_loc));
		return result;
	};
	// The log follows --events alone; E.selector follows --evm-selectors (SolSelectorAccess).
	if (types.profile().evmEvents)
		return finish(log(evmLog(*event)));
	auto const* wire = SelectorSemantics::eventType(types, *event);
	auto values = CallOperands::buildAbiArguments(ctx, m_blk.scope, call, m_loc,
		[&](std::shared_ptr<awst::Expression> value, Expression const& source, size_t i) {
			auto const* declared = event->parameters().at(i)->type();
			value = EvmSlotLowering::convertOperand(ctx, ctx.scope(), std::move(value), source.annotation().type, declared,
				types.map(declared), ConversionContext::Argument, m_loc);
			value = TypeCoercion::checkedEnum(std::move(value), declared, m_loc, &ctx.preEffects());
			// The field's wire form, as a return value's (SelectorSemantics::eventField).
			return encodeReturnElement(std::move(value),
				SelectorSemantics::eventField(types, declared), m_loc);
		});

	std::shared_ptr<awst::Expression> emitted;
	if (values.empty())
		// An anonymous event has no selector: an empty record.
		emitted = log(event->isAnonymous() ? awst::makeBytesConstant({}, m_loc)
			: std::shared_ptr<awst::Expression>(awst::makeMethodConstant(event->name() + "()", awst::WType::bytesType(), m_loc)));
	else
	{
		// ARC-28 logs encode all declared fields. Indexed/dynamic arguments are
		// not EVM topics; this accepted divergence is independent of selector mode.
		auto value = awst::makeNewStruct(wire, m_loc);
		for (size_t i = 0; i < values.size(); ++i)
		{
			auto const& [name, type] = wire->fields()[i];
			// Evaluate all arguments before encoding mutable references. Native
			// scalars still need ARC4 encoding; assignment coercion is not a codec.
			value->values[name] = awst::structurallyEquivalent(values[i]->wtype, type)
				? std::move(values[i]) : awst::makeARC4Encode(std::move(values[i]), type, m_loc);
		}
		// An anonymous event logs its encoded fields without the ARC-28 selector.
		// puya's emit names the event after the part of its struct's name past the
		// last non-word character, and `$` is one (`$Moved` would log as `Moved`,
		// `A$B` as `B`), so an event whose name has `$` logs its ARC-28 record here:
		// the selector of its exact signature, then the same encoded fields. ARC-56,
		// built from puya's emits, does not list such an event.
		if (event->isAnonymous())
			emitted = log(awst::makeReinterpretCast(std::move(value), awst::WType::bytesType(), m_loc));
		else if (event->name().find('$') != std::string::npos)
			emitted = log(awst::makeConcat(
				awst::makeMethodConstant(SelectorSemantics::eventSignature(ctx, *event), awst::WType::bytesType(), m_loc),
				awst::makeReinterpretCast(std::move(value), awst::WType::bytesType(), m_loc), m_loc));
		else
			emitted = awst::makeEmit(std::move(value), m_loc);
	}
	return finish(std::move(emitted));
}

std::shared_ptr<awst::Expression> SolEmitStatement::evmLog(EventDefinition const& _event)
{
	auto& ctx = m_blk.builderCtx();
	auto& types = m_blk.typeMapper();
	auto const& parameters = _event.parameters();
	// Legacy code generation makes the topic of an indexed argument where it evaluates the argument.
	auto const early = CallOperands::evaluatedEarly(m_node.eventCall(), ctx.viaIRSequencing());
	auto values = CallOperands::buildAbiArguments(ctx, m_blk.scope, m_node.eventCall(), m_loc,
		[&](std::shared_ptr<awst::Expression> value, Expression const& source, size_t i) {
			auto const* declared = parameters.at(i)->type();
			auto const* target = types.map(declared);
			value = EvmSlotLowering::convertOperand(ctx, *ctx.currentScope, std::move(value), source.annotation().type,
				declared, target, ConversionContext::AbiArgument, m_loc);
			return early.empty() || !early[i] ? value : evmTopic(*parameters[i], std::move(value));
		});
	std::vector<std::shared_ptr<awst::Expression>> parts;
	if (!_event.isAnonymous())
		parts.push_back(awst::makeBytesConstant(SolcFacts::signatureHash(_event.functionType(true)->externalSignature()),
			m_loc, awst::BytesEncoding::Base16));
	std::vector<Type const*> dataTypes;
	std::vector<std::shared_ptr<awst::Expression>> data;
	for (size_t i = 0; i < parameters.size(); ++i)
		if (parameters[i]->isIndexed())
			parts.push_back(early.empty() ? evmTopic(*parameters[i], std::move(values[i])) : std::move(values[i]));
		else
		{
			dataTypes.push_back(parameters[i]->type());
			data.push_back(std::move(values[i]));
		}
	if (!dataTypes.empty())
		parts.push_back(encodeEvmAbi(types, dataTypes, std::move(data), m_loc, ctx.preEffects()));
	if (parts.empty()) return awst::makeBytesConstant({}, m_loc);
	auto log = std::move(parts.front());
	for (size_t i = 1; i < parts.size(); ++i)
		log = awst::makeConcat(std::move(log), std::move(parts[i]), m_loc);
	return log;
}

std::shared_ptr<awst::Expression> SolEmitStatement::evmTopic(VariableDeclaration const& _parameter,
	std::shared_ptr<awst::Expression> _value)
{
	auto& types = m_blk.typeMapper();
	auto& out = m_blk.builderCtx().preEffects();
	auto const* type = _parameter.type();
	auto encode = [&] { return encodeEvmAbi(types, {type}, {std::move(_value)}, m_loc, out); };
	if (type->isValueType()) return encode();
	auto const* array = typeAs<ArrayType>(type);
	if (array && array->isByteArrayOrString())
		return awst::makeKeccak256(awst::makeAsBytes(std::move(_value), m_loc), m_loc);
	// solc hashes the in-place encoding of an array or struct: elements and
	// members inline with no offsets or length words, nested `bytes`/`string`
	// padded to 32 bytes (a static value's is its ABI encoding).
	return awst::makeKeccak256(encodeEvmAbiInPlace(types, type, std::move(_value), m_loc, out), m_loc);
}

} // namespace puyasol::builder
