#include "builder/context/ContractContext.h"

#include <liblangutil/Exceptions.h>

#include "awst/NameGen.h"
#include "builder/context/TranslationContext.h"
#include "builder/solc/SourceAnalysis.h"
#include "builder/types/TypeMapper.h"
// Uses solc AST/Type definitions directly; the hub headers only
// forward-declare them.
#include <libsolidity/ast/AST.h>

namespace puyasol::builder
{

ContractContext::ContractContext(
	TypeMapper& _typeMapper,
	StorageMapper& _storageMapper,
	std::string const& _sourceFile,
	std::string const& _contractName,
	std::unordered_set<std::string> const& _overloadedNames,
	FunctionPointerRegistry& _functionPointers,
	solidity::frontend::ContractDefinition const& _currentContract,
	StorageLayout const& _storageLayout
)
	: typeMapper(_typeMapper),
	  storageMapper(_storageMapper),
	  storageLayout(_storageLayout),
	  sourceFile(_sourceFile),
	  contractName(_contractName),
	  currentContract(_currentContract),
	  overloadedNames(_overloadedNames),
	  functionPointers(_functionPointers)
{
}
bool ContractContext::viaIRSequencing() const
{
	return typeMapper.profile().viaIRSequencing;
}


ContractContext::~ContractContext() = default;

bool ContractContext::preserveMemoryObjects() const
{
	auto callable = currentScope ? currentScope->callableId() : 0;
	return !typeMapper.program().memoryPromotion || (callable
		? typeMapper.program().memoryObservingCallables.contains(callable)
		: typeMapper.program().preserveMemoryObjects);
}

bool ContractContext::rawMemoryWriterInContext() const
{
	auto callable = currentScope ? currentScope->callableId() : 0;
	return callable ? typeMapper.program().memoryWritingCallables.contains(callable)
		: typeMapper.program().hasRawOrTemporaryMemoryWrites;
}

Context& ContractContext::scope() const
{
	solAssert(currentScope, "expression lowering requires an active scope");
	return *currentScope;
}

awst::SourceLocation ContractContext::makeLoc(solidity::langutil::SourceLocation const& _location) const
{
	return typeMapper.sourceMap().toAwstLoc(sourceFile, _location);
}

ContractContext::LoweredExpression ContractContext::lower(solidity::frontend::Expression const& _expr)
{
	if (m_handed && m_handed->first == &_expr)
	{
		auto lowered = std::move(m_handed->second);
		m_handed.reset();
		return lowered;
	}
	return lowerOperand([&] { return buildValue(_expr); });
}

std::shared_ptr<awst::Expression> ContractContext::buildExpr(
	solidity::frontend::Expression const& _expr)
{
	auto lowered = lower(_expr);
	restoreOperandDeltas(std::move(lowered.effects));
	return std::move(lowered.value);
}

std::vector<std::shared_ptr<awst::Statement>> ContractContext::takePostEffects()
{
	return std::exchange(activeEffects().post, {});
}

std::vector<std::shared_ptr<awst::Statement>> ContractContext::takePreEffects()
{
	return std::exchange(activeEffects().pre, {});
}

void ContractContext::appendEffectsTo(
	std::vector<std::shared_ptr<awst::Statement>>& _out)
{
	awst::appendAll(_out, takePreEffects());
	awst::appendAll(_out, takePostEffects());
}

std::shared_ptr<awst::Expression> ContractContext::emitSequencedOperand(
	OperandDeltas&& _d,
	std::shared_ptr<awst::Expression> _value,
	bool _pin,
	awst::SourceLocation const& _loc)
{
	awst::appendAll(preEffects(), _d.pre);
	if (_pin && _value && !awst::isConstantExpression(_value.get()) && _value->wtype
		&& _value->wtype != awst::WType::voidType())
		_value = awst::makePinned(preEffects(), "__seq_", "ContractContext.seqCounter", std::move(_value), _loc);
	awst::appendAll(preEffects(), _d.post);
	return _value;
}

std::vector<std::shared_ptr<awst::Expression>> ContractContext::takeOperands(
	std::vector<Operand> _operands,
	awst::SourceLocation const& _loc)
{
	std::vector<std::shared_ptr<awst::Expression>> values;
	for (auto& operand: _operands)
		if (operand.asLowered)
		{
			restoreOperandDeltas(std::move(operand.lowered.effects));
			values.push_back(std::move(operand.lowered.value));
		}
		else
			values.push_back(takeOperand(std::move(operand.lowered), _loc));
	return values;
}

ContractContext::Select ContractContext::lowerSelect(solidity::frontend::Conditional const& _conditional,
	std::function<std::shared_ptr<awst::Expression>(solidity::frontend::Expression const&)> const& _branch,
	awst::SourceLocation const& _loc)
{
	Select select;
	select.condition = takeOperand(lower(_conditional.condition()), _loc);
	select.whenTrue = lowerOperand([&] { return _branch(_conditional.trueExpression()); });
	select.whenFalse = lowerOperand([&] { return _branch(_conditional.falseExpression()); });
	return select;
}

std::shared_ptr<awst::Expression> ContractContext::emitConditional(
	std::shared_ptr<awst::Expression> _condition,
	LoweredValue<std::shared_ptr<awst::Expression>> _true,
	LoweredValue<std::shared_ptr<awst::Expression>> _false,
	awst::WType const* _type,
	awst::SourceLocation const& _loc)
{
	// A void conditional (`c ? _pause() : _unpause();`, `return c ? f() : g();` in a
	// function returning nothing: solc types both branches as the empty tuple) has no
	// value for a conditional expression to select; it is always an if/else of its
	// branches as statements, below.
	if (_true.effects.empty() && _false.effects.empty() && _type != awst::WType::voidType())
		return awst::makeConditional(std::move(_condition), std::move(_true.value),
			std::move(_false.value), _type, _loc);
	auto result = awst::Local::fresh("__cond_", "ContractContext.conditional", _type).at(_loc);
	auto block = [&](auto branch) {
		if (_type != awst::WType::voidType())
			return makeScopedResultBlock(std::move(branch.effects.pre), result,
				std::move(branch.value), _loc, std::move(branch.effects.post));
		auto out = awst::makeBlock(_loc);
		out->body = std::move(branch.effects.pre);
		out->body.push_back(awst::makeExpressionStatement(std::move(branch.value), _loc));
		for (auto& stmt: branch.effects.post) out->body.push_back(std::move(stmt));
		return out;
	};
	preEffects().push_back(awst::makeIfElse(std::move(_condition),
		block(std::move(_true)), block(std::move(_false)), _loc));
	if (_type == awst::WType::voidType()) return awst::makeVoidConstant(_loc);
	return result;
}

} // namespace puyasol::builder
