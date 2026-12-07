#include "builder/router/SelectorRouter.h"
#include "builder/router/RouterConditions.h"
#include "builder/memory/EvmMemoryCodec.h"
#include "builder/types/TypeMapper.h"
#include "builder/avm/BuildArtifacts.h"
// Uses solc AST/Type definitions directly; the hub headers only
// forward-declare them now.
#include <libsolidity/ast/AST.h>
#include <libsolidity/ast/Types.h>

namespace puyasol::builder
{

std::shared_ptr<awst::Expression> reconstructCalldata(awst::SourceLocation const& loc, bool _nonEmpty)
{
	auto count = awst::makeTxn("NumAppArgs", awst::WType::uint64Type(), loc);
	std::shared_ptr<awst::Expression> data = awst::makeAppArg(0, loc);
	auto present = awst::makeNumericCompare(count, awst::NumericComparison::Gte, awst::makeIntegerConstant(2, loc), loc);
	data = awst::makeConcat(std::move(data), awst::makeConditional(
		std::move(present), awst::makeAppArg(1, loc), awst::makeBytesConstant({}, loc),
		awst::WType::bytesType(), loc), loc);
	if (_nonEmpty) return data;
	return awst::makeConditional(awst::makeNumericCompare(count,
		awst::NumericComparison::Gt, awst::makeZero(loc), loc),
		std::move(data), awst::makeBytesConstant({}, loc), awst::WType::bytesType(), loc);
}

std::shared_ptr<awst::Expression> arc4MessageData(TypeMapper& types, awst::SourceLocation const& loc,
	std::shared_ptr<awst::Expression> selector)
{
	auto const* u64 = awst::WType::uint64Type();
	auto const* bytes = awst::WType::bytesType();
	auto id = outlinedHelper(types.artifacts(), "arc4:args-tail", [] { return std::string("__puyasol_arc4_args_tail"); }, {},
		bytes, false, loc, [&](awst::Block& body) {
			auto data = awst::makeVarExpression("data", bytes, loc);
			auto index = awst::makeVarExpression("i", u64, loc);
			body.body.push_back(awst::makeAssignmentStatement(data, awst::makeBytesConstant({}, loc), loc));
			body.body.push_back(awst::makeAssignmentStatement(index, awst::makeOne(loc), loc));
			auto append = awst::makeBlock(loc);
			append->body.push_back(awst::makeAssignmentStatement(data, awst::makeConcat(data,
				awst::makeIntrinsicCall("txnas", bytes, loc, {std::string("ApplicationArgs")}, {index}), loc), loc));
			body.body.push_back(awst::makeCountedWhile(index, awst::makeTxn("NumAppArgs", u64, loc), std::move(append), loc));
			body.body.push_back(awst::makeReturnStatement(data, loc));
		}, /*_outline=*/false);
	auto tail = awst::makeSubroutineCall(awst::SubroutineID{id}, bytes, loc);
	return awst::makeConditional(hasAppArgs(loc),
		awst::makeConcat(std::move(selector), std::move(tail), loc), awst::makeBytesConstant({}, loc), bytes, loc);
}

std::shared_ptr<awst::Expression> evmMessageData(TypeMapper& types, awst::SourceLocation const& loc)
{
	auto id = outlinedHelper(types.artifacts(), "evm:msgdata", [] { return std::string("__evm_msgdata"); }, {},
		awst::WType::bytesType(), false, loc, [&](awst::Block& body) {
			body.body.push_back(awst::makeReturnStatement(reconstructCalldata(loc), loc));
		});
	return awst::makeSubroutineCall(awst::SubroutineID{id}, awst::WType::bytesType(), loc);
}

void emitDefaultRoute(TypeMapper& types, solidity::frontend::FunctionDefinition const& handler,
	std::shared_ptr<awst::Expression> condition, std::shared_ptr<awst::Expression> calldata,
	std::vector<std::shared_ptr<awst::Statement>> guard, std::shared_ptr<awst::Statement> handled,
	awst::SourceLocation const& loc, std::vector<std::shared_ptr<awst::Statement>>& out)
{
	auto body = awst::makeBlock(loc);
	body->body = std::move(guard);
	auto call = awst::makeSubroutineCall(awst::InstanceMethodTarget{handler.isReceive() ? "__receive" : "__fallback"},
		types.functionReturnPlan(handler).internalType, loc);
	if (!handler.parameters().empty()) awst::pushCallArg(call->args, std::move(calldata));
	if (!handler.returnParameters().empty()) body->body.push_back(awst::makeArc4ReturnLog(materializeReferenceResult(
		types, {handler.returnParameters().front()->type()}, std::move(call), loc, body->body), loc));
	else
	{
		body->body.push_back(awst::makeExpressionStatement(std::move(call), loc));
		// A void handler can emit events, but its final event is not returndata.
		body->body.push_back(awst::makeArc4ReturnLog(awst::makeBytesConstant({}, loc), loc));
	}
	body->body.push_back(std::move(handled));
	out.push_back(awst::makeIfElse(std::move(condition), std::move(body), nullptr, loc));
}

void emitSelectorDispatch(
	TypeMapper& types,
	awst::Block& _body,
	solidity::frontend::FunctionDefinition const* _fallbackFunc,
	solidity::frontend::FunctionDefinition const* _receiveFunc,
	bool _hoistedGuard,
	awst::SourceLocation const& _loc,
	std::function<void()> const& _afterGuard)
{
	auto guard = [&] {
		_body.body.push_back(makeNonPayableCall(types, _loc));
		if (_afterGuard) _afterGuard();
	};
	if (!_fallbackFunc && !_receiveFunc)
	{
		if (_hoistedGuard)
			guard();
		// No fallback/receive: `return ARC4Router()` → puya can_exit_early=True.
		_body.body.push_back(awst::makeReturnStatement(awst::makeARC4Router(awst::WType::boolType(), _loc), _loc));
		return;
	}

	// Custom dispatch (fallback/receive present):
	//   NumAppArgs==0 && OnCompletion==NoOp → receive/fallback + return true
	//   else → __did_match_routing = ARC4Router() (assignment → can_exit_early=False)
	//          if !__did_match_routing && OnCompletion==NoOp → fallback; __did_match_routing = true
	//          return __did_match_routing
	//
	// Both fallback arms are NoOp-only: EVM's receive/fallback exist for plain
	// calls, and an unchecked arm would approve lifecycle txns (Delete/Update/
	// CloseOut) that dodge the router's per-method OnCompletion gating by
	// arriving bare or with an unmatched selector.

	// The hoisted non-payable guard (hoistableNonPayable) precedes the router
	// and the unmatched-selector fallback. A bare call answered by receive()
	// comes before it; one answered by a non-payable fallback after it.
	auto const& bareHandler = _receiveFunc ? *_receiveFunc : *_fallbackFunc;
	if (_hoistedGuard && !bareHandler.isPayable())
		guard();

	// Step 1: bare NoOp call (NumAppArgs==0).
	auto isBareNoOp = awst::makeBoolBinOp(appArgCountIs(0, _loc), awst::BinaryBooleanOperator::And, isNoOpCall(_loc), _loc);
	emitDefaultRoute(types, bareHandler, std::move(isBareNoOp),
		awst::makeBytesConstant({}, _loc), {}, awst::makeReturnStatement(awst::makeTrue(_loc), _loc),
		_loc, _body.body);
	if (_hoistedGuard && bareHandler.isPayable())
		guard();

	// Step 2: run ARC4 router; assignment → can_exit_early=False.
	std::string matchVarName = awst::generatedName("__did_match_routing");
	_body.body.push_back(awst::makeAssignmentStatement(
		awst::makeVarExpression(matchVarName, awst::WType::boolType(), _loc),
		awst::makeARC4Router(awst::WType::boolType(), _loc), _loc));

	// Step 3: no-match + NoOp + fallback exists → call fallback.
	if (_fallbackFunc)
	{
		auto notMatch = awst::makeBoolBinOp(
			awst::makeNot(awst::makeVarExpression(matchVarName, awst::WType::boolType(), _loc), _loc),
			awst::BinaryBooleanOperator::And, isNoOpCall(_loc), _loc);
		// The call data is `msg.data`: the unmatched selector and the other application arguments, joined.
		emitDefaultRoute(types, *_fallbackFunc, std::move(notMatch),
			arc4MessageData(types, _loc, awst::makeAppArg(0, _loc)), {},
			awst::makeAssignmentStatement(awst::makeVarExpression(matchVarName, awst::WType::boolType(), _loc),
				awst::makeTrue(_loc), _loc), _loc, _body.body);
	}

	_body.body.push_back(awst::makeReturnStatement(
		awst::makeVarExpression(matchVarName, awst::WType::boolType(), _loc), _loc));
}

} // namespace puyasol::builder
