/// @file PrecompileDispatch.cpp
/// Yul call operands are evaluated once before selecting the shared transport.

#include "builder/yul/AssemblyBuilder.h"
#include "builder/calls/DelegateCall.h"
#include "builder/types/ApplicationTarget.h"
#include "builder/avm/EvmFeaturePolicy.h"
#include "builder/calls/ApplicationCall.h"
#include "builder/calls/Precompile.h"
#include "Logger.h"
#include <libyul/AST.h>

#include <set>
#include <string>

namespace puyasol::builder
{

void AssemblyBuilder::handlePrecompileCall(
	solidity::yul::FunctionCall const& _call, std::string const& _assignTarget,
	awst::SourceLocation const& _loc,
	std::vector<std::shared_ptr<awst::Statement>>& _out, bool _isCall)
{
	solAssert(_call.arguments.size() == (_isCall ? 7u : 6u), "invalid Yul call argument count");
	bool const delegate = getFunctionName(_call.functionName) == "delegatecall";

	// Including the gas/value operands: ignoring a value never means that
	// its expression's effects may be skipped. Result operands come first.
	// No AVM call reads its gas operand, so `gas()` there needs no opt-in; any other operand is a limit the call
	// cannot keep, which the gas call option reports as for Solidity's `{gas: ...}`.
	auto const* gasCall = std::get_if<solidity::yul::FunctionCall>(&_call.arguments[0]);
	if (!(gasCall && gasCall->arguments.empty() && getFunctionName(gasCall->functionName) == "gas"))
		EvmFeaturePolicy::report(EvmFeature::CallGas, m_typeMapper.profile(), _loc);
	// A boolean address (Solady's `staticcall(gas(), eq(signatureLength, 65), ...)`) is 1 or 0 at run time:
	// precompile 1 (ecrecover), or the code-less address 0, which succeeds with no return data.
	static std::set<std::string> const comparisons{"eq", "lt", "gt", "slt", "sgt", "iszero"};
	auto const* addressCall = std::get_if<solidity::yul::FunctionCall>(&_call.arguments[1]);
	bool const booleanAddress = !delegate && addressCall && comparisons.count(getFunctionName(addressCall->functionName));
	auto args = buildCallOperands(_call, _out, /*_gasOperandIgnored=*/true);
	for (auto const& arg: args) if (!arg) return;
	m_frame.memWords.clear();
	size_t base = _isCall ? 3 : 2;
	auto outputSize = offsetToUint64(args[base + 3], _loc);
	auto outputOffset = EvmMemoryAccess::checkedMemoryRangeOffset(m_typeMapper,
		offsetToUint64(args[base + 2], _loc), outputSize, _loc, false);
	// The requested output window, even when the result is shorter: a constant one past the
	// modeled memory fails, and it counts toward msize when msize is tracked.
	_out.push_back(awst::makeExpressionStatement(outputOffset, _loc));
	auto input = readMemRangeDyn(args[base], args[base + 1], _loc, _out);
	auto address = awst::uint64Literal(args[1].get());
	bool const dynamicPrecompile = booleanAddress && !address;
	bool const precompile = !delegate && ((address && isPrecompileAddress(*address)) || dynamicPrecompile);
	// As Solidity's .call/.staticcall: static calls to an application are not enforced (a precompile changes
	// nothing); an application call's failure aborts (a precompile's result is local).
	if (!delegate && !_isCall && !precompile)
		EvmFeaturePolicy::report(EvmFeature::StaticCall, m_typeMapper.profile(), _loc);
	// A delegated copy's failure aborts too.
	if (!precompile)
		EvmFeaturePolicy::report(EvmFeature::LowLevelCallOutcome, m_typeMapper.profile(), _loc);
	std::shared_ptr<awst::Expression> result, ok;
	if (delegate)
		result = DelegateCall::submitRaw(m_typeMapper, ApplicationTarget::requireApplication(
			ApplicationTarget::resolve(m_typeMapper, args[1], _loc), _loc), input, _loc, _out);
	else if (precompile)
	{
		if (_isCall)
			_out.push_back(awst::makeAssertStatement(awst::makeNumericCompare(ensureBiguint(args[2], _loc), awst::NumericComparison::Eq,
					awst::makeBiguintConstant("0", _loc), _loc), _loc, "value-bearing precompile calls are not supported on AVM"));
		std::shared_ptr<awst::Expression> data;
		if (dynamicPrecompile)
		{
			// The boolean address, read once: precompile 1 runs only when it is 1. Address 0 has no code: an empty,
			// successful result, whatever the input (an always-successful precompile keeps ok null).
			auto isOne = args[1]->wtype == awst::WType::boolType() ? args[1]
				: std::shared_ptr<awst::Expression>(awst::makeNumericCompare(ensureBiguint(args[1], _loc),
					awst::NumericComparison::Ne, awst::makeBiguintConstant("0", _loc), _loc));
			auto run = awst::makeBlock(_loc);
			auto evaluated = evaluatePrecompile(m_typeMapper, 1, input, _loc, run->body);
			if (!evaluated.data) return;
			auto output = awst::Local::fresh("__precompile_output_", "PrecompileDispatch.booleanOutput",
				awst::WType::bytesType()).at(_loc);
			_out.push_back(awst::makeAssignmentStatement(output,
				awst::makeBytesConstant({}, _loc, awst::BytesEncoding::Base16, awst::WType::bytesType()), _loc));
			run->body.push_back(awst::makeAssignmentStatement(output, std::move(evaluated.data), _loc));
			if (evaluated.ok)
			{
				auto succeeded = awst::Local::fresh("__precompile_ok_", "PrecompileDispatch.booleanOk",
					awst::WType::boolType()).at(_loc);
				_out.push_back(awst::makeAssignmentStatement(succeeded, awst::makeBoolConstant(true, _loc), _loc));
				run->body.push_back(awst::makeAssignmentStatement(succeeded, std::move(evaluated.ok), _loc));
				ok = std::move(succeeded);
			}
			_out.push_back(awst::makeIfElse(std::move(isOne), std::move(run), nullptr, _loc));
			data = std::move(output);
		}
		else
		{
			auto evaluated = evaluatePrecompile(m_typeMapper, *address, input, _loc, _out);
			if (!evaluated.data) return;
			data = std::move(evaluated.data);
			ok = std::move(evaluated.ok);
		}
		result = ApplicationCall::setReturnData(m_typeMapper, std::move(data), _loc, _out);
	}
	else
	{
		auto amount = _isCall && awst::uint64Literal(args[2].get()) != 0 ? args[2] : nullptr;
		result = ApplicationCall::submitRaw(m_typeMapper, args[1], input, std::move(amount), _loc, _out);
	}
	// EVM copies min(outSize, result.size), never zero-filling the destination
	// tail. Return data retains the entire result independently of this window.
	auto length = awst::makeLen(result, _loc);
	auto copySize = awst::makeConditional(
		awst::makeNumericCompare(outputSize, awst::NumericComparison::Lt, length, _loc),
		outputSize, length, awst::WType::uint64Type(), _loc);
	writeMemRangeDyn(outputOffset,
		awst::makeExtract3(result, awst::makeZero(_loc), copySize, _loc), _loc, _out);
	emitPlainYulAssignment(_assignTarget, ok ? awst::makeUInt64ToBiguint(awst::makeAsUInt64(std::move(ok), _loc), _loc)
		: std::shared_ptr<awst::Expression>(awst::makeBiguintConstant("1", _loc)), _loc, _out);
}

} // namespace puyasol::builder
