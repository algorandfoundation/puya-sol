#include "builder/avm/AppCodeSizeLowering.h"
#include "builder/avm/ExecutionContext.h"

#include "awst/NameGen.h"
#include "builder/types/TypeMapper.h"
#include "builder/solc/SourceAnalysis.h"
#include "AvmLimits.h"
#include <libsolidity/ast/AST.h>

namespace puyasol::builder
{

std::shared_ptr<awst::Expression> lowerAppCodeSize(
	TypeMapper& _typeMapper,
	std::shared_ptr<awst::Expression> _application,
	awst::SourceLocation const& _loc,
	std::vector<std::shared_ptr<awst::Statement>>& _effects,
	bool _inConstructor)
{
	using namespace awst;
	std::string const prefix = awst::NameGen::local("__app_code_", "AppCodeSizeLowering.s_idCounter", 1);
	auto id = [&] { return makeVarExpression(prefix + "_id", WType::uint64Type(), _loc); };
	auto size = [&] { return makeVarExpression(prefix + "_size", WType::uint64Type(), _loc); };
	_effects.push_back(makeAssignmentStatement(id(), makeAsUInt64(std::move(_application), _loc), _loc));
	_effects.push_back(makeAssignmentStatement(size(), makeZero(_loc), _loc));

	// AVM reference zero aliases self, not an EOA. Construction also has no
	// deployed self code. Apply both guards here for Solidity and Yul callers.
	std::shared_ptr<Expression> readable = makeNumericCompare(id(), NumericComparison::Ne, makeZero(_loc), _loc);
	auto notSelf = [&] {
		return makeNumericCompare(
			makeConditional(readable, id(), ExecutionContext::appId(_typeMapper.program(), _loc),
				WType::uint64Type(), _loc), NumericComparison::Ne,
			ExecutionContext::appId(_typeMapper.program(), _loc), _loc);
	};
	auto const& analysis = _typeMapper.analysis();
	if (_inConstructor)
		readable = notSelf();
	// Code reachable from the constructor (an internal function): self
	// has no code while it runs — at creation or in __postInit.
	else if (analysis.constructorReadsCode(_typeMapper.program().contract().id()))
	{
		auto other = notSelf(); // reads `readable` before it moves
		readable = makeBoolBinOp(std::move(readable), BinaryBooleanOperator::And,
			makeBoolBinOp(makeNot(ExecutionContext::underConstruction(_typeMapper, _loc), _loc),
				BinaryBooleanOperator::Or, std::move(other), _loc), _loc);
	}

	auto const* tupleType = withFlag(WType::uint64Type());
	auto tuple = [&] { return makeVarExpression(prefix + "_query", tupleType, _loc); };
	auto body = makeBlock(_loc);
	body->body.push_back(makeAssignmentStatement(tuple(),
		makeAppParamsGet("AppExtraProgramPages", id(), tupleType, _loc), _loc));
	auto capacity = makeUInt64BinOp(makeUInt64BinOp(
		makeTupleItem(tuple(), 0, WType::uint64Type(), _loc),
		UInt64BinaryOperator::Add, makeIntegerConstant(1, _loc), _loc),
		UInt64BinaryOperator::Mult, makeIntegerConstant(avm::maxAppProgramLen, _loc), _loc);
	// Consume the tuple immediately in this branch. Only a scalar escapes into
	// the surrounding expression, including Yul memory/returndata expressions.
	body->body.push_back(makeAssignmentStatement(size(), makeConditional(
		makeTupleItem(tuple(), 1, WType::boolType(), _loc), std::move(capacity),
		makeZero(_loc), WType::uint64Type(), _loc), _loc));
	_effects.push_back(makeIfElse(std::move(readable), std::move(body), nullptr, _loc));
	return size();
}

} // namespace puyasol::builder
