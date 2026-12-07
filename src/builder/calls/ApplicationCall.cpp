#include "builder/calls/ApplicationCall.h"
#include "builder/avm/ReentryOverlay.h"
#include "builder/avm/ExecutionContext.h"
#include "builder/calls/NativePayment.h"
#include "builder/types/ApplicationTarget.h"
#include "builder/avm/BuildArtifacts.h"
#include "builder/solc/SourceAnalysis.h"
#include "builder/types/TypeMapper.h"
#include "builder/types/TypeCoercion.h"

#include <map>
#include "awst/StatementWalk.h"
#include "awst/Visit.h"
#include "builder/abi/EvmValueCodec.h"
#include "builder/abi/CallBoundary.h"
#include "builder/abi/EvmAbiEncode.h"
#include "builder/abi/EvmAbiDecode.h"
#include "builder/types/Arc4Defaults.h"
#include "awst/NameGen.h"

#include <libsolidity/ast/AST.h>

namespace puyasol::builder
{

namespace
{
/// The helper that captures a call's result: built by captureResult, found again by dropUnreadCaptures.
constexpr char captureHelper[] = "__puyasol_call_capture";
}

void ApplicationCall::returnRaw(TypeMapper& types, Expr bytes, awst::SourceLocation const& loc, Statements& out)
{
	out.push_back(awst::makeArc4ReturnLog(std::move(bytes), loc));
	out.push_back(ExecutionContext::approve(types, loc));
}

std::shared_ptr<awst::CreateInnerTransaction> ApplicationCall::callFields(TypeMapper& types, Expr onCompletion,
	awst::SourceLocation const& loc)
{
	auto call = awst::makeInnerTxnFields(6, loc);
	ExecutionContext::setSender(types, *call, loc);
	call->fields["OnCompletion"] = std::move(onCompletion);
	return call;
}

ApplicationCall::Expr ApplicationCall::encodeArguments(TypeMapper& types, Expr selector,
	std::vector<solidity::frontend::Type const*> const& parameters,
	std::vector<Expr> values, awst::SourceLocation const& loc, Statements& out)
{
	solAssert(parameters.size() == values.size(), "a call's argument count differs from its parameter count");
	auto arguments = awst::makeTupleExpression(nullptr, loc);
	arguments->items.push_back(std::move(selector));
	if (types.profile().contractAbi == ContractAbi::Evm)
		arguments->items.push_back(encodeEvmAbi(types, parameters, std::move(values), loc, out));
	else
		appendArc4Arguments(types, arguments->items, values.size(), [&](size_t i) {
			// Public parameters use call-boundary carriers, not aggregate widths.
			CallParameterPlan parameter;
			parameter.type = values[i]->wtype;
			setAbiWireType(parameter, types, parameters[i]);
			auto const* wire = types.mapToARC4Type(parameter.wireType);
			return std::pair{awst::makeAsBytes(valueToArc4(parameters[i], std::move(values[i]), wire, loc), loc),
				wire};
		}, loc);
	arguments->wtype = types.createType<awst::WTuple>(
		std::vector<awst::WType const*>(arguments->items.size(), awst::WType::bytesType()));
	return arguments;
}

void ApplicationCall::appendArc4Arguments(TypeMapper& types, std::vector<Expr>& items, size_t count,
	std::function<std::pair<Expr, awst::WType const*>(size_t)> const& item, awst::SourceLocation const& loc)
{
	bool const pack = count > 15;
	auto packed = awst::makeTupleExpression(nullptr, loc);
	std::vector<awst::WType const*> packedTypes;
	for (size_t i = 0; i < count; ++i)
	{
		auto [bytes, wire] = item(i);
		if (!pack || i < 14)
		{
			items.push_back(std::move(bytes));
			continue;
		}
		packed->items.push_back(awst::makeReinterpretCast(std::move(bytes), wire, loc));
		packedTypes.push_back(wire);
	}
	if (pack)
	{
		packed->wtype = types.createType<awst::WTuple>(packedTypes);
		items.push_back(awst::makeAsBytes(awst::makeARC4Encode(std::move(packed),
			types.createType<awst::ARC4Tuple>(std::move(packedTypes)), loc), loc));
	}
}

ApplicationCall::Expr ApplicationCall::submit(TypeMapper& types, Expr receiver,
	Expr arguments, Expr payment, awst::SourceLocation const& loc, Statements& out, bool resultUsed, bool exists)
{
	auto const& profile = types.profile();
	auto target = exists ? std::move(receiver)
		: ApplicationTarget::requireApplication(ApplicationTarget::resolve(types, std::move(receiver), loc), loc);
	// --reentrant-calls: calls back into a delegatable program during its call-out run in its next frame app.
	Expr frame;
	if (profile.reentrantCalls && types.program().delegatable)
		frame = ReentryOverlay::beginCallOut(types, loc, out);
	auto create = callFields(types, awst::makeOnCompletionConstant(awst::OnCompletionAction::NoOp, loc), loc);
	if (profile.reentrantCalls)
	{
		// A target calling out right now (somewhere up this call stack) is reached through its frame apps: the
		// chain its "__reentry" global starts (A -> F1 -> ...), followed to the first app not calling out.
		// One shared helper (__reentry_route): (app to call, Note).
		static awst::WTuple routeType({awst::WType::uint64Type(), awst::WType::bytesType()});
		std::vector<awst::SubroutineArgument> params{{"target", awst::WType::uint64Type(), loc}};
		auto id = outlinedHelper(types.artifacts(), "reentry:route", [] { return std::string("__reentry_route"); },
			std::move(params), &routeType, false, loc, [&](awst::Block& body) {
				auto app = awst::makeVarExpression("target", awst::WType::uint64Type(), loc);
				auto copy = awst::makePinned(body.body, "__reentry_copy_", "ApplicationCall.reentry",
					ExecutionContext::globalUintOr0(app, awst::makeUtf8BytesConstant(ExecutionContext::reentryKey, loc), loc), loc);
				auto hop = awst::makeBlock(loc);
				auto next = awst::makeEvalOnce(awst::makeIntrinsicCall("app_global_get_ex", awst::withFlag(awst::WType::uint64Type()), loc, {},
					{copy, awst::makeUtf8BytesConstant(ExecutionContext::reentryKey, loc)}), loc);
				auto stop = awst::makeBlock(loc, {awst::makeLoopExit(loc)});
				hop->body.push_back(awst::makeIfElse(awst::makeNot(awst::makeBoolBinOp(awst::makeTupleItem(next, 1, awst::WType::boolType(), loc),
					awst::BinaryBooleanOperator::And, awst::makeNumericCompare(awst::makeTupleItem(next, 0, awst::WType::uint64Type(), loc),
						awst::NumericComparison::Ne, awst::makeZero(loc), loc), loc), loc), std::move(stop), nullptr, loc));
				hop->body.push_back(awst::makeAssignmentStatement(copy, awst::makeTupleItem(next, 0, awst::WType::uint64Type(), loc), loc));
				body.body.push_back(awst::makeWhileLoop(awst::makeNumericCompare(copy, awst::NumericComparison::Ne,
					awst::makeZero(loc), loc), std::move(hop), loc));
				auto none = awst::makeBlock(loc, {awst::makeReturnStatement(
					awst::makeTupleExpression(&routeType, loc, {app, awst::makeBytesConstant({}, loc)}), loc)});
				body.body.push_back(awst::makeIfElse(awst::makeNumericCompare(copy, awst::NumericComparison::Eq,
					awst::makeZero(loc), loc), std::move(none), nullptr, loc));
				body.body.push_back(awst::makeReturnStatement(awst::makeTupleExpression(&routeType, loc, {copy,
					awst::makeConcat(awst::makeUtf8BytesConstant(ExecutionContext::reentryNote, loc), awst::makeItob(app, loc), loc)}), loc));
			});
		auto routeCall = awst::makeSubroutineCall(
			awst::SubroutineID{id}, &routeType, loc, {{std::nullopt, awst::makeAsUInt64(std::move(target), loc)}});
		auto route = awst::makePinned(out, "__reentry_route_", "ApplicationCall.reentry", std::move(routeCall), loc);
		create->fields["ApplicationID"] = awst::makeAsApplication(
			awst::makeTupleItem(route, 0, awst::WType::uint64Type(), loc), loc);
		create->fields["Note"] = awst::makeTupleItem(route, 1, awst::WType::bytesType(), loc);
	}
	else
		create->fields["ApplicationID"] = std::move(target);
	if (arguments) create->fields["ApplicationArgs"] = std::move(arguments);
	// --reentrant-calls: A's escrow goes to the frame the call-out may re-enter (native payments there)
	Expr escrowLent;
	if (frame)
	{
		// the payment may be shared with another branch (a native transfer's account arm): rekey a copy
		if (auto const* shared = dynamic_cast<awst::CreateInnerTransaction const*>(payment.get()))
			payment = std::make_shared<awst::CreateInnerTransaction>(*shared);
		escrowLent = ReentryOverlay::lendEscrow(types, frame, *create,
			dynamic_cast<awst::CreateInnerTransaction*>(payment.get()), loc, out);
	}
	std::vector<std::shared_ptr<awst::Expression>> group;
	if (payment) group.push_back(std::move(payment));
	group.push_back(std::move(create));
	out.push_back(awst::makeSubmitStatement(std::move(group), loc));
	if (frame)
	{
		// The call's return data first: the merge reads boxes, but the frame's records come back first.
		auto captured = capture(types, loc, out);
		ReentryOverlay::reclaimEscrow(types, std::move(escrowLent), loc, out);
		ReentryOverlay::endCallOut(types, std::move(frame), loc, out);
		return captured;
	}
	return capture(types, loc, out, resultUsed);
}

void ApplicationCall::submitBare(TypeMapper& types, Expr app, Expr amount, awst::SourceLocation const& loc,
	Statements& out)
{
	submit(types, app, nullptr,
		amount ? paymentFields(types, ApplicationTarget::existingEscrow(app, loc), amount, loc) : nullptr, loc, out,
		false, true);
}

ApplicationCall::Expr ApplicationCall::submitWithValue(TypeMapper& types, Expr receiver,
	Expr arguments, Expr value, awst::SourceLocation const& loc, Statements& out, bool resultUsed, bool exists)
{
	Expr payment;
	if (value)
	{
		receiver = awst::makeEvalOnce(std::move(receiver), loc);
		payment = exists ? paymentFields(types, ApplicationTarget::existingEscrow(receiver, loc),
				IntCoercion::checkedAmountToUint64(out, std::move(value), loc), loc)
			: buildNativePayment(types, out, receiver, std::move(value), loc);
	}
	return submit(types, std::move(receiver), std::move(arguments), std::move(payment), loc, out, resultUsed, exists);
}

ApplicationCall::Expr ApplicationCall::submitRaw(TypeMapper& types, Expr receiver,
	Expr bytes, Expr amount, awst::SourceLocation const& loc, Statements& out)
{
	auto input = awst::makePinned(out, "__raw_input_", "ApplicationCall.rawInput", std::move(bytes), loc);
	auto pin = [&](Expr value) {
		return awst::makePinned(out, "__raw_operand_", "ApplicationCall.rawOperand", std::move(value), loc);
	};
	receiver = pin(std::move(receiver));
	if (amount) amount = pin(std::move(amount));
	return submitLowLevel(types, receiver, amount, loc, out, [&](Expr app, Expr value, Statements& body) {
		auto empty = awst::makeBlock(loc), nonEmpty = awst::makeBlock(loc);
		submitBare(types, app, value, loc, empty->body);
		submitWithValue(types, app, splitPayload(types, input, loc), value, loc, nonEmpty->body, true, true);
		body.push_back(awst::makeIfElse(awst::makeNumericCompare(awst::makeLen(input, loc),
			awst::NumericComparison::Eq, awst::makeZero(loc), loc), std::move(empty), std::move(nonEmpty), loc));
	});
}

ApplicationCall::Expr ApplicationCall::submitLowLevel(TypeMapper& types, Expr receiver, Expr amount,
	awst::SourceLocation const& loc, Statements& out, std::function<void(Expr, Expr, Statements&)> const& run)
{
	receiver = awst::makePinnedUnlessTrivial(out, "__raw_operand_", "ApplicationCall.rawOperand", std::move(receiver), loc);
	// One amount check for both paths.
	if (amount) amount = awst::makePinnedUnlessTrivial(out, "__raw_operand_", "ApplicationCall.rawOperand",
		IntCoercion::checkedAmountToUint64(out, std::move(amount), loc), loc);
	auto id = awst::makePinned(out, "__raw_operand_", "ApplicationCall.rawOperand",
		ApplicationTarget::resolve(types, receiver, loc), loc);
	auto call = awst::makeBlock(loc), noCode = awst::makeBlock(loc);
	run(awst::makeAsApplication(id, loc), amount, call->body);
	noCode->body.push_back(buildNoCodeTransfer(types, receiver, id, amount, loc));
	out.push_back(awst::makeIfElse(ApplicationTarget::exists(id, loc), std::move(call), std::move(noCode), loc));
	// A fresh read: a pin no one reads does not keep the capture (dropUnreadCaptures).
	auto data = awst::makePinned(out, "__return_data_", "ApplicationCall.returnData", returnData(types, loc), loc);
	return awst::makeVarExpression(data->name, data->wtype, loc);
}

ApplicationCall::Expr ApplicationCall::submitBareLowLevel(TypeMapper& types, Expr receiver, Expr amount,
	awst::SourceLocation const& loc, Statements& out)
{
	return submitLowLevel(types, std::move(receiver), std::move(amount), loc, out,
		[&](Expr app, Expr value, Statements& body) { submitBare(types, app, value, loc, body); });
}

ApplicationCall::Expr ApplicationCall::capture(TypeMapper& types,
	awst::SourceLocation const& loc, Statements& out, bool resultUsed)
{
	// One shared subroutine: the return-record capture is ~22 opcodes, not
	// worth repeating at every external call site (itxn fields survive callsub). A
	// module-level helper, since user function bodies are not contract methods.
	auto& arts = types.artifacts();
	auto captured = [&](Statements& sink) {
		auto log = awst::makeEvalOnce(awst::makeConditional(
			awst::makeNumericCompare(awst::makeItxn("NumLogs", awst::WType::uint64Type(), loc),
				awst::NumericComparison::Gt, awst::makeZero(loc), loc),
			awst::makeItxn("LastLog", awst::WType::bytesType(), loc),
			awst::makeBytesConstant({}, loc), awst::WType::bytesType(), loc), loc);
		auto prefixed = awst::makeConditional(
			awst::makeNumericCompare(awst::makeLen(log, loc), awst::NumericComparison::Gte,
				awst::makeIntegerConstant("4", loc), loc),
			awst::makeBytesComparison(awst::makeExtract(log, 0, 4, loc), awst::EqualityComparison::Eq,
				awst::makeBytesConstant({0x15, 0x1f, 0x7c, 0x75}, loc), loc),
			awst::makeFalse(loc), awst::WType::boolType(), loc);
		return setReturnData(types, awst::makeConditional(prefixed,
			awst::makeExtract(log, 4, 0, loc), awst::makeBytesConstant({}, loc),
			awst::WType::bytesType(), loc), loc, sink);
	};
	auto const id = outlinedHelper(arts, "call-capture", [] { return std::string(captureHelper); },
		{}, awst::WType::bytesType(), /*_pure=*/false, loc,
		[&](awst::Block& body) { body.body.push_back(awst::makeReturnStatement(captured(body.body), loc)); });
	arts.noteScratchUse(ScratchLayout::returnDataSlot);
	if (!resultUsed)
	{
		out.push_back(awst::makeExpressionStatement(
			awst::makeSubroutineCall(awst::SubroutineID{id}, awst::WType::bytesType(), loc), loc));
		return awst::makeBytesConstant({}, loc);
	}
	return awst::makePinned(out, "__return_data_", "ApplicationCall.returnData",
		awst::makeSubroutineCall(awst::SubroutineID{id}, awst::WType::bytesType(), loc), loc);
}

void ApplicationCall::dropUnreadCaptures(std::vector<std::shared_ptr<awst::RootNode>>& roots)
{
	auto const isHelperCall = [&](awst::Expression const& e) {
		auto const* id = awst::subroutineIdOf(e);
		return id && id->target == captureHelper;
	};
	auto const isLoad = [](awst::Expression const& e) {
		auto const* call = dynamic_cast<awst::IntrinsicCall const*>(&e);
		return call && call->opCode == "load" && call->immediates.size() == 1
			&& call->immediates[0] == std::variant<std::string, int>{ScratchLayout::returnDataSlot};
	};
	// A pin `t = load` whose local appears nowhere else reads nothing: Puya drops it.
	bool read = false;
	auto scan = [&](awst::Block& body) {
		std::map<std::string, int> occurrences;
		std::map<awst::Expression const*, std::string> pinned;
		std::function<void(awst::Block&)> pins = [&](awst::Block& block) {
			for (auto& s: block.body)
			{
				auto const* assign = dynamic_cast<awst::AssignmentStatement const*>(s.get());
				auto const* target = assign ? dynamic_cast<awst::VarExpression const*>(assign->target.get()) : nullptr;
				if (target && assign->value && isLoad(*assign->value)) pinned[assign->value.get()] = target->name;
				awst::forEachChildBlock(*s, [&](awst::Block& child, bool) { pins(child); });
			}
		};
		pins(body);
		std::vector<awst::Expression const*> loads;
		awst::visitExpressions(body, [&](awst::Expression& e) {
			if (auto const* var = dynamic_cast<awst::VarExpression const*>(&e)) ++occurrences[var->name];
			else if (isLoad(e)) loads.push_back(&e);
		});
		for (auto const* load: loads)
			if (auto const found = pinned.find(load); found == pinned.end() || occurrences[found->second] > 1) read = true;
	};
	std::function<void(awst::Block&)> prune = [&](awst::Block& block) {
		std::erase_if(block.body, [&](std::shared_ptr<awst::Statement> const& s) {
			auto const* statement = dynamic_cast<awst::ExpressionStatement const*>(s.get());
			return statement && statement->expr && isHelperCall(*statement->expr);
		});
		for (auto& s: block.body) awst::forEachChildBlock(*s, [&](awst::Block& child, bool) { prune(child); });
	};
	auto const forEachBody = [&](auto&& fn) {
		awst::forEachRootBody(roots, [&](awst::Block& _body, std::vector<awst::SubroutineArgument> const&, awst::Subroutine* _sub) {
			if (!_sub || _sub->id != captureHelper) fn(_body);
		});
	};
	forEachBody(scan);
	if (read) return;
	forEachBody(prune);
}

ApplicationCall::Expr ApplicationCall::setReturnData(TypeMapper& types, Expr bytes,
	awst::SourceLocation const& loc, Statements& out)
{
	types.artifacts().noteScratchUse(ScratchLayout::returnDataSlot);
	auto value = awst::Local::fresh("__return_data_", "ApplicationCall.returnData", awst::WType::bytesType()).at(loc);
	out.push_back(awst::makeAssignmentStatement(value, std::move(bytes), loc));
	out.push_back(awst::makeExpressionStatement(
		awst::makeStoreSlot(ScratchLayout::returnDataSlot, value, loc), loc));
	return value;
}

ApplicationCall::Expr ApplicationCall::returnData(TypeMapper& types, awst::SourceLocation const& loc)
{
	types.artifacts().noteScratchUse(ScratchLayout::returnDataSlot);
	return awst::makeLoadSlot(ScratchLayout::returnDataSlot, loc);
}

bool ApplicationCall::returnDataRead(TypeMapper& types)
{
	return types.program().reaches(types.analysis().callablesReadingReturnData);
}

ApplicationCall::Expr ApplicationCall::splitPayload(TypeMapper& types, Expr bytes,
	awst::SourceLocation const& loc)
{
	bytes = awst::makeEvalOnce(std::move(bytes), loc);
	auto hasSelector = awst::makeNumericCompare(awst::makeLen(bytes, loc),
		awst::NumericComparison::Gte, awst::makeIntegerConstant("4", loc), loc);
	auto selector = awst::makeConditional(hasSelector, awst::makeExtract(bytes, 0, 4, loc),
		bytes, awst::WType::bytesType(), loc);
	auto body = awst::makeConditional(hasSelector, awst::makeExtract(bytes, 4, 0, loc),
		awst::makeBytesConstant({}, loc), awst::WType::bytesType(), loc);
	return awst::makeTupleExpression(types.createType<awst::WTuple>(
		std::vector<awst::WType const*>{awst::WType::bytesType(), awst::WType::bytesType()}), loc, {std::move(selector), std::move(body)});
}

} // namespace puyasol::builder
