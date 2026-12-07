/// @file UserFunctionOps.cpp
/// Calls to user-defined Yul functions (all lowered as subroutines).

#include "builder/yul/AssemblyBuilder.h"
#include "builder/solc/PreparedAssembly.h"
#include "builder/types/CalldataLocals.h"
#include "awst/NameGen.h"
#include "Logger.h"

#include <string>
#include <libyul/AST.h>
#include <libyul/Dialect.h>

namespace puyasol::builder
{

std::vector<awst::WType const*> AssemblyBuilder::yulFunctionResults(
	solidity::yul::FunctionDefinition const& _function) const
{
	std::vector<awst::WType const*> items(_function.returnVariables.size(), awst::WType::biguintType());
	if (m_context->assembly->facts.terminatingFunctions.count(_function.name.str()))
		items.insert(items.end(), {awst::WType::boolType(), awst::WType::uint64Type(), awst::WType::uint64Type()});
	return items;
}

awst::WType const* AssemblyBuilder::yulFunctionReturnType(std::vector<awst::WType const*> const& _items)
{
	return _items.empty() ? awst::WType::voidType() : _items.size() == 1 ? _items.front()
		: m_typeMapper.createType<awst::WTuple>(_items);
}

std::shared_ptr<awst::Expression> AssemblyBuilder::handleUserFunctionCall(
	solidity::yul::FunctionCall const& _call,
	awst::SourceLocation const& _loc,
	std::vector<std::shared_ptr<awst::Statement>>& _out
)
{
	auto const _name = getFunctionName(_call.functionName);
	m_frame.yulSubReturnTemps.clear(); // an early (error) return publishes none
	auto _args = buildCallOperands(_call, _out);
	for (auto const& arg: _args)
		if (!arg) return nullptr;

	// Every reachable Yul function is a subroutine (puya may still inline it);
	// solc checked the name and the arity.
	auto const& facts = m_context->assembly->facts;
	auto const& funcDef = *facts.functions.at(_name);

	bool const terminating = facts.terminatingFunctions.count(_name);
	size_t const nRet = funcDef.returnVariables.size();
	auto const itemTypes = yulFunctionResults(funcDef);
	awst::WType const* callRetType = yulFunctionReturnType(itemTypes);
	auto call = awst::makeSubroutineCall(awst::SubroutineID{m_context->yulFuncSubroutineIds.at(_name)}, callRetType, _loc);
	for (auto const& a: _args)
		awst::pushCallArg(call->args, ensureBiguint(a, _loc));
	if (facts.calldataFunctions.count(_name))
		awst::pushCallArg(call->args,
			CalldataLocals::blob(_loc));
	if (facts.memoryWritingFunctions.count(_name))
		m_frame.memWords.clear();

	int callId = (awst::NameGen::next("UserFunctionOps.s_yulCallId") + 1);
	if (itemTypes.empty())
	{
		_out.push_back(awst::makeExpressionStatement(call, _loc));
		return awst::makeVoidConstant(_loc);
	}

	// Fresh temps __yulret_<id>_<i>: decoupled from the function's return-var names
	// so a recursive call can't clobber the caller's live values. Callers map the
	// value temps via m_frame.yulSubReturnTemps.
	std::shared_ptr<awst::Expression> resultSrc = itemTypes.size() == 1 ? std::shared_ptr<awst::Expression>(call)
		: awst::makeSingleEvaluation(call, callRetType, callId, _loc);
	std::vector<std::string> temps;
	for (size_t i = 0; i < itemTypes.size(); ++i)
	{
		std::string t = awst::generatedName("__yulret_") + std::to_string(callId) + "_" + std::to_string(i);
		auto value = itemTypes.size() == 1 ? resultSrc
			: awst::makeTupleItem(resultSrc, static_cast<int>(i), itemTypes[i], _loc);
		_out.push_back(awst::makeAssignmentStatement(awst::makeVarExpression(t, itemTypes[i], _loc), std::move(value), _loc));
		temps.push_back(std::move(t));
	}
	m_frame.yulSubReturnTemps.assign(temps.begin(), temps.begin() + static_cast<std::ptrdiff_t>(nRet));

	if (terminating)
	{
		// The callee ended the call: finish it here, where the frame is known
		// (a Yul caller passes the region up; a Solidity frame returns it).
		auto temp = [&](size_t i) { return awst::makeVarExpression(temps[nRet + i], itemTypes[nRet + i], _loc); };
		auto halted = awst::makeBlock(_loc);
		bool const savedHalt = m_frame.haltEmitted;
		if (m_frame.yulSubroutine)
			emitYulSubroutineReturn(_loc, halted->body, std::make_pair(temp(1), temp(2)));
		else
			handleReturn({temp(1), temp(2)}, _loc, halted->body);
		m_frame.haltEmitted = savedHalt;
		_out.push_back(awst::makeIfElse(temp(0), std::move(halted), nullptr, _loc));
	}

	if (nRet == 1)
		return awst::makeVarExpression(m_frame.yulSubReturnTemps[0], awst::WType::biguintType(), _loc);
	return nullptr;
}

} // namespace puyasol::builder
