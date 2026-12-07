/// @file InnerCallHandlers.cpp
/// Handles address.call/staticcall/delegatecall/transfer inner transaction patterns
/// and precompile routing.

#include "builder/ast/calls/InnerCallHandlers.h"

#include <libsolutil/FunctionSelector.h>
#include "builder/solc/SourceAnalysis.h"
#include "builder/abi/SelectorSemantics.h"
#include "builder/solc/SolcFacts.h"
#include "builder/solc/SolcConstFold.h"
#include "builder/abi/EvmAbiDecode.h"
#include "builder/avm/BuildArtifacts.h"
#include "builder/calls/CallOperands.h"
#include "awst/NameGen.h"
#include "builder/avm/EvmFeaturePolicy.h"
#include "builder/types/ApplicationTarget.h"
#include "builder/avm/ExecutionContext.h"
#include "builder/types/ConversionPlan.h"
#include "builder/abi/CallBoundary.h"
#include "builder/types/TypeCoercion.h"
#include "builder/types/TypeMapper.h"
#include "builder/calls/ApplicationCall.h"
#include "builder/calls/DelegateCall.h"
#include "builder/solc/SolcTypes.h"
#include "Logger.h"
#include "builder/calls/Precompile.h"
#include "builder/abi/EvmAbiEncode.h"
#include "builder/ast/calls/SolAbiEncode.h"

namespace puyasol::builder
{


// ── Helpers ──

std::optional<uint64_t> detectPrecompileAddress(
	solidity::frontend::Expression const& expression, bool _throughContracts)
{
	auto address = SolcConstFold::constantAddress(expression, _throughContracts);
	return address && *address <= 0x100 && isPrecompileAddress(static_cast<uint64_t>(*address))
		? std::optional<uint64_t>(static_cast<uint64_t>(*address)) : std::nullopt;
}

namespace
{

awst::WTuple const* boolBytesType()
{
	static awst::WTuple type(std::vector<awst::WType const*>{awst::WType::boolType(), awst::WType::bytesType()});
	return &type;
}

/// (true, `_data`).
std::shared_ptr<awst::Expression> makeBoolBytesTuple(
	std::shared_ptr<awst::Expression> _data, awst::SourceLocation const& _loc)
{
	return awst::makeTupleExpression(boolBytesType(), _loc, {awst::makeBoolConstant(true, _loc), std::move(_data)});
}

// ── Typed ARC4 routes for opaque calldata ──

using solidity::frontend::Expression;
using solidity::frontend::FunctionCall;
using solidity::frontend::FunctionType;
using solidity::frontend::MemberAccess;

/// ARC4 profile: calldata built by abi.encodeWithSelector(X.f.selector, …) or
/// abi.encodeCall(X.f, …) names its declaration, so it can take X.f's native
/// ARC4 route. Its selector is ARC4 while its body is EVM ABI.
FunctionType const* namedArc4Route(ContractContext& _ctx, Expression const& _dataArg)
{
	if (_ctx.typeMapper.profile().contractAbi != ContractAbi::Arc4) return nullptr;
	auto const* encoder = SolcFacts::expressionAs<FunctionCall>(&_dataArg);
	auto const* builtin = encoder ? typeAs<FunctionType>(encoder->expression().annotation().type) : nullptr;
	auto const* selector = builtin && builtin->kind() == FunctionType::Kind::ABIEncodeWithSelector
		? SolcFacts::expressionAs<MemberAccess>(encoder->arguments()[0].get()) : nullptr;
	auto const* function = selector && selector->memberName() == "selector"
		? typeAs<FunctionType>(selector->expression().annotation().type) : nullptr;
	if (builtin && builtin->kind() == FunctionType::Kind::ABIEncodeCall && !encoder->arguments().empty())
		function = typeAs<FunctionType>(encoder->arguments()[0]->annotation().type);
	return function && function->hasDeclaration() ? function : nullptr;
}

/// The data `_dataArg` builds. When its encoder names `_route`, also the
/// route's arguments, its operands, into `_values` (SolAbiEncode::toRouteAwst).
std::shared_ptr<awst::Expression> buildCalldata(ContractContext& _ctx, Expression const& _dataArg,
	FunctionType const* _route, std::vector<std::shared_ptr<awst::Expression>>& _values)
{
	auto const* encoder = _route ? SolcFacts::expressionAs<FunctionCall>(&_dataArg) : nullptr;
	if (!encoder) return _ctx.buildExpr(_dataArg);
	return SolAbiEncode(_ctx, *encoder).toRouteAwst(SolcFacts::abiTypes(_route->parameterTypes()), _values);
}

/// The route's ApplicationArgs: the encoder's operands (`_values`), else a
/// decode of the actual EVM argument body, never guessing carrier widths from
/// source syntax.
std::shared_ptr<awst::Expression> typedArc4Arguments(ContractContext& _ctx, FunctionType const& _function,
	std::vector<std::shared_ptr<awst::Expression>> _values, std::shared_ptr<awst::Expression> _data,
	awst::SourceLocation const& _loc)
{
	auto const parameters = SolcFacts::abiTypes(_function.parameterTypes());
	std::vector<awst::WType const*> nativeTypes;
	for (auto const* parameter: parameters) nativeTypes.push_back(_ctx.typeMapper.map(parameter));
	auto selector = awst::makeMethodConstant(
		SelectorSemantics::buildMethodSelector(_ctx, _function.declaration(), _function), awst::WType::bytesType(), _loc);
	auto values = std::move(_values);
	if (values.empty() && !parameters.empty())
	{
		auto const* decodedType = parameters.size() == 1 ? nativeTypes[0]
			: _ctx.typeMapper.createType<awst::WTuple>(nativeTypes);
		auto decoded = awst::makeEvalOnce(decodeEvmAbi(_ctx.typeMapper,
			awst::makeExtract(std::move(_data), 4, 0, _loc), parameters, decodedType, _loc, _ctx.preEffects()), _loc);
		for (size_t i = 0; i < parameters.size(); ++i)
			values.push_back(parameters.size() == 1 ? decoded
				: awst::makeTupleItem(decoded, static_cast<int>(i), nativeTypes[i], _loc));
	}
	return ApplicationCall::encodeArguments(_ctx.typeMapper, std::move(selector),
		parameters, std::move(values), _loc, _ctx.preEffects());
}

/// Pins a typed route's `_submitted` call. Low-level calls return EVM ABI data:
/// re-encode the callee's ARC4 return record so abi.decode (SafeERC20's
/// `r.length == 0 || abi.decode(r, (bool))`) reads it. As in any ABI word, an
/// address is its whole 32-byte account under algorand addresses and its
/// 160-bit value under evm addresses. A raw call never decodes: a malformed
/// record (an empty one too, as from an EVM callee that returns nothing)
/// stays as is, for a later abi.decode to reject, as in solc.
std::shared_ptr<awst::VarExpression> pinArc4ReturnAsEvm(ContractContext& _ctx, FunctionType const& _function,
	char const* _tag, char const* _site, std::shared_ptr<awst::Expression> _submitted, awst::SourceLocation const& _loc)
{
	auto payload = awst::makePinned(_ctx.preEffects(), _tag, _site, std::move(_submitted), _loc);
	auto const& returns = _function.returnParameterTypes();
	if (returns.empty()) return payload;
	auto convert = awst::makeBlock(_loc);
	auto value = decodeExternalCallResult(_ctx.typeMapper, payload, returns, _loc, convert->body, /*validated=*/true);
	value = awst::makeEvalOnce(std::move(value), _loc);
	auto values = returns.size() == 1 ? std::vector<std::shared_ptr<awst::Expression>>{value} : awst::tupleItems(value, _loc);
	convert->body.push_back(awst::makeAssignmentStatement(payload, ApplicationCall::setReturnData(_ctx.typeMapper,
		encodeEvmAbi(_ctx.typeMapper, returns, std::move(values), _loc, convert->body), _loc, convert->body), _loc));
	_ctx.preEffects().push_back(awst::makeIfElse(externalCallResultValid(_ctx.typeMapper, payload, returns, _loc),
		std::move(convert), nullptr, _loc));
	return payload;
}

/// `data` (null: empty calldata), evaluated; see buildCalldata.
std::shared_ptr<awst::Expression> evaluateCalldata(ContractContext& _ctx, Expression const* _dataArg,
	FunctionType const* _route, std::vector<std::shared_ptr<awst::Expression>>& _values, awst::SourceLocation const& _loc)
{
	auto data = _dataArg ? CallOperands::evaluate(_ctx, *_dataArg, _loc,
			[&] { return buildCalldata(_ctx, *_dataArg, _route, _values); })
		: awst::makeBytesConstant({}, _loc);
	return data->wtype == awst::WType::stringType() ? awst::makeAsBytes(std::move(data), _loc) : data;
}

/// The route of data run through a copy (null: none, raw calldata).
FunctionType const* copyRoute(ContractContext& _ctx, Expression const* _dataArg, bool _self)
{
	if (!_dataArg) return nullptr;
	// A self-call reaches this contract's function of that Solidity signature
	// (its ARC4 route may differ from the named declaration's: return types),
	// named by the declaration or by abi.encodeWithSignature's literal.
	if (!_self || _ctx.typeMapper.profile().contractAbi != ContractAbi::Arc4)
		return namedArc4Route(_ctx, *_dataArg);
	auto const signature = SolcFacts::namedSignature(*_dataArg);
	if (!signature) return nullptr;
	auto const& functions = _ctx.currentContract.interfaceFunctions();
	auto const found = functions.find(solidity::util::selectorFromSignatureH32(*signature));
	return found != functions.end() && found->second->hasDeclaration() ? found->second : nullptr;
}

/// Run `data` through a copy of `target`'s program (DelegateCall.h):
/// DELEGATECALL, or with `frame` a CALL (a self-call), by `_route` (from
/// copyRoute) if any. Returns the return bytes.
std::shared_ptr<awst::Expression> callThroughCopy(ContractContext& _ctx, std::shared_ptr<awst::Expression> _target,
	FunctionType const* _route, std::vector<std::shared_ptr<awst::Expression>> _values,
	std::shared_ptr<awst::Expression> data, std::optional<DelegateCall::Frame> _frame, awst::SourceLocation const& _loc)
{
	if (!_route)
		return DelegateCall::submitRaw(_ctx.typeMapper, std::move(_target),
			std::move(data), _loc, _ctx.preEffects(), std::move(_frame));
	auto args = typedArc4Arguments(_ctx, *_route, std::move(_values), std::move(data), _loc);
	return pinArc4ReturnAsEvm(_ctx, *_route, "__delegate_return_", "InnerCallHandlers.delegateReturn",
		DelegateCall::submit(_ctx.typeMapper, std::move(_target), std::move(args), _loc, _ctx.preEffects(), std::move(_frame)), _loc);
}

/// An empty bytes/string constant, through any ReinterpretCast.
bool isEmptyConstant(awst::Expression const* _expression)
{
	while (auto const* cast = dynamic_cast<awst::ReinterpretCast const*>(_expression)) _expression = cast->expr.get();
	if (auto const* bytes = dynamic_cast<awst::BytesConstant const*>(_expression)) return bytes->value.empty();
	if (auto const* text = dynamic_cast<awst::StringConstant const*>(_expression)) return text->value.empty();
	return false;
}

/// A low-level call to this app that runs through a copy of it. Under
/// --reentrant-calls it is an ordinary call-out, run by this app's next frame.
bool callsSelfThroughCopy(ContractContext& _ctx, awst::Expression const* _receiver)
{
	return ExecutionContext::isAppAddress(_receiver) && !_ctx.typeMapper.profile().reentrantCalls;
}

/// --reentrant-calls: a self-call-out during construction finds no frames yet;
/// as on EVM (no code yet) it succeeds with no return data.
bool overlaySelfCallInConstruction(ContractContext& _ctx, awst::Expression const* _receiver)
{
	return ExecutionContext::isAppAddress(_receiver) && _ctx.typeMapper.profile().reentrantCalls
		&& _ctx.typeMapper.analysis().constructorSelfCalls(_ctx.currentContract.id());
}

/// `address(this).call/staticcall(data)`: a CALL through a copy of this
/// program. A value to self moves nothing, but as on EVM a value above the
/// balance fails the call first: (false, "") without running anything.
/// Staticness is not enforced. During construction this contract has no code
/// yet: as on EVM the call succeeds with no return data.
std::shared_ptr<awst::Expression> handleSelfCall(ContractContext& _ctx, Expression const* _dataArg,
	std::shared_ptr<awst::Expression> _callValue, awst::SourceLocation const& _loc)
{
	auto& out = _ctx.preEffects();
	auto pin = [&](char const* tag, std::shared_ptr<awst::Expression> expression) {
		return awst::makePinned(out, tag, "InnerCallHandlers.selfCall", std::move(expression), _loc);
	};
	// The amount (any width: one >= 2^64 just fails) is checked at the CALL,
	// after the calldata is evaluated.
	auto amount = DelegateCall::isZeroValue(_callValue) ? nullptr : pin("__self_amount_", std::move(_callValue));
	auto value = amount ? nullptr : pin("__self_value_", awst::makeZero(_loc));
	auto const* route = copyRoute(_ctx, _dataArg, true);
	std::vector<std::shared_ptr<awst::Expression>> values;
	auto evaluated = evaluateCalldata(_ctx, _dataArg, route, values, _loc);
	if (isEmptyConstant(evaluated.get())) _dataArg = nullptr;
	auto data = pin("__self_data_", std::move(evaluated));
	auto const callMark = out.size();
	// Moves the statements queued since `mark` into `block`.
	auto takeFrom = [&](size_t mark, awst::Block& block) {
		std::move(out.begin() + static_cast<std::ptrdiff_t>(mark), out.end(), std::back_inserter(block.body));
		out.resize(mark);
	};
	if (amount) value = pin("__self_value_", IntCoercion::checkedAmountToUint64(out, amount, _loc));
	auto const mark = out.size();
	auto self = ExecutionContext::appId(_ctx.typeMapper.program(), _loc);
	// Empty calldata is a bare call: receive(), else fallback().
	auto payload = _dataArg
		? callThroughCopy(_ctx, std::move(self), route, std::move(values), std::move(data),
			DelegateCall::Frame{std::move(value)}, _loc)
		: DelegateCall::submit(_ctx.typeMapper, std::move(self), awst::makeTupleExpression(
			_ctx.typeMapper.createType<awst::WTuple>(std::vector<awst::WType const*>{}, std::nullopt), _loc),
			_loc, out, DelegateCall::Frame{std::move(value)});
	if (_ctx.typeMapper.analysis().constructorSelfCalls(_ctx.currentContract.id()))
	{
		auto result = awst::Local::fresh("__self_return_", "InnerCallHandlers.selfCall", awst::WType::bytesType()).at(_loc);
		auto constructing = awst::makeBlock(_loc), running = awst::makeBlock(_loc);
		constructing->body.push_back(awst::makeAssignmentStatement(result, ApplicationCall::setReturnData(
			_ctx.typeMapper, awst::makeBytesConstant({}, _loc), _loc, constructing->body), _loc));
		takeFrom(mark, *running);
		running->body.push_back(awst::makeAssignmentStatement(result, std::move(payload), _loc));
		out.push_back(awst::makeIfElse(ExecutionContext::constructing(_ctx.typeMapper, _loc),
			std::move(constructing), std::move(running), _loc));
		payload = result;
	}
	if (!amount)
		return makeBoolBytesTuple(std::move(payload), _loc);

	auto ok = awst::Local::fresh("__self_ok_", "InnerCallHandlers.selfCall", awst::WType::boolType()).at(_loc);
	auto result = awst::Local::fresh("__self_return_", "InnerCallHandlers.selfCall", awst::WType::bytesType()).at(_loc);
	auto failed = awst::makeBlock(_loc), call = awst::makeBlock(_loc);
	failed->body.push_back(awst::makeAssignmentStatement(result, ApplicationCall::setReturnData(
		_ctx.typeMapper, awst::makeBytesConstant({}, _loc), _loc, failed->body), _loc));
	failed->body.push_back(awst::makeAssignmentStatement(ok, awst::makeFalse(_loc), _loc));
	takeFrom(callMark, *call);
	call->body.push_back(awst::makeAssignmentStatement(result, std::move(payload), _loc));
	call->body.push_back(awst::makeAssignmentStatement(ok, awst::makeTrue(_loc), _loc));
	auto balance = ExecutionContext::selfBalance(_ctx.typeMapper, _loc);
	if (amount->wtype == awst::WType::biguintType())
		balance = awst::makeUInt64ToBiguint(std::move(balance), _loc);
	out.push_back(awst::makeIfElse(awst::makeNumericCompare(amount, awst::NumericComparison::Gt, std::move(balance), _loc),
		std::move(failed), std::move(call), _loc));
	return awst::makeTupleExpression(boolBytesType(), _loc, {ok, result});
}

// ── Payment ──

/// `.transfer(x)` asserts the payment's success; `.send(x)` returns it.
std::shared_ptr<awst::Expression> handlePayment(
	ContractContext& _ctx, std::shared_ptr<awst::Expression> _receiver,
	std::shared_ptr<awst::Expression> _amount, bool _send, awst::SourceLocation const& _loc)
{
	if (_send)
		EvmFeaturePolicy::report(EvmFeature::LowLevelCallOutcome, _ctx.typeMapper.profile(), _loc);
	if (callsSelfThroughCopy(_ctx, _receiver.get()))
	{
		// To this contract: a bare self-call (receive(), else fallback()). Moves
		// nothing; x above the balance fails.
		auto call = std::dynamic_pointer_cast<awst::TupleExpression>(handleSelfCall(_ctx, nullptr, std::move(_amount), _loc));
		solAssert(call && call->items.size() == 2, "self-call result is not a (bool, bytes) tuple");
		auto ok = call->items[0];
		if (_send) return ok;
		_ctx.preEffects().push_back(awst::makeExpressionStatement(
			awst::makeAssert(std::move(ok), _loc, "transfer failed"), _loc));
		return awst::makeVoidConstant(_loc);
	}
	bool const construction = overlaySelfCallInConstruction(_ctx, _receiver.get());
	auto payment = awst::makeBlock(_loc);
	ApplicationCall::submitBareLowLevel(_ctx.typeMapper, std::move(_receiver), std::move(_amount), _loc, payment->body);
	std::shared_ptr<awst::Statement> transfer = std::move(payment);
	if (construction)
		transfer = awst::makeIfElse(awst::makeNot(ExecutionContext::constructing(_ctx.typeMapper, _loc), _loc),
			awst::makeBlock(_loc, {std::move(transfer)}), nullptr, _loc);
	_ctx.postEffects().push_back(std::move(transfer));
	return _send ? std::shared_ptr<awst::Expression>(awst::makeTrue(_loc)) : awst::makeVoidConstant(_loc);
}


std::shared_ptr<awst::Expression> handleCallWithValue(
	ContractContext& _ctx, std::shared_ptr<awst::Expression> _receiver,
	std::shared_ptr<awst::Expression> _amount, awst::SourceLocation const& _loc)
{
	EvmFeaturePolicy::report(EvmFeature::LowLevelCallOutcome, _ctx.typeMapper.profile(), _loc);
	if (callsSelfThroughCopy(_ctx, _receiver.get()))
		return handleSelfCall(_ctx, nullptr, std::move(_amount), _loc);
	auto data = ApplicationCall::submitBareLowLevel(_ctx.typeMapper, std::move(_receiver), std::move(_amount), _loc,
		_ctx.preEffects());
	return makeBoolBytesTuple(std::move(data), _loc);
}

// ── .delegatecall(data) ──

std::shared_ptr<awst::Expression> handleDelegatecall(
	ContractContext& _ctx,
	std::shared_ptr<awst::Expression> _receiver,
	solidity::frontend::FunctionCall const& _callNode,
	awst::SourceLocation const& _loc)
{
	auto const& profile = _ctx.typeMapper.profile();
	if (_ctx.typeMapper.program().delegateCalls)
	{
		// A failing delegated copy aborts the call instead of returning false.
		EvmFeaturePolicy::report(EvmFeature::LowLevelCallOutcome, profile, _loc);
		auto target = ApplicationTarget::requireApplication(
			ApplicationTarget::resolve(_ctx.typeMapper, std::move(_receiver), _loc), _loc);
		auto const* dataArg = _callNode.arguments()[0].get();
		auto const* route = copyRoute(_ctx, dataArg, false);
		std::vector<std::shared_ptr<awst::Expression>> values;
		auto data = evaluateCalldata(_ctx, dataArg, route, values, _loc);
		return makeBoolBytesTuple(callThroughCopy(_ctx, std::move(target), route, std::move(values),
			std::move(data), std::nullopt, _loc), _loc);
	}
	// AVM has no DELEGATECALL: every app has isolated storage, every inner txn
	// has its own caller. Without --delegate-calls this is a compile error unless
	// --allow-divergence delegatecall accepts it; then it fails at RUNTIME, on
	// reach, so a tree whose delegatecall is never reached (OZ Address.sol's
	// functionDelegateCall) still compiles (puya's DCE strips the unreached
	// body). Any delegatecall that actually EXECUTES dies with an explicit
	// message, never a silently wrong stub.
	EvmFeaturePolicy::report(EvmFeature::DelegateCall, _ctx.typeMapper.profile(), _loc);
	for (auto const& arg : _callNode.arguments())
		_ctx.evaluateForEffects(*arg, _loc);
	// assert(false) is a compile-time TERMINATOR: puya flags the statements
	// that consume the (bool, bytes) result as unreachable and rejects the
	// whole program. Use a runtime-opaque always-false condition —
	// Global.Round is never 0 on any chain, and puya cannot fold it.
	auto neverTrue = awst::makeNumericCompare(awst::makeGlobal("Round", awst::WType::uint64Type(), _loc),
		awst::NumericComparison::Eq,
		awst::makeIntegerConstant(uint64_t{0}, _loc), _loc);
	_ctx.queuePreExpression(awst::makeAssert(std::move(neverTrue), _loc,
		"delegatecall is not supported on AVM"), _loc);
	return makeBoolBytesTuple(awst::makeBytesConstant({}, _loc), _loc);
}

// ── .call(rawBytes) → inner app call ──

std::shared_ptr<awst::Expression> handleCallWithRawData(
	ContractContext& _ctx,
	std::shared_ptr<awst::Expression> _receiver,
	std::shared_ptr<awst::Expression> _dataBytes,
	std::shared_ptr<awst::Expression> _callValue,
	awst::SourceLocation const& _loc)
{
	EvmFeaturePolicy::report(EvmFeature::LowLevelCallOutcome, _ctx.typeMapper.profile(), _loc);
	if (_dataBytes->wtype == awst::WType::stringType())
		_dataBytes = awst::makeAsBytes(std::move(_dataBytes), _loc);

	// The opaque payload splits into [first 4 bytes, rest]. Native ARC4
	// arguments cannot be inferred from an EVM head/tail blob.
	if (_ctx.typeMapper.profile().contractAbi == ContractAbi::Arc4)
		Logger::instance().warning(
			"low-level .call(data) with an opaque payload: forwarding it as "
			"[selector, rest]. abi.encodeCall, abi.encodeWithSignature and "
			"abi.encodeWithSelector(X.f.selector, ...) build EVM calldata, which only "
			"the target's EVM compatibility routes (--evm-calldata-routes) or its "
			"fallback accept. An ARC-4 selector from a variable or msg.sig reaches "
			"the native ARC-4 route with an EVM ABI body, which it misdecodes. Call "
			"through a typed interface, or use --contract-abi evm.", _loc);
	auto result = ApplicationCall::submitRaw(_ctx.typeMapper, std::move(_receiver),
		std::move(_dataBytes), std::move(_callValue), _loc, _ctx.preEffects());
	return makeBoolBytesTuple(std::move(result), _loc);
}

/// The call-out of `.call/.staticcall(data)` once its data is evaluated: typed, empty or raw.
std::shared_ptr<awst::Expression> callOut(
	ContractContext& _ctx,
	std::shared_ptr<awst::Expression> _receiver,
	FunctionType const* route,
	std::vector<std::shared_ptr<awst::Expression>> values,
	std::shared_ptr<awst::Expression> dataExpr,
	std::shared_ptr<awst::Expression> _callValue,
	solidity::frontend::Expression const& _baseExpr,
	awst::SourceLocation const& _loc)
{
	if (auto const* function = route)
	{
		auto args = typedArc4Arguments(_ctx, *function, std::move(values), dataExpr, _loc);
		EvmFeaturePolicy::report(EvmFeature::LowLevelCallOutcome, _ctx.typeMapper.profile(), _loc);
		return makeBoolBytesTuple(pinArc4ReturnAsEvm(_ctx, *function, "__call_evm_return_", "InnerCallHandlers.evmReturn",
			ApplicationCall::submitLowLevel(_ctx.typeMapper, std::move(_receiver), std::move(_callValue), _loc,
				_ctx.preEffects(), [&](auto app, auto amount, auto& body) {
					ApplicationCall::submitWithValue(_ctx.typeMapper, app, std::move(args), amount, _loc, body, true, true);
				}), _loc), _loc);
	}
	if (isEmptyConstant(dataExpr.get()))
	{
		// Empty data still executes an application's receive/fallback.
		if (_callValue)
			return handleCallWithValue(_ctx, std::move(_receiver), std::move(_callValue), _loc);
		if (SolcConstFold::constantAddress(_baseExpr) == std::optional<solidity::u256>(0))
			return makeBoolBytesTuple(ApplicationCall::setReturnData(_ctx.typeMapper,
					awst::makeBytesConstant({}, _loc), _loc, _ctx.preEffects()), _loc);
		// Zero-value empty call: solc EXECUTES the callee (receive, or
		// fallback when no receive) — zero-arg inner app call.
		return handleCallWithValue(_ctx, std::move(_receiver), nullptr, _loc);
	}
	return handleCallWithRawData(_ctx, _receiver, std::move(dataExpr), std::move(_callValue), _loc);
}

/// `.call/.staticcall(data)` with a data argument — the encoded-call router:
/// self-calls through a copy, precompiles, typed encodings, empty data, raw data.
std::shared_ptr<awst::Expression> handleCallWithData(
	ContractContext& _ctx,
	std::shared_ptr<awst::Expression> _receiver,
	solidity::frontend::FunctionCall const& _callNode,
	std::shared_ptr<awst::Expression> _callValue,
	solidity::frontend::Expression const& _baseExpr,
	awst::SourceLocation const& _loc)
{
	using namespace solidity::frontend;

	auto const& dataArg = SolcFacts::unparenthesized(*_callNode.arguments()[0]);

	// A self-call is a real CALL through a copy of this program; its value
	// moves nothing. Precompiles have no account to pay: fail loud.
	if (callsSelfThroughCopy(_ctx, _receiver.get()))
	{
		// As any low-level call: the outcome is always success (a failure
		// aborts the transaction) and a STATICCALL is not enforced.
		EvmFeaturePolicy::report(EvmFeature::LowLevelCallOutcome, _ctx.typeMapper.profile(), _loc);
		return handleSelfCall(_ctx, &dataArg, std::move(_callValue), _loc);
	}
	auto const precompileAddr = detectPrecompileAddress(_baseExpr);
	if (_callValue && precompileAddr)
	{
		Logger::instance().error("`.call{value: ...}(data)` to a precompile address is not supported on AVM: "
			"precompiles have no account to pay. Split into a separate transfer + call.", _loc);
		_ctx.evaluateForEffects(dataArg, _loc);
		return makeBoolBytesTuple(awst::makeBytesConstant({}, _loc), _loc);
	}

	// .call(data) to known precompile address → route like .staticcall
	if (precompileAddr)
	{
		auto inputData = CallOperands::evaluate(_ctx, dataArg, _loc);
		auto result = evaluatePrecompile(_ctx.typeMapper, *precompileAddr, std::move(inputData),
			_loc, _ctx.preEffects());
		if (!result.data)
			return makeBoolBytesTuple(awst::makeBytesConstant({}, _loc), _loc);
		auto data = ApplicationCall::setReturnData(_ctx.typeMapper, std::move(result.data), _loc, _ctx.preEffects());
		if (!result.ok)
			return makeBoolBytesTuple(std::move(data), _loc);
		return awst::makeTupleExpression(boolBytesType(), _loc, {std::move(result.ok), std::move(data)});
	}

	auto const* route = namedArc4Route(_ctx, dataArg);
	std::vector<std::shared_ptr<awst::Expression>> values;
	auto dataOperand = route ? _ctx.lowerOperand([&] { return buildCalldata(_ctx, dataArg, route, values); })
		: _ctx.lower(dataArg);
	auto dataExpr = _ctx.emitSequencedOperand(
		std::move(dataOperand.effects), std::move(dataOperand.value), false, _loc);
	// Operands are evaluated first, as on EVM; only the call itself is skipped during construction.
	if (overlaySelfCallInConstruction(_ctx, _receiver.get()))
	{
		auto& out = _ctx.preEffects();
		if (_callValue)
			_callValue = awst::makePinned(out, "__self_amount_", "InnerCallHandlers.selfCall", std::move(_callValue), _loc);
		auto const mark = out.size();
		auto call = callOut(_ctx, std::move(_receiver), route, std::move(values), std::move(dataExpr),
			std::move(_callValue), _baseExpr, _loc);
		auto result = awst::Local::fresh("__self_return_", "InnerCallHandlers.selfCall", boolBytesType()).at(_loc);
		auto running = awst::makeBlock(_loc), constructing = awst::makeBlock(_loc);
		std::move(out.begin() + static_cast<std::ptrdiff_t>(mark), out.end(), std::back_inserter(running->body));
		out.resize(mark);
		running->body.push_back(awst::makeAssignmentStatement(result, std::move(call), _loc));
		constructing->body.push_back(awst::makeAssignmentStatement(result, makeBoolBytesTuple(
			ApplicationCall::setReturnData(_ctx.typeMapper, awst::makeBytesConstant({}, _loc), _loc, constructing->body), _loc), _loc));
		out.push_back(awst::makeIfElse(ExecutionContext::constructing(_ctx.typeMapper, _loc),
			std::move(constructing), std::move(running), _loc));
		return result;
	}
	return callOut(_ctx, std::move(_receiver), route, std::move(values), std::move(dataExpr), std::move(_callValue),
		_baseExpr, _loc);
}

} // namespace



std::shared_ptr<awst::Expression> tryHandleAddressCall(
	ContractContext& _ctx,
	std::shared_ptr<awst::Expression> _receiver,
	solidity::frontend::FunctionType::Kind _kind,
	solidity::frontend::FunctionCall const& _callNode,
	std::shared_ptr<awst::Expression> _callValue,
	solidity::frontend::Expression const& _baseExpr,
	awst::SourceLocation const& _loc)
{
	using Kind = solidity::frontend::FunctionType::Kind;
	switch (_kind)
	{
	case Kind::Transfer:
	case Kind::Send:
	{
		EvmFeaturePolicy::warnOfEtherUnits(*_callNode.arguments()[0], _loc);
		auto amount = CallOperands::evaluate(_ctx, *_callNode.arguments()[0], _loc);
		return handlePayment(_ctx, std::move(_receiver), std::move(amount), _kind == Kind::Send, _loc);
	}
	// .call(abi.encodeCall(...)) → inner app call
	// staticcall lowers IDENTICALLY to call on the AVM (an inner ApplicationCall txn): there is no
	// inner-txn read-only flag, so the EVM static (no-state-change) guarantee can't be enforced. Route
	// staticcall through the same handling as call and warn that "static" is not respected. (Precompile
	// staticcalls, self-calls, encodeCall/encodeWithSignature typed routing all come along for free.)
	// solc rejects {value:} on staticcall, so _callValue here implies BareCall.
	case Kind::BareCall:
	case Kind::BareStaticCall:
		return handleCallWithData(
			_ctx, std::move(_receiver), _callNode,
			std::move(_callValue), _baseExpr, _loc);
	case Kind::BareDelegateCall:
		return handleDelegatecall(_ctx, std::move(_receiver), _callNode, _loc);
	default:
		return nullptr;
	}
}

} // namespace puyasol::builder
