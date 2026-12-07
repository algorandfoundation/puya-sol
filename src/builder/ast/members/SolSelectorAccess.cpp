/// @file SolSelectorAccess.cpp
/// Static declaration selectors and runtime external-function projections.

#include "builder/ast/SolMemberAccess.h"
#include "builder/abi/SelectorSemantics.h"
#include "builder/solc/SolcFacts.h"
#include "Logger.h"
#include "builder/types/TypeMapper.h"
#include "builder/ast/calls/InnerCallHandlers.h"
#include "builder/solc/SolcTypes.h"

#include <libsolidity/ast/AST.h>
#include <stdexcept>

namespace puyasol::builder
{

using namespace solidity::frontend;

std::shared_ptr<awst::Expression> SolMemberAccess::lowerSelector()
{
	return selectorOf(m_ctx, baseExpression(), m_wtype, m_loc);
}

std::shared_ptr<awst::Expression> SolMemberAccess::selectorOf(
	ContractContext& ctx, Expression const& source, awst::WType const* resultType,
	awst::SourceLocation const& loc, bool canonical)
{
	return projectFunctionValue(ctx, source, resultType, loc,
		[&](Expression const& source) -> std::shared_ptr<awst::Expression> {
			auto const* type = source.annotation().type;
			if (auto const* meta = typeAs<TypeType>(type)) type = meta->actualType();
			auto const* function = typeAs<FunctionType>(type);
			if (!function) throw std::logic_error("Selector receiver has no solc function type");

			if (function->hasDeclaration())
			{
				// Only value receivers execute. Contract/module/type names are metadata;
				// building the complete member would unnecessarily construct a pointer.
				if (auto const* member = SolcFacts::expressionAs<MemberAccess>(&source))
				{
					auto const* receiverType = member->expression().annotation().type;
					if (receiverType->category() != Type::Category::TypeType
						&& receiverType->category() != Type::Category::Module)
					{
						auto receiver = ctx.lower(member->expression());
						ctx.emitSequencedOperand(std::move(receiver.effects),
							std::move(receiver.value), true, loc);
					}
				}

				// The selector follows --evm-selectors (selectors are for routing); what `emit` logs follows
				// --events. They are set on their own, so a mixed build has E.selector differ from the logged topic.
				bool const evm = canonical || SelectorSemantics::enabled(ctx.typeMapper);
				auto const& declaration = function->declaration();
				if (auto const* event = dynamic_cast<EventDefinition const*>(&declaration))
					return SelectorSemantics::eventSelector(ctx,
						evm ? function->externalSignature() : SelectorSemantics::eventSignature(ctx, *event),
						resultType, loc);

				std::string signature;
				if (!evm)
				{
					if (dynamic_cast<FunctionDefinition const*>(&declaration)
						|| dynamic_cast<VariableDeclaration const*>(&declaration))
						signature = SelectorSemantics::buildMethodSelector(ctx, declaration, *function);
					else
						signature = function->externalSignature(); // error selector
				}
				if (canonical)
				{
					auto const* external = function->asExternallyCallableFunction(false);
					if (!external) throw std::logic_error("Selector has no externally callable solc type");
					return awst::makeBytesConstant(SolcFacts::externalSelector(*external),
						loc, awst::BytesEncoding::Base16, resultType);
				}
				return awst::makeReinterpretCast(SelectorSemantics::functionSelector(
					ctx, *function, signature, loc), resultType, loc);
			}

			// Dynamic external pointers carry their public selector at bytes 8..12 in
			// both ABI profiles. Lower once, including any call-return write-backs.
			if (function->kind() != FunctionType::Kind::External)
				throw std::logic_error("Unresolved selector for a non-external function");
			if (canonical && !SelectorSemantics::enabled(ctx.typeMapper))
				Logger::instance().error(
					"abi.encodeCall with an opaque runtime external-function pointer requires --evm-selectors", loc);
			auto receiver = ctx.lower(source);
			auto value = ctx.emitSequencedOperand(
				std::move(receiver.effects), std::move(receiver.value), true, loc);
			return awst::makeReinterpretCast(awst::makeExtract(
				awst::makeAsBytes(std::move(value), loc), 8, 4, loc), resultType, loc);
		});
}

} // namespace puyasol::builder
