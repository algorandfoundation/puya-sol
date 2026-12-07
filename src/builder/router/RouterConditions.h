#pragma once

/// @file RouterConditions.h
/// The transaction-shape conditions the entry router arms guard on, shared by
/// SelectorRouter (ARC-4 dispatch) and EvmEntryRouter (EVM selector arms, both
/// profiles).

#include "awst/Node.h"
#include "builder/avm/BuildArtifacts.h"
#include "builder/avm/ExecutionContext.h"
#include "builder/types/TypeMapper.h"

#include <memory>

namespace puyasol::builder
{

/// Txn.OnCompletion == NoOp.
inline std::shared_ptr<awst::Expression> isNoOpCall(awst::SourceLocation const& _loc)
{
	return awst::makeNumericCompare(
		awst::makeTxn("OnCompletion", awst::WType::uint64Type(), _loc),
		awst::NumericComparison::Eq, awst::makeOnCompletionConstant(awst::OnCompletionAction::NoOp, _loc), _loc);
}

/// What a creation program takes (ProgramPlan::Role::Creation): its creation is a NoOp call, and every
/// call after it an UpdateApplication, the one that installs the runtime program.
inline std::shared_ptr<awst::Expression> isCreationProgramCall(awst::SourceLocation const& _loc)
{
	auto created = awst::makeNumericCompare(awst::makeTxn("ApplicationID", awst::WType::uint64Type(), _loc),
		awst::NumericComparison::Ne, awst::makeZero(_loc), _loc);
	return awst::makeNumericCompare(awst::makeTxn("OnCompletion", awst::WType::uint64Type(), _loc),
		awst::NumericComparison::Eq, awst::makeConditional(std::move(created),
			awst::makeOnCompletionConstant(awst::OnCompletionAction::UpdateApplication, _loc),
			awst::makeOnCompletionConstant(awst::OnCompletionAction::NoOp, _loc), awst::WType::uint64Type(), _loc),
		_loc);
}

/// Txn.NumAppArgs == `_count`.
inline std::shared_ptr<awst::Expression> appArgCountIs(
	uint64_t _count, awst::SourceLocation const& _loc)
{
	return awst::makeNumericCompare(
		awst::makeTxn("NumAppArgs", awst::WType::uint64Type(), _loc),
		awst::NumericComparison::Eq,
		awst::makeIntegerConstant(_count, _loc), _loc);
}

/// Txn.NumAppArgs > 0.
inline std::shared_ptr<awst::Expression> hasAppArgs(awst::SourceLocation const& _loc)
{
	return awst::makeNumericCompare(
		awst::makeTxn("NumAppArgs", awst::WType::uint64Type(), _loc),
		awst::NumericComparison::Gt, awst::makeZero(_loc), _loc);
}

/// Calls the contract's non-payable guard `__evm_npy()`, `assert(msg.value == 0, "not payable")`: one method
/// per contract, created on first use. Puya decides whether to inline it. It holds msg.value's expression itself:
/// reading it through `__puyasol_msg_value` makes the guard small enough that Puya copies it into every route.
inline std::shared_ptr<awst::Statement> makeNonPayableCall(TypeMapper& _types, awst::SourceLocation const& _loc)
{
	auto const& at = _types.artifacts().contract().location;
	auto const guard = contractHelper(_types.artifacts(), "evm-entry:__evm_npy",
		[] { return std::string("__evm_npy"); }, {}, awst::WType::voidType(), at, [&](awst::Block& _body) {
			_body.body.push_back(awst::makeAssertStatement(awst::makeNumericCompare(
				ExecutionContext::callValue(_types.program(), at), awst::NumericComparison::Eq,
				awst::makeIntegerConstant(0, at), at), at, "not payable"));
			_body.body.push_back(awst::makeReturnStatement(nullptr, at));
		}, BuildArtifacts::EntryLeaf::NonPayable);
	return awst::makeExpressionStatement(
		awst::makeSubroutineCall(awst::InstanceMethodTarget{guard.name}, guard.returnType, _loc), _loc);
}

/// Calls `__evm_head(__size)`, `assert(len(calldata body) >= __size)`: the body holds the head of the route's
/// parameters. One method per contract, created on first use. Puya decides whether to inline it.
inline std::shared_ptr<awst::Statement> makeHeadSizeCall(TypeMapper& _types, uint64_t _headSize,
	awst::SourceLocation const& _loc)
{
	auto const& at = _types.artifacts().contract().location;
	auto const check = contractHelper(_types.artifacts(), "evm-entry:__evm_head",
		[] { return std::string("__evm_head"); }, {{"__size", awst::WType::uint64Type(), at}}, awst::WType::voidType(),
		at, [&](awst::Block& _body) {
			_body.body.push_back(awst::makeAssertStatement(awst::makeNumericCompare(
				awst::makeLen(awst::makeAppArg(1, at), at), awst::NumericComparison::Gte,
				awst::makeVarExpression("__size", awst::WType::uint64Type(), at), at), at,
				"EVM ABI decode out of bounds"));
			_body.body.push_back(awst::makeReturnStatement(nullptr, at));
		}, BuildArtifacts::EntryLeaf::Head);
	return awst::makeExpressionStatement(awst::makeSubroutineCall(awst::InstanceMethodTarget{check.name},
		check.returnType, _loc, {{std::nullopt, awst::makeIntegerConstant(_headSize, _loc)}}), _loc);
}

} // namespace puyasol::builder
