#include "builder/calls/CallOperands.h"
#include "builder/ast/MemoryOperand.h"
#include "builder/ast/ResolvedOperand.h"
#include "builder/memory/MemoryReference.h"
#include "builder/solc/SolcFacts.h"
#include "builder/context/ContractContext.h"
#include "builder/solc/SolcTypes.h"
#include "builder/ast/exprs/SolIndexAccess.h"
#include "builder/storage/slot/EvmSlotLowering.h"
#include <algorithm>
#include <numeric>

namespace puyasol::builder
{

std::vector<size_t> CallOperands::argumentOrder(
	solidity::frontend::FunctionCall const& call, bool viaIR)
{
	auto const sorted = call.sortedArguments();
	std::vector<size_t> order(sorted.size());
	std::iota(order.begin(), order.end(), 0);
	if (viaIR)
	{
		// IR traversal visits source arguments; sortedArguments is only the
		// formal-parameter mapping (AST_accept.h / AST.cpp in pinned solc).
		auto const source = call.arguments();
		for (size_t i = 0; i < source.size(); ++i)
			order[i] = std::find(sorted.begin(), sorted.end(), source[i]) - sorted.begin();
	}
	else if (auto const early = evaluatedEarly(call, viaIR); !early.empty())
	{
		auto const others = std::stable_partition(order.begin(), order.end(), [&](size_t i) { return early[i]; });
		std::reverse(order.begin(), others);
	}
	else if (auto const* type = typeAs<solidity::frontend::FunctionType>(
			call.expression().annotation().type))
	{
		using Kind = solidity::frontend::FunctionType::Kind;
		// Legacy ExpressionCompiler evaluates modulus, rhs, lhs.
		if (type->kind() == Kind::AddMod || type->kind() == Kind::MulMod)
			std::reverse(order.begin(), order.end());
	}
	return order;
}

std::vector<bool> CallOperands::evaluatedEarly(
	solidity::frontend::FunctionCall const& call, bool viaIR)
{
	using namespace solidity::frontend;
	auto const* type = typeAs<FunctionType>(call.expression().annotation().type);
	if (viaIR || !type || type->kind() != FunctionType::Kind::Event || !type->hasDeclaration()) return {};
	auto const* event = dynamic_cast<EventDefinition const*>(&type->declaration());
	if (!event) return {};
	std::vector<bool> early;
	for (auto const& parameter: event->parameters()) early.push_back(parameter->isIndexed());
	if (std::find(early.begin(), early.end(), true) == early.end()) return {};
	return early;
}

std::vector<CallOperands::Expr> CallOperands::build(ContractContext& ctx,
	solidity::frontend::FunctionCall const& call, awst::SourceLocation const& loc,
	LowerArgument const& lower)
{
	auto const sorted = call.sortedArguments();
	std::vector<Expr> values(sorted.size());
	for (auto i: argumentOrder(call, ctx.viaIRSequencing()))
		values[i] = evaluate(ctx, *sorted[i], loc, [&] {
			return lower ? lower(*sorted[i], i) : ctx.buildExpr(*sorted[i]);
		});
	return values;
}

std::vector<CallOperands::Expr> CallOperands::buildParameters(ContractContext& ctx,
	solidity::frontend::FunctionCall const& call, awst::SourceLocation const& loc,
	LowerArgument const& lower)
{
	auto const* type = typeAs<solidity::frontend::FunctionType>(call.expression().annotation().type);
	bool const bound = type && type->hasBoundFirstArgument();
	Expr receiver;
	auto bindReceiver = [&] {
		auto const& source = *SolcFacts::callArguments(call).front();
		receiver = evaluate(ctx, source, loc, [&] { return lower ? lower(source, 0) : ctx.buildExpr(source); });
	};
	// IR visits the callee, and with it the receiver, before the arguments. Legacy does that for a public library
	// function (ExpressionCompiler visits the expression of a DELEGATECALL first) and evaluates the arguments
	// before the receiver of an internal one.
	bool const receiverFirst = bound
		&& (ctx.viaIRSequencing() || type->kind() != solidity::frontend::FunctionType::Kind::Internal);
	if (receiverFirst) bindReceiver();
	auto values = build(ctx, call, loc,
		[&](auto const& source, size_t i) { return lower ? lower(source, i + bound) : ctx.buildExpr(source); });
	if (bound)
	{
		if (!receiverFirst) bindReceiver();
		values.insert(values.begin(), std::move(receiver));
	}
	return values;
}

bool CallOperands::capturesReference(solidity::frontend::FunctionCall const& call,
	solidity::frontend::Expression const& argument, bool snapshot)
{
	using namespace solidity::frontend;
	auto const* type = argument.annotation().type;
	if (!type || type->isValueType()) return false;
	auto const& source = SolcFacts::unparenthesized(argument);
	auto const* array = typeAs<ArrayType>(type);
	// A `bytes`/`string` value is immutable here, and a snapshot is a copy: for both even a variable is
	// captured. Any other memory variable stays referable until the arguments are encoded (evaluate); a call's
	// result, a conditional or an assignment would be copied where it is evaluated.
	bool const memory = type->dataStoredIn(DataLocation::Memory)
		&& (snapshot || (array && array->isByteArrayOrString()) || !*source.annotation().isLValue);
	bool const storage = ResolvedOperand::namesStorageAggregate(argument);
	if (!memory && !storage) return false;
	auto const arguments = SolcFacts::callArguments(call);
	return std::any_of(arguments.begin(), arguments.end(), [&](auto const* other) {
		return other != &argument && SolcFacts::mayRunCode(*other);
	});
}

std::vector<CallOperands::Expr> CallOperands::buildAbiArguments(ContractContext& ctx, Context& scope,
	solidity::frontend::FunctionCall const& call, awst::SourceLocation const& loc, LowerValue const& lower)
{
	using namespace solidity::frontend;
	auto const sorted = call.sortedArguments();
	std::vector<bool> captured(sorted.size());
	auto const early = evaluatedEarly(call, ctx.viaIRSequencing());
	auto const isEarly = [&](size_t i) { return i < early.size() && early[i]; };
	for (size_t i = 0; i < sorted.size(); ++i)
		captured[i] = !isEarly(i) && capturesReference(call, *sorted[i]);
	auto const inStorage = [&](size_t i) { return sorted[i]->annotation().type->dataStoredIn(DataLocation::Storage); };
	auto values = build(ctx, call, loc, [&](Expression const& source, size_t i) -> Expr {
		// Its value as it is here, whatever a later argument does to what it refers to.
		if (isEarly(i)) return ctx.emitSequencedOperand({}, lower(ctx.buildExpr(source), source, i), true, loc);
		if (captured[i] && !inStorage(i))
		{
			if (auto reference = ResolvedOperand(ctx, scope, source, loc).captured()) return reference;
			captured[i] = false;
		}
		if (!captured[i]) return lower(ctx.buildExpr(source), source, i);
		return ResolvedOperand(ctx, scope, source, loc).heldSlot();
	});
	for (size_t i = 0; i < sorted.size(); ++i)
		if (captured[i])
			values[i] = lower(inStorage(i) ? std::move(values[i])
				: MemoryReference::readArenaValue(ctx, std::move(values[i]), sorted[i]->annotation().type, loc), *sorted[i], i);
	return values;
}

CallOperands::Expr CallOperands::evaluate(ContractContext& ctx,
	solidity::frontend::Expression const& source, awst::SourceLocation const& loc,
	std::function<Expr()> const& lower)
{
	auto operand = ctx.lowerOperand([&] { return lower ? lower() : ctx.buildExpr(source); });
	// Every argument is taken where it is evaluated, a temporary also when its carrier is mutable. The one
	// that stays as lowered is an lvalue held as a mutable value: it remains referable (the callee's writes
	// reach the variable, an encoding reads it once every argument ran), with its statements run here.
	bool const place = operand.value && operand.value->wtype && !operand.value->wtype->immutable()
		&& *SolcFacts::unparenthesized(source).annotation().isLValue;
	if (!place) return ctx.takeOperand(std::move(operand), loc);
	return ctx.emitSequencedOperand(std::move(operand.effects), std::move(operand.value), false, loc);
}

} // namespace puyasol::builder
