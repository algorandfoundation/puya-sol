/// @file ContractContext_Dispatch.cpp
/// The entry points of ContractContext that reach the construct lowerings.

#include "builder/context/ContractContext.h"
#include "builder/context/TranslationContext.h"
#include "builder/ast/MemoryOperand.h"
#include "builder/ast/ResolvedOperand.h"
#include "builder/ast/SolExpression.h"
#include "builder/ast/calls/SolAbiEncode.h"
#include "builder/ast/calls/SolInternalCall.h"
#include "builder/ast/exprs/SolAssignment.h"
#include "builder/memory/CalldataReference.h"
#include "builder/memory/MemoryReference.h"
#include "builder/solc/SolcFacts.h"
#include "builder/solc/SolcTypes.h"
#include "builder/storage/slot/EvmSlotLowering.h"
#include "builder/types/TypeMapper.h"

#include <libsolidity/ast/AST.h>
#include <libsolidity/ast/Types.h>

#include <algorithm>

namespace puyasol::builder
{

namespace
{

/// A storage struct, array, bytes or string, a storage pointer, a mapping: what an expression of this type
/// stands for is a place, and a mapping or what holds one has no value at all.
bool isStorageReference(solidity::frontend::Type const* _type)
{
	return _type && !_type->isValueType() && _type->dataStoredIn(solidity::frontend::DataLocation::Storage);
}

/// A storage reference, or a tuple with one among its components.
bool holdsStorageReference(solidity::frontend::Type const* _type)
{
	if (auto const* tuple = typeAs<solidity::frontend::TupleType>(_type))
		return std::ranges::any_of(tuple->components(), holdsStorageReference);
	return isStorageReference(_type);
}

} // namespace

std::shared_ptr<awst::Expression> ContractContext::buildValue(
	solidity::frontend::Expression const& _expr)
{
	if (auto const* call = SolcFacts::expressionAs<solidity::frontend::FunctionCall>(&_expr);
		call && SolcFacts::isMemoryEncoding(*call))
		return SolAbiEncode(*this, *call).toAwst();
	if (preserveMemoryObjects() && !_expr.annotation().willBeWrittenTo
		&& !_expr.annotation().type->isValueType()
		&& _expr.annotation().type->dataStoredIn(solidity::frontend::DataLocation::Memory)
		&& !SolcFacts::expressionAs<solidity::frontend::Assignment>(&_expr))
	{
		auto loc = makeLoc(_expr.location());
		std::shared_ptr<awst::Expression> fresh;
		auto object = ResolvedOperand(*this, scope(), _expr, loc).address(_expr.annotation().type, false, &fresh);
		if (fresh) return fresh;
		return MemoryReference::readArenaValue(*this, std::move(object.offset), _expr.annotation().type, loc);
	}
	return buildExpression(*this, _expr);
}

void ContractContext::evaluateForEffects(
	solidity::frontend::Expression const& _expr,
	awst::SourceLocation const& _loc)
{
	using namespace solidity::frontend;
	// What is discarded is lowered as what its type says it is. A tuple is discarded part by part: a part can
	// have no value (a storage reference, a member that is named and not called) and gets its own rule below.
	// So is a conditional between tuples that hold a storage reference.
	if (auto const* tuple = SolcFacts::expressionAs<TupleExpression>(&_expr); tuple && !tuple->isInlineArray())
	{
		for (auto const& component: tuple->components())
			if (component) evaluateForEffects(*component, makeLoc(component->location()));
		return;
	}
	if (auto const* type = _expr.annotation().type; typeAs<TupleType>(type) && holdsStorageReference(type))
	{
		if (auto const* conditional = SolcFacts::expressionAs<Conditional>(&_expr))
		{
			auto select = lowerSelect(*conditional, [&](Expression const& _branch) -> std::shared_ptr<awst::Expression> {
				evaluateForEffects(_branch, makeLoc(_branch.location()));
				return awst::makeVoidConstant(_loc);
			}, _loc);
			emitConditional(std::move(select.condition), std::move(select.whenTrue), std::move(select.whenFalse),
				awst::WType::voidType(), _loc);
			return;
		}
	}
	auto lowered = lowerOperand([&]() -> std::shared_ptr<awst::Expression> {
		if (auto const* call = SolcFacts::expressionAs<solidity::frontend::FunctionCall>(&_expr);
			call && SolcFacts::isMemoryEncoding(*call))
			return !preserveMemoryObjects() && SolcFacts::isBoundedMemoryEncoding(*call)
				? SolAbiEncode(*this, *call).toAwst() : SolAbiEncode(*this, *call).toReferenceAwst();
		if (_expr.annotation().type->dataStoredIn(solidity::frontend::DataLocation::CallData)
			&& ResolvedOperand(*this, scope(), _expr, _loc).coordinates())
			return nullptr;
		if (auto const* call = SolcFacts::expressionAs<solidity::frontend::FunctionCall>(&_expr);
			call && SolInternalCall::hasReferenceReturns(*call, typeMapper))
			return SolInternalCall(*this, *call).toReferenceAwst();
		if (auto const* assignment = SolcFacts::expressionAs<solidity::frontend::Assignment>(&_expr))
			return SolAssignment(*this, *assignment, false).toAwst();
		// A storage reference is its slot. Resolving it runs what the path runs (index checks, calls in keys,
		// the taken branch of a conditional) and reads nothing: a struct or an array is not copied out to be
		// dropped, and a mapping, or what holds one, has no value to copy. A call that returns one (`a.push()`,
		// a function returning a storage pointer) is built below as before: its value is the slot.
		if (isStorageReference(_expr.annotation().type) && ResolvedOperand::namesStoragePlace(_expr)
			&& !SolcFacts::expressionAs<FunctionCall>(&_expr))
			return ResolvedOperand(*this, scope(), _expr, _loc).slot(false);
		if (preserveMemoryObjects() && !_expr.annotation().type->isValueType()
			&& _expr.annotation().type->dataStoredIn(solidity::frontend::DataLocation::Memory))
			return ResolvedOperand(*this, scope(), _expr, _loc).address(_expr.annotation().type).offset;
		auto value = buildValue(_expr);
		return typeAs<solidity::frontend::TypeType>(_expr.annotation().type) ? nullptr : value;
	});
	awst::appendAll(preEffects(), lowered.effects.pre);
	if (lowered.value)
		queuePreExpression(std::move(lowered.value), _loc);
	awst::appendAll(preEffects(), lowered.effects.post);
}

} // namespace puyasol::builder
