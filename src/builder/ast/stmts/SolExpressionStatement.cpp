/// @file SolExpressionStatement.cpp
/// ExpressionStatement, RevertStatement, ReturnStatement.

#include "builder/ast/stmts/SolExpressionStatement.h"
#include "builder/storage/slot/SlotHandleAccess.h"
#include "builder/ast/MemoryOperand.h"
#include "builder/ast/ResolvedOperand.h"
#include "builder/memory/MemoryReference.h"
#include "builder/ast/exprs/SolIndexAccess.h"
#include "builder/ast/exprs/SolTupleExpression.h"
#include "builder/memory/EvmMemoryCodec.h"
#include "builder/solc/SolcFacts.h"
#include "builder/types/EncodedSize.h"
#include "builder/storage/slot/EvmSlotLowering.h"
#include "builder/memory/CalldataReference.h"
#include "builder/ast/RevertBlob.h"
#include "builder/context/ContractContext.h"
#include "builder/types/ConversionPlan.h"
#include "builder/types/TypeMapper.h"
#include "builder/types/TypeCoercion.h"
#include "builder/solc/SolcTypes.h"
#include "builder/abi/EvmValueCodec.h"
#include "builder/ast/calls/SolInternalCall.h"
#include "builder/yul/AssemblyBoundary.h"
#include "Logger.h"

#include <algorithm>

namespace puyasol::builder
{

using namespace solidity::frontend;

// ── ExpressionStatement ──

std::vector<std::shared_ptr<awst::Statement>> SolExpressionStatement::toAwst()
{
	std::vector<std::shared_ptr<awst::Statement>> result;
	m_blk.builderCtx().evaluateForEffects(m_node.expression(), m_loc);
	m_blk.builderCtx().appendEffectsTo(result);
	return result;
}

// ── RevertStatement ──

std::vector<std::shared_ptr<awst::Statement>> SolRevertStatement::toAwst()
{
	std::vector<std::shared_ptr<awst::Statement>> result;

	RevertPayload payload(m_blk.builderCtx(), m_node.errorCall(), m_loc);
	awst::appendAll(result, m_blk.builderCtx().takePreEffects());
	result.push_back(awst::makeExpressionStatement(payload.fail(result, m_loc), m_loc));
	return result;
}

// ── ReturnStatement ──

namespace
{

/// Reference results carry logical storage slots or shared memory offsets.
/// What tryReferenceReturn left: nothing, the finished statement (or a reported error), or the statement's value
/// for the caller's common tail.
enum class ReferenceReturn { None, Finished, Value };

ReferenceReturn tryReferenceReturn(BlockContext& blk, Return const& node,
	awst::SourceLocation const& loc,
	std::shared_ptr<awst::ReturnStatement>& stmt,
	std::vector<std::shared_ptr<awst::Statement>>& result,
	std::vector<bool> const& words)
{
	auto const& rps = node.annotation().functionReturnParameters->parameters();
	// The results this function returns as the whole Yul word (wordResultPositions).
	auto const word = [&](size_t i) { return i < words.size() && words[i]; };
	bool const anyWord = std::find(words.begin(), words.end(), true) != words.end();
	auto const* returnTuple = rps.size() > 1 ? wtypeAs<awst::WTuple>(blk.fn.returnType) : nullptr;
	// The form this function returns result `i` in.
	auto form = [&](size_t i) {
		return resultForm(rps[i]->type(), returnTuple ? returnTuple->types().at(i) : blk.fn.returnType);
	};
	auto& ctx = blk.builderCtx();
	// A result returned as a reference; null: error already logged.
	auto referenceComponent = [&](size_t i, Expression const& source) -> std::shared_ptr<awst::Expression> {
		ResolvedOperand operand(ctx, blk.scope, source, loc);
		if (form(i) == ResultForm::StorageSlot) return std::move(operand).slot(false);
		if (form(i) == ResultForm::MemoryOffset) return std::move(operand).address(rps[i]->type()).offset;
		auto reference = std::move(operand).coordinates();
		if (!reference) throw SizeError("calldata return lost its input coordinates");
		return reference->pack(loc);
	};
	auto finish = [&](std::shared_ptr<awst::Expression> value) {
		stmt->value = std::move(value);
		ctx.appendEffectsTo(result);
		result.push_back(std::move(stmt));
		return ReferenceReturn::Finished;
	};
	if (rps.size() == 1 && form(0) != ResultForm::Value)
	{
		auto value = referenceComponent(0, *node.expression());
		return !value && form(0) == ResultForm::StorageSlot ? ReferenceReturn::Finished : finish(std::move(value));
	}
	// MULTI-value return with storage component(s):
	// `return (1, 2, data)` where the 3rd is `T storage`. The
	// generic build would MATERIALISE the aggregate (or
	// reject it); the declared slot-handle convention wants the
	// biguint slot in that position. Build component-wise.
	bool anyReferenceRet = false;
	for (size_t i = 0; i < rps.size(); ++i)
		anyReferenceRet |= form(i) != ResultForm::Value;
	// solc converts a storage component to memory at the return, after every component ran (both pipelines): a
	// storage aggregate component is the slot it names where it is evaluated, and is copied after the loop. That
	// holds when every result is a value too.
	auto copiedLater = [&](solidity::frontend::TupleExpression const& tuple, size_t ri) {
		return form(ri) != ResultForm::StorageSlot && form(ri) != ResultForm::CalldataCoordinates
			&& ResolvedOperand::namesStorageAggregate(*tuple.components().at(ri));
	};
	bool heldStorage = false;
	if (auto const* tuple = SolcFacts::expressionAs<solidity::frontend::TupleExpression>(node.expression());
		tuple && rps.size() > 1 && tuple->components().size() == rps.size())
		for (size_t i = 0; i < rps.size(); ++i)
			heldStorage |= copiedLater(*tuple, i);
	if (rps.size() > 1 && (anyReferenceRet || heldStorage || anyWord))
	{
		auto build = [&](auto&& self, Expression const* source) -> std::shared_ptr<awst::Expression> {
			auto const* srcTup = SolcFacts::expressionAs<solidity::frontend::TupleExpression>(source);
			// Select references, not copies of their values. Each branch keeps its
			// own effects and applies the declared return-component conversions.
			if (auto const* conditional = SolcFacts::expressionAs<Conditional>(source))
			{
				auto select = ctx.lowerSelect(*conditional, [&](Expression const& branch) {
					return self(self, &branch);
				}, loc);
				if (!select.whenTrue.value || !select.whenFalse.value) return nullptr;
				auto const* type = select.whenTrue.value->wtype;
				return ctx.emitConditional(std::move(select.condition), std::move(select.whenTrue),
					std::move(select.whenFalse), type, loc);
			}
			std::vector<std::shared_ptr<awst::Expression>> opaqueItems;
			auto const* sourceTypes = typeAs<TupleType>(source->annotation().type);
			// A result returned as the word from a value of its own type: the word itself.
			auto const wordOfSame = [&](size_t i) {
				return word(i) && sourceTypes && i < sourceTypes->components().size() && sourceTypes->components()[i]
					&& *sourceTypes->components()[i] == *rps[i]->type();
			};
			if (!srcTup)
			{
				auto opaque = ctx.pinIfWriteBacks(ctx.lowerOperand([&]() -> std::shared_ptr<awst::Expression> {
					if (!anyWord || !sourceTypes) return SolTupleExpression::buildBindingRhs(ctx, *source, {});
					// The results a call returns as words stay words where this function returns that word; the
					// others are the values solc's use cleans to.
					std::vector<solidity::frontend::Type const*> types(sourceTypes->components().begin(),
						sourceTypes->components().end());
					std::vector<bool> from, to;
					for (size_t i = 0; i < types.size(); ++i) to.push_back(wordOfSame(i));
					std::shared_ptr<awst::Expression> value;
					auto const* call = SolcFacts::expressionAs<FunctionCall>(source);
					if (auto const* type = call ? typeAs<FunctionType>(call->expression().annotation().type) : nullptr;
						type && type->kind() == FunctionType::Kind::Internal)
					{
						from = SolInternalCall::wordResults(ctx, *call);
						value = SolInternalCall(ctx, *call).toWordsAwst(SolInternalCall::hasReferenceReturns(*call,
							ctx.typeMapper));
					}
					else value = SolTupleExpression::buildBindingRhs(ctx, *source, {});
					return value ? convertAssemblyWords(ctx.typeMapper, types, from, to, std::move(value), loc,
						ctx.preEffects()) : value;
				}), loc);
				opaque = ctx.emitSequencedOperand({}, std::move(opaque), true, loc);
				opaqueItems = awst::tupleItems(std::move(opaque), loc);
			}
			// The components run left to right, each in its own effect frame, and each is taken where it is
			// evaluated (ContractContext::takeOperands).
			std::vector<ContractContext::Operand> operands;
			std::vector<size_t> storageCopies;
			for (size_t ri = 0; ri < rps.size(); ++ri)
			{
				auto const* compExpr = srcTup ? srcTup->components().at(ri).get() : nullptr;
				auto const* sourceType = compExpr ? compExpr->annotation().type : sourceTypes->components().at(ri);
				auto const returned = form(ri);
				bool const reference = returned != ResultForm::Value;
				bool const held = compExpr && copiedLater(*srcTup, ri);
				ContractContext::Operand operand;
				operand.lowered = ctx.lowerOperand([&]() -> std::shared_ptr<awst::Expression> {
					if (held) return ResolvedOperand(ctx, blk.scope, *compExpr, loc).slot(true);
					std::shared_ptr<awst::Expression> v;
					if (!opaqueItems.empty())
					{
						v = std::move(opaqueItems.at(ri));
						// The callee hands a memory result over as its offset and a calldata one as its
						// coordinates; a component this function returns as a value is read here, where solc's
						// copy of an unnamed result is taken (MemoryRepresentation: nothing can write it later).
						if (!reference && !wordOfSame(ri))
							v = materializeReferenceItem(blk.typeMapper(), sourceType, std::move(v), loc,
								ctx.preEffects());
					}
					else if (reference)
						v = referenceComponent(ri, *compExpr);
					else if (word(ri))
						v = ctx.assemblyWord(rps[ri]->type(), *compExpr, loc);
					else
						v = ctx.buildExpr(*compExpr);
					if (returned == ResultForm::MemoryOffset && v && v->wtype != awst::WType::uint64Type())
						// An opaque component (`return f()`) that is not an offset: the result is a memory object of
						// its own. A storage object (a slot handle, `T storage`) is copied from its slot, streamed
						// when it may not fit one value; calldata coordinates (f returning `T calldata`) are decoded,
						// and they or a value the callee returned as one are written to memory.
						v = !sourceType->isValueType() && sourceType->dataStoredIn(DataLocation::Storage)
							? MemoryReference::copyFromStorage(ctx, blk.scope, std::move(v), sourceType,
								rps[ri]->type(), loc)
							: spillValueItem(blk.typeMapper(), sourceType, rps[ri]->type(), std::move(v),
								awst::NameGen::local("__return_memory_", "SolReturnStatement.memory"), loc,
								ctx.preEffects());
					if (!reference && !(word(ri) && (!opaqueItems.empty() ? wordOfSame(ri) : true)))
					{
						auto const* target = blk.typeMapper().map(rps[ri]->type());
						v = EvmSlotLowering::convertOperand(ctx, blk.scope, std::move(v), sourceType, rps[ri]->type(),
							target, ConversionContext::Return, loc);
						// A value of another type returned as the word: its clean word.
						if (v && word(ri))
							v = awst::makeAsBiguint(valueToEvmWord(blk.typeMapper(), rps[ri]->type(), std::move(v),
								loc), loc);
					}
					if (v && returned == ResultForm::StorageSlot && v->wtype != awst::WType::biguintType())
					{
						Logger::instance().error("storage-reference return lost its logical slot", loc);
						return nullptr;
					}
					return v;
				});
				if (!operand.lowered.value) return nullptr;
				// A reference result is its handle (a slot, an offset, coordinates), taken where the component is
				// evaluated; a held slot already is one, and an item of a value that is already evaluated has
				// nothing to run. A reference-typed lvalue returned as a value is read when the tuple forms,
				// unless a held slot stands before it: that slot's copy runs after every component.
				operand.asLowered = held || !compExpr || (!reference && !sourceType->isValueType()
					&& *SolcFacts::unparenthesized(*compExpr).annotation().isLValue && storageCopies.empty());
				if (held) storageCopies.push_back(ri);
				operands.push_back(std::move(operand));
			}
			auto values = ctx.takeOperands(std::move(operands), loc);
			for (size_t ri: storageCopies)
			{
				auto const* sourceType = srcTup->components().at(ri)->annotation().type;
				auto const* target = blk.typeMapper().map(rps[ri]->type());
				values[ri] = form(ri) == ResultForm::MemoryOffset
					? MemoryReference::copyFromStorage(ctx, blk.scope, std::move(values[ri]), sourceType, rps[ri]->type(), loc)
					: EvmSlotLowering::convertOperand(ctx, blk.scope, std::move(values[ri]), sourceType, rps[ri]->type(), target,
						ConversionContext::Return, loc);
				if (!values[ri]) return nullptr;
			}
			return blk.typeMapper().makeTuple(std::move(values), loc);
		};
		auto value = build(build, node.expression());
		if (!value) return ReferenceReturn::Finished;
		if (anyReferenceRet) return finish(std::move(value));
		stmt->value = std::move(value);
		return ReferenceReturn::Value;
	}
	return ReferenceReturn::None;
}

/// Single declared return: coerce the built value to the declared type.
void convertSingleReturnValue(BlockContext& blk, Return const& node,
	awst::SourceLocation const& loc,
	std::vector<ASTPointer<VariableDeclaration>> const& retParams,
	awst::ReturnStatement& stmt)
{
	auto const* targetSolType = retParams[0]->type();
	auto const* targetWType = blk.typeMapper().map(targetSolType);
	// `return <storage ref>` from a MEMORY-typed return
	// materializes the aggregate (the storage-declared return case
	// exited earlier with the raw slot).
	stmt.value = EvmSlotLowering::materializeRefValue(
		blk.builderCtx(), blk.scope, std::move(stmt.value),
		node.expression()->annotation().type, targetWType, loc);
	stmt.value = convertValue(node.expression()->annotation().type, targetSolType, targetWType,
		ConversionContext::Return, std::move(stmt.value), loc);
}

/// Multi-value returns use the solc component types even for opaque calls and ternaries.
void convertTupleReturnValue(BlockContext& blk, Return const& node,
	awst::SourceLocation const& loc,
	std::vector<ASTPointer<VariableDeclaration>> const& retParams,
	awst::ReturnStatement& stmt)
{
	auto const* source = typeAs<solidity::frontend::TupleType>(
		node.expression()->annotation().type);
	solAssert(source && source->components().size() == retParams.size(), "a returned tuple does not match the return parameters");
	auto& ctx = blk.builderCtx();
	auto items = awst::tupleItems(std::move(stmt.value), loc, &ctx.preEffects());
	solAssert(items.size() == retParams.size(), "a returned tuple's items do not match the return parameters");
	std::vector<std::shared_ptr<awst::Expression>> values;
	for (size_t i = 0; i < retParams.size(); ++i)
	{
		auto const* target = retParams[i]->type();
		auto const* representation = blk.typeMapper().map(target);
		values.push_back(EvmSlotLowering::convertOperand(ctx, blk.scope, std::move(items[i]), source->components()[i],
			target, representation, ConversionContext::Return, loc));
	}
	stmt.value = blk.typeMapper().makeTuple(std::move(values), loc);
}

} // anonymous namespace

std::vector<std::shared_ptr<awst::Statement>> SolReturnStatement::toAwst()
{
	std::vector<std::shared_ptr<awst::Statement>> result;

	auto stmt = awst::makeReturnStatement(nullptr, m_loc);

	// Solc rejects bare returns in value-returning functions. Modifier exits
	// stay bare here; ModifierChainBuilder attaches their threaded results.
	if (m_node.expression())
	{
		auto const& retParams = m_node.annotation().functionReturnParameters->parameters();
		if (retParams.empty())
		{
			// `return voidCall();`: complete the call and its write-backs before exit.
			m_blk.builderCtx().evaluateForEffects(*m_node.expression(), m_loc);
			m_blk.builderCtx().appendEffectsTo(result);
			result.push_back(std::move(stmt));
			return result;
		}
		auto const words = wordResultPositions(m_blk.fn);
		auto const reference = tryReferenceReturn(m_blk, m_node, m_loc, stmt, result, words);
		if (reference == ReferenceReturn::Finished)
			return result;
		if (reference == ReferenceReturn::None && retParams.size() == 1 && !words.empty() && words.front())
			// solc moves the returned value into the result as it is: the whole word.
			stmt->value = m_blk.builderCtx().assemblyWord(retParams[0]->type(), *m_node.expression(), m_loc);
		else if (reference == ReferenceReturn::None)
		{
			stmt->value = m_blk.builderCtx().buildExpr(*m_node.expression());
			if (!stmt->value)
				return result;   // build errored (already logged) — don't deref

			if (retParams.size() == 1)
				convertSingleReturnValue(m_blk, m_node, m_loc, retParams, *stmt);
			else
				convertTupleReturnValue(m_blk, m_node, m_loc, retParams, *stmt);
		}
	}

	m_blk.builderCtx().appendEffectsTo(result);

	// Enum range validation on return: EVM panics (0x21) on invalid enum return values. A result returned as the
	// word is the word.
	if (stmt->value && m_node.annotation().functionReturnParameters->parameters().size() == 1
		&& !(m_node.expression() && wordResultPositions(m_blk.fn) == std::vector<bool>{true}))
		stmt->value = TypeCoercion::checkedEnum(std::move(stmt->value),
			m_node.annotation().functionReturnParameters->parameters()[0]->type(), m_loc, &result);

	// Build-time ABI return encoding: wrap the (already value-coerced) return
	// value in its ABI wire type right here. Scalar + tuple
	// (literal / ternary / opaque-spill).
	// Modifier chains instead normalize native returns and encode only their
	// outer wrapper. Implicit named returns are constructed by ContractBuilder_Function.
	if (m_blk.fn.encodeReturnsAtBuildTime && stmt->value)
	{
		// Opaque-tuple spill assignment(s) go before the return.
		auto const valLoc = stmt->value->sourceLocation;
		stmt->value = builder::encodeReturnValue(m_blk.typeMapper(), std::move(stmt->value),
			m_blk.fn.returnWirePlan, valLoc, result, m_blk.fn.returnAsmWrap);
	}

	result.push_back(stmt);
	return result;
}

} // namespace puyasol::builder
