/// @file SolAssignmentTuple.cpp — ordered tuple assignment lowering.
#include "builder/memory/MemoryReference.h"
#include "builder/ast/exprs/SolAssignment.h"
#include "builder/storage/slot/SlotHandleAccess.h"
#include "builder/ast/ResolvedLValue.h"
#include "builder/yul/AssemblyBoundary.h"
#include "builder/memory/CalldataReference.h"
#include "builder/solc/SolcFacts.h"

#include "builder/storage/slot/EvmSlotLowering.h"
#include "awst/NameGen.h"
#include "builder/ast/values/AssignmentHelper.h"
#include "builder/types/TypeMapper.h"
#include "builder/types/ConversionPlan.h"
#include "builder/types/EncodedSize.h"
#include "builder/memory/EvmMemoryCodec.h"
#include "builder/solc/SolcTypes.h"

#include "Logger.h"

#include <libsolidity/ast/AST.h>

namespace puyasol::builder
{

using namespace solidity::frontend;
/// Tuple-returning call RHS (`(a,b) = f()`): cache in a temp so each TupleItem reads the cached tuple instead of re-running the call.
std::shared_ptr<awst::Expression> SolAssignment::snapshotTupleCallRhs(
	std::shared_ptr<awst::Expression> _value)
{
	if ((dynamic_cast<awst::SubroutineCallExpression const*>(_value.get())
			|| dynamic_cast<awst::SubmitInnerTransaction const*>(_value.get()))
		&& wtypeAs<awst::WTuple>(_value->wtype))
	{
		auto const loc = _value->sourceLocation;
		return awst::makePinned(m_ctx.preEffects(), "__call_tuple_tmp_", "SolAssignmentTuple.s_callTupleCounter",
			std::move(_value), loc);
	}
	return _value;
}

std::shared_ptr<awst::Expression> SolAssignment::pinLiteralTupleRhs(
	std::shared_ptr<awst::Expression> _value)
{
	// Literal tuple RHS: materialise the WHOLE right-hand side into temps
	// before any store — solc's rule, no conditions in it
	// (IRGeneratorForStatements::visit(Assignment) accepts the RHS before it
	// looks at the LHS; writeToLValue(IRLValue::Tuple) stores right-to-left).
	// This is what makes `(a, b) = (b, a)` a real swap and keeps side-effecting
	// items single-evaluation. Storage references are runtime slot handles,
	// so every item is pinned.
	if (auto const* rhsTuple = dynamic_cast<awst::TupleExpression const*>(_value.get());
		rhsTuple && !rhsTuple->items.empty())
	{
		// A pre-effect (not a post-effect): post-effects insert AFTER the current statement, leaving temps
		// unassigned when the bare tuple reads them — puya DCEs the assignments and leaks raw call return
		// values on the stack.
		std::vector<std::shared_ptr<awst::Expression>> temps;
		for (auto const& item: rhsTuple->items)
			temps.push_back(awst::makePinned(m_ctx.preEffects(), "__tuple_tmp_", "SolAssignmentTuple.item", item,
				_value->sourceLocation));
		_value = m_ctx.typeMapper.makeTuple(std::move(temps), _value->sourceLocation);
	}

	return _value;
}

/// Emit one tuple component's write, as post-effects.
bool SolAssignment::emitTupleComponentWrite(
	size_t i,
	std::shared_ptr<awst::Expression> const& itemIn,
	std::shared_ptr<awst::Expression> const& _value,
	solidity::frontend::TupleExpression const* _sourceLhs,
	solidity::frontend::TupleType const* _sourceType)
{
	auto item = itemIn;

	// Skip null placeholders (empty-name VarExpression for gaps like `(,,a)`)
	if (auto const* varExpr = dynamic_cast<awst::VarExpression const*>(item.get()))
		if (varExpr->name.empty())
			return true;

	// A tuple component can rebind a pointer-backed memory local just like a
	// plain `p = value` assignment. The generic tuple target is a materialized
	// value (not an lvalue), so repoint its registered offset explicitly. This
	// keeps tuple rebinding runtime-scoped inside branches and loops.
	if (_sourceLhs && i < _sourceLhs->components().size()
		&& _sourceLhs->components()[i])
	{
		auto const* declaration = SolcFacts::referencedVariable(&SolcFacts::functionExpression(*_sourceLhs->components()[i]));
		if (declaration && declaration->referenceLocation() == VariableDeclaration::Location::CallData)
		{
			auto const* tuple = wtypeAs<awst::WTuple>(_value->wtype);
			auto value = awst::makeTupleItem(_value, static_cast<int>(i), tuple->types().at(i), m_loc);
			if (auto reference = CalldataReference::unpack(declaration->type(), value, m_loc))
			{
				auto copy = m_ctx.lowerOperand([&] { reference->bind(m_ctx, *declaration, m_loc); return value; });
				for (auto& statement: copy.effects.pre) m_ctx.queuePostEffect(std::move(statement));
				return true;
			}
			if (m_scope.function && m_scope.function->hasCalldataFrame)
				throw SizeError("calldata reference assignment has no preserved input coordinates");
		}
		std::string const offsetName = declaration
			? m_scope.bindings.arenaAggregates.get(declaration->id()) : std::string{};
		if (declaration && !offsetName.empty()
			&& declaration->referenceLocation()
				== VariableDeclaration::Location::Memory)
		{
			auto const* valueTuple = wtypeAs<awst::WTuple>(
				_value->wtype);
			auto const* componentType = valueTuple
				&& i < valueTuple->types().size()
				? valueTuple->types()[i]
				: m_ctx.typeMapper.map(declaration->type());
			std::shared_ptr<awst::Expression> value = awst::makeTupleItem(
				_value, static_cast<int>(i), componentType, m_loc);
			if (componentType == awst::WType::uint64Type())
			{
				m_ctx.postEffects().push_back(awst::makeAssignmentStatement(
					awst::makeVarExpression(offsetName, componentType, m_loc), std::move(value), m_loc));
				return true;
			}
			// A storage component is its slot: its copy goes to the arena (streamed when it may not fit one value).
			if (auto const* storageType = _sourceType ? _sourceType->components()[i] : nullptr;
				storageType && !storageType->isValueType() && storageType->dataStoredIn(DataLocation::Storage))
			{
				auto copy = m_ctx.lowerOperand([&] {
					return MemoryReference::copyFromStorage(m_ctx, m_scope, std::move(value), storageType,
						declaration->type(), m_loc);
				});
				for (auto& statement: copy.effects.pre) m_ctx.queuePostEffect(std::move(statement));
				m_ctx.queuePostEffect(awst::makeAssignmentStatement(
					awst::makeVarExpression(offsetName, awst::WType::uint64Type(), m_loc), std::move(copy.value), m_loc));
				for (auto& statement: copy.effects.post) m_ctx.queuePostEffect(std::move(statement));
				return true;
			}
			auto const* targetType = m_ctx.typeMapper.map(declaration->type());
			auto copy = m_ctx.lowerOperand([&] {
				solAssert(_sourceType, "a tuple assignment without the type of its source");
				if (auto reference = CalldataReference::unpack(_sourceType->components()[i], value, m_loc))
					value = reference->read(m_ctx, m_loc);
				value = EvmSlotLowering::convertOperand(m_ctx, m_scope, std::move(value), _sourceType->components()[i],
					declaration->type(), targetType, ConversionContext::Assignment, m_loc);
				// A component that is a value: a call's result held as one, a decoded calldata item. A storage
				// component took the branch above, a memory object that may not fit arrives as its pointer.
				return builder::spillEvmMemoryValue(
					m_ctx.typeMapper, declaration->type(),
					std::move(value), offsetName,
					m_loc, m_ctx.postEffects(), OneValue::held());
			});
			for (auto& statement: copy.effects.pre) m_ctx.queuePostEffect(std::move(statement));
			for (auto& statement: copy.effects.post) m_ctx.queuePostEffect(std::move(statement));
			return true;
		}
	}

	// Storage-pointer in tuple `(m, v) = (m2, 21)`: the local IS a runtime biguint slot handle, so the component
	// re-points it with an ordinary assignment; mirrors the simple `m = m2` path.
	if (auto const* lhsDecl = _sourceLhs && i < _sourceLhs->components().size() && _sourceLhs->components()[i]
			? SolcFacts::referencedVariable(_sourceLhs->components()[i].get()) : nullptr;
		lhsDecl && lhsDecl->referenceLocation() == VariableDeclaration::Location::Storage && !lhsDecl->isStateVariable())
	{
		auto const* valueTuple = wtypeAs<awst::WTuple>(_value->wtype);
		auto const* compW = (valueTuple && i < valueTuple->types().size())
			? valueTuple->types()[i] : nullptr;
		if (compW != awst::WType::biguintType())
		{
			Logger::instance().error(
				"tuple component for storage pointer '" + lhsDecl->name()
				+ "' is not a slot handle", m_loc);
			return false;
		}
		// This post-effect is the component's write: it runs right to left with the others (handleTupleAssignment).
		m_ctx.postEffects().push_back(awst::makeAssignmentStatement(item,
			awst::makeTupleItem(_value, static_cast<int>(i), compW, m_loc), m_loc));
		return true;
	}

	// Use value tuple's element type (not the target's)
	auto const* valueTuple = wtypeAs<awst::WTuple>(_value->wtype);
	auto const* itemWtype = (valueTuple && i < valueTuple->types().size())
		? valueTuple->types()[i] : item->wtype;
	auto itemExpr = awst::makeTupleItem(_value, static_cast<int>(i), itemWtype, m_loc);

	auto assignTarget = item;
	if (auto const* decodeExpr = dynamic_cast<awst::ARC4Decode const*>(item.get()))
		assignTarget = decodeExpr->value;

	std::shared_ptr<awst::Expression> assignValue = std::move(itemExpr);
	if (dynamic_cast<awst::TupleExpression const*>(assignTarget.get()))
	{
		auto const* nested = SolcFacts::expressionAs<TupleExpression>(_sourceLhs->components()[i].get());
		handleTupleAssignment(assignTarget, std::move(assignValue), nested,
			_sourceType ? typeAs<TupleType>(_sourceType->components()[i]) : nullptr);
		return true;
	}

	// The component's store is one ordered group. Address effects were emitted
	// after the RHS snapshot; read/encode/COW/write effects stay with this store.
	if (_sourceLhs && _sourceLhs->components()[i])
	{
		auto const& source = SolcFacts::unparenthesized(*_sourceLhs->components()[i]);
		auto lowered = m_ctx.lowerOperand([&] {
			solAssert(_sourceType, "a tuple assignment without the type of its source");
			auto const* targetType = source.annotation().type;
			auto const* native = m_ctx.typeMapper.map(targetType);
			auto resolved = m_tupleTargets.find(source.id());
			if (isAssemblyScalarCopy(assignValue->wtype))
				return resolved->second->write(assignValue);
			auto const* sourceType = _sourceType->components()[i];
			if (auto reference = CalldataReference::unpack(sourceType, assignValue, m_loc))
				assignValue = reference->read(m_ctx, m_loc);
			if (!sourceType->isValueType() && sourceType->dataStoredIn(DataLocation::Memory)
				&& assignValue->wtype == awst::WType::uint64Type())
			{
				if (resolved != m_tupleTargets.end() && resolved->second->isMemoryReference())
					return resolved->second->writeMemoryReference(assignValue);
				assignValue = materializeEvmMemoryValue(m_ctx.typeMapper, sourceType,
					m_ctx.typeMapper.map(sourceType), std::move(assignValue), m_loc);
			}
			// A storage component stored into a part of a memory object: its copy goes to the arena.
			if (!sourceType->isValueType() && sourceType->dataStoredIn(DataLocation::Storage)
				&& resolved != m_tupleTargets.end() && resolved->second->isMemoryReference())
				return resolved->second->writeMemoryReference(MemoryReference::copyFromStorage(m_ctx, m_scope,
					std::move(assignValue), sourceType, targetType, m_loc));
			auto const convert = [&] {
				return EvmSlotLowering::convertOperand(m_ctx, m_scope, assignValue, sourceType, targetType, native,
					ConversionContext::Assignment, m_loc);
			};
			// A storage component is its slot: stored in storage, it is a copy between two places there.
			if (auto const to = resolved != m_tupleTargets.end() ? resolved->second->storageAddress() : std::nullopt;
				to && !sourceType->isValueType() && sourceType->dataStoredIn(DataLocation::Storage))
			{
				// Copied in place, as an assignment copies it (tryEvmCopy): part by part in solc's order, never
				// read whole first, the copy onto itself skipped inside. A source that shares words with the
				// destination (a pointer set in assembly) shows the difference; a recursive struct's destination
				// that holds its source takes it through memory (assignFrom).
				if (assignValue->wtype == awst::WType::biguintType())
				{
					EvmSlotLowering low(m_ctx, m_scope, m_loc);
					EvmSlotLowering::Addr from;
					from.slot = assignValue;
					from.solType = sourceType;
					auto inPlace = m_ctx.lowerOperand([&] {
						std::vector<std::shared_ptr<awst::Statement>> body;
						return low.assignFrom(*to, EvmSlotLowering::CopySource(from), targetType, sourceType, body)
							? std::optional{std::move(body)} : std::nullopt;
					});
					if (!inPlace.value) return to->slot; // already reported
					awst::appendAll(m_ctx.preEffects(), inPlace.effects.pre);
					awst::appendAll(m_ctx.preEffects(), *inPlace.value);
					awst::appendAll(m_ctx.preEffects(), inPlace.effects.post);
					return to->slot;
				}
				return resolved->second->write(convert());
			}
			assignValue = convert();
			if (resolved != m_tupleTargets.end()) return resolved->second->write(assignValue);
			ResolvedLValue target(m_ctx, source, m_loc, assignTarget);
			return target.write(assignValue);
		});
		for (auto& stmt: lowered.effects.pre) m_ctx.queuePostEffect(std::move(stmt));
		for (auto& stmt: lowered.effects.post) m_ctx.queuePostEffect(std::move(stmt));
	}
	else
		m_ctx.queuePostEffect(awst::makeExpressionStatement(awst::makeAssignmentExpression(
			std::move(assignTarget), std::move(assignValue), m_loc), m_loc));
	return true;
}

std::shared_ptr<awst::Expression> SolAssignment::handleTupleAssignment(
	std::shared_ptr<awst::Expression> _target,
	std::shared_ptr<awst::Expression> _value,
	solidity::frontend::TupleExpression const* _sourceLhs,
	solidity::frontend::TupleType const* _sourceType)
{
	if (!_sourceType) _sourceType = typeAs<TupleType>(m_assignment.rightHandSide().annotation().type);
	auto const* tupleTarget = dynamic_cast<awst::TupleExpression const*>(_target.get());
	auto const& items = tupleTarget->items;

	// Each component's write is built in its own effect frame, in source order, so only the writes of this
	// destructure are reordered and the statements of one component stay together: a packed address pins its
	// slot and its value, then writes the aux slot and the word.
	std::vector<ContractContext::OperandDeltas> writes;
	for (size_t i = 0; i < items.size(); ++i)
	{
		auto write = m_ctx.lowerOperand([&] { return emitTupleComponentWrite(i, items[i], _value, _sourceLhs, _sourceType); });
		if (!write.value) return nullptr;
		writes.push_back(std::move(write.effects));
	}
	// The stores run right to left (Solidity viaYul: the last component is stored first).
	for (auto& write: writes) awst::appendAll(m_ctx.preEffects(), write.pre);
	for (auto write = writes.rbegin(); write != writes.rend(); ++write)
		awst::appendAll(m_ctx.postEffects(), write->post);

	return _value;
}

} // namespace puyasol::builder
