/// @file SolAssignment.cpp
/// Top-level assignment translator (try*/apply* pipeline).
/// Tuple destructuring lives in SolAssignmentTuple.cpp.

#include <algorithm>
#include "builder/types/EncodedSize.h"
#include "builder/ast/exprs/SolAssignment.h"
#include "builder/ast/MemoryOperand.h"
#include "builder/memory/MemoryReference.h"
#include "builder/ast/exprs/SolTupleExpression.h"
#include "builder/ast/ResolvedLValue.h"
#include "builder/ast/calls/SolArrayMethod.h"
#include "builder/ast/ResolvedOperand.h"
#include "builder/yul/AssemblyBoundary.h"
#include "builder/memory/CalldataReference.h"
#include "builder/calls/CallOperands.h"
#include "builder/solc/SolcFacts.h"
#include "builder/ast/values/AssignmentHelper.h"
#include "builder/ast/values/SolValueBuilders.h"
#include "builder/types/TypeMapper.h"
#include "builder/types/TypeCoercion.h"
#include "builder/types/ConversionPlan.h"
#include "builder/storage/slot/EvmSlotLowering.h"
#include "builder/memory/EvmMemoryCodec.h"
#include "builder/ast/exprs/SolIndexAccess.h"
#include "builder/storage/slot/SlotHandleAccess.h"
#include "builder/solc/SolcTypes.h"
#include "awst/NameGen.h"

#include <libsolidity/ast/AST.h>
#include <libsolidity/ast/TypeProvider.h>

namespace puyasol::builder
{


using namespace solidity::frontend;

namespace
{
/// `x.push()` as an assignment target, else nullptr.
FunctionCall const* pushCallTarget(Expression const& _lhs)
{
	auto const* call = SolcFacts::expressionAs<FunctionCall>(&_lhs);
	return call && call->arguments().empty() && SolcFacts::isArrayPush(call->expression()) ? call : nullptr;
}
}
using Token = solidity::frontend::Token;

SolAssignment::SolAssignment(ContractContext& _ctx, Assignment const& _node, bool _resultUsed)
	: SolExpression(_ctx, _node), m_assignment(_node), m_resultUsed(_resultUsed)
{
}

// toAwst pipeline:
//   (1) Pre-buildExpr early-outs (addressed/slot writes, arena respill, push-assign)
//   (2) Build target + value
//   (3) Store through the shared ResolvedLValue implementation.
std::shared_ptr<awst::Expression> SolAssignment::toAwst()
{
	Token op = m_assignment.assignmentOperator();
	if (op == Token::Assign)
		if (auto const* declaration = SolcFacts::referencedVariable(&m_assignment.leftHandSide()))
			if (auto copy = assemblyScalarCopy(m_ctx, *declaration, m_assignment.rightHandSide(), m_loc))
				return ResolvedLValue(m_ctx, m_assignment.leftHandSide(), m_loc).write(std::move(copy));
	if (auto const* declaration = SolcFacts::referencedVariable(&m_assignment.leftHandSide());
		declaration && declaration->referenceLocation() == VariableDeclaration::Location::CallData)
	{
		if (auto reference = ResolvedOperand(m_ctx, m_scope, m_assignment.rightHandSide(), m_loc).coordinates())
		{
			reference->bind(m_ctx, *declaration, m_loc);
			return m_resultUsed ? reference->read(m_ctx, m_loc) : awst::makeVoidConstant(m_loc);
		}
		if (m_scope.function && m_scope.function->hasCalldataFrame)
			throw SizeError("calldata reference assignment has no preserved input coordinates");
	}

	// (1) Pre-buildExpr early-outs.
	if (auto r = tryHandleAddressedWrite())         return std::move(*r);
	if (auto r = tryHandleEvmStorageWrite())         return std::move(*r);
	if (auto r = tryHandleArenaRespill())             return std::move(*r);
	if (auto r = tryHandlePushAssignRewrite(op))     return std::move(*r);

	// (2) Build target + value (if tryHandlePushAssignRewrite claimed, it already returned).
	// Solc's ExpressionCompiler and IRGeneratorForStatements both evaluate the
	// RHS fully FIRST, for plain and compound assignments (`arr[j++] = j`
	// stores the pre-increment j; `a[i] = f()` indexes with the i that f left).
	// The RHS value is taken where it is evaluated (ContractContext::takeOperand),
	// before anything of the destination runs; the destination stays a place,
	// whose base, keys and indexes ResolvedLValue takes where they are evaluated.
	std::shared_ptr<awst::Expression> target, value;
	auto const* sourceLhs = SolcFacts::expressionAs<TupleExpression>(&m_assignment.leftHandSide());
	if (sourceLhs && typeAs<TupleType>(sourceLhs->annotation().type))
	{
		std::vector<VariableDeclaration const*> bindings;
		for (auto const& component: sourceLhs->components())
			bindings.push_back(SolcFacts::referencedVariable(component ? &SolcFacts::functionExpression(*component) : nullptr));
		// Solc snapshots RHS values, evaluates LHS addresses left-to-right, then
		// writes components right-to-left. Keep each resolved address for its store.
		value = m_ctx.takeOperand(m_ctx.lowerOperand([&] {
			return pinLiteralTupleRhs(snapshotTupleCallRhs(
				SolTupleExpression::buildBindingRhs(m_ctx, m_assignment.rightHandSide(), bindings)));
		}), m_loc);
		std::function<std::shared_ptr<awst::Expression>(Expression const&)> resolve;
		resolve = [&](Expression const& source) -> std::shared_ptr<awst::Expression> {
			auto const& component = SolcFacts::unparenthesized(source);
			if (auto const* nested = SolcFacts::expressionAs<TupleExpression>(&component))
			{
				std::vector<std::shared_ptr<awst::Expression>> items;
				for (auto const& leaf: nested->components())
					items.push_back(leaf ? resolve(*leaf) : awst::makeVarExpression("", awst::WType::uint64Type(), m_loc));
				return m_ctx.typeMapper.makeTuple(std::move(items), m_loc);
			}
			auto const* declaration = SolcFacts::referencedVariable(&component);
			if (declaration)
				if (auto reference = CalldataReference::local(m_scope, *declaration, m_loc)) return reference->pack(m_loc);
			auto resolution = ResolvedLValue::classify(m_ctx, component);
			if (component.annotation().type->isValueType()
				|| ((!declaration || declaration->isStateVariable()) && resolution.isAddressed()))
			{
				m_tupleTargets.emplace(component.id(), std::make_shared<ResolvedLValue>(m_ctx, component, m_loc, std::move(resolution), nullptr, true));
				return awst::makeVarExpression(awst::generatedName("__tuple_destination"),
					m_ctx.typeMapper.map(component.annotation().type), m_loc);
			}
			auto lhs = m_ctx.lower(component);
			return m_ctx.emitSequencedOperand(std::move(lhs.effects), std::move(lhs.value), false, m_loc);
		};
		return handleTupleAssignment(resolve(*sourceLhs), std::move(value), sourceLhs);
	}
	auto held = heldStorageSource();
	value = m_ctx.takeOperand(m_ctx.lowerOperand([&] {
		return held ? held : m_ctx.buildExpr(m_assignment.rightHandSide());
	}), m_loc);
	// Index lowering already materializes side-effecting indexes. Finish
	// their write-backs before reading/storing the target, never after the
	// assignment (which would overwrite it). Keep the lvalue itself unpinned.
	auto lhs = m_ctx.lower(m_assignment.leftHandSide());
	target = m_ctx.emitSequencedOperand(std::move(lhs.effects), std::move(lhs.value), false, m_loc);

	if (!target || !value) return nullptr;
	if (held)
	{
		auto const* destination = m_assignment.leftHandSide().annotation().type;
		value = EvmSlotLowering::convertOperand(m_ctx, m_scope, std::move(value),
			m_assignment.rightHandSide().annotation().type, destination, m_ctx.typeMapper.map(destination),
			ConversionContext::Assignment, m_loc);
	}

	// Solc-convertibility tripwire: a plain `=` must be a solc-legal
	// implicit conversion; a trip = wrong src/target annotation plumbing.
	// Compound ops follow binaryOperatorResult rules instead — skip; tuples
	// compare element-wise — skip.
	if (op == Token::Assign
		&& m_assignment.rightHandSide().annotation().type
		&& !typeAs<TupleType>(m_assignment.rightHandSide().annotation().type)
		&& !typeAs<TupleType>(m_assignment.leftHandSide().annotation().type))
		builder::IntCoercion::assertImplicitlyConvertible(
			m_assignment.rightHandSide().annotation().type,
			m_assignment.leftHandSide().annotation().type, m_loc, "assignment");

	// (3) Classify once, then execute the selected write strategy. An enum
	// assignment out of range is EVM panic 0x21 (a pre-emitted assert).
	if (op == Token::Assign)
		value = TypeCoercion::checkedEnum(std::move(value), m_assignment.leftHandSide().annotation().type, m_loc,
			&m_ctx.preEffects());
	ResolvedLValue lvalue(m_ctx, m_assignment.leftHandSide(), m_loc, std::move(target));
	value = computeAggregateStoreValue(op, op == Token::Assign ? nullptr : lvalue.read(),
		std::move(value), m_ctx.typeMapper.map(m_assignment.leftHandSide().annotation().type));
	return lvalue.write(std::move(value), op == Token::Assign ? &m_assignment.rightHandSide() : nullptr);
}

std::shared_ptr<awst::Expression> SolAssignment::heldStorageSource()
{
	// A storage source of a memory destination is copied where solc converts it: legacy as the source is
	// evaluated, IR at the write, after the destination's index ran. It is the slot it names until then.
	if (m_assignment.assignmentOperator() != Token::Assign || !m_ctx.viaIRSequencing()) return nullptr;
	return ResolvedOperand(m_ctx, m_scope, m_assignment.rightHandSide(), m_loc).heldSlot();
}

std::optional<std::shared_ptr<awst::Expression>>
SolAssignment::tryHandlePushAssignRewrite(Token _op)
{
	// `arr.push() = value`: the push takes the value, as `arr.push(value)`.
	if (_op != Token::Assign) return std::nullopt;
	auto const* lhsCall = pushCallTarget(m_assignment.leftHandSide());
	if (!lhsCall) return std::nullopt;

	auto rhs = m_ctx.lowerOperand([&] {
		auto const& source = m_assignment.rightHandSide();
		auto const* native = m_ctx.typeMapper.map(lhsCall->annotation().type);
		auto value = EvmSlotLowering::materializeRefValue(
			m_ctx, m_scope, m_ctx.buildExpr(source), source.annotation().type, native, m_loc);
		return computeAggregateStoreValue(Token::Assign, nullptr, std::move(value), native);
	});
	auto pushValue = m_ctx.emitSequencedOperand(
		std::move(rhs.effects), std::move(rhs.value), true, m_loc);
	int const errors = Logger::instance().errorCalls();
	auto lowered = m_ctx.lowerOperand([&] { return SolArrayMethod(m_ctx, *lhsCall).toAwstAssigning(pushValue); });
	m_ctx.restoreOperandDeltas(std::move(lowered.effects));
	auto target = std::move(lowered.value);
	if (!target && Logger::instance().errorCalls() != errors)
		throw ReportedError("an expression could not be built after a reported error");
	// The assignment's value: the assigned value for a value type, the new element's reference otherwise.
	return m_resultUsed && lhsCall->annotation().type->isValueType() ? pushValue : target;
}

bool SolAssignment::yieldsReference() const
{
	// The choices of toAwst that end in an offset, in its order: tryHandleAddressedWrite's rebinding of a
	// reference held in a memory object, then tryHandleArenaRespill.
	auto const& lhs = m_assignment.leftHandSide();
	auto const* type = lhs.annotation().type;
	if (m_assignment.assignmentOperator() != Token::Assign || !type || type->isValueType()
		|| !type->dataStoredIn(DataLocation::Memory) || pushCallTarget(lhs))
		return false;
	auto const* declaration = SolcFacts::referencedVariable(&lhs);
	if (declaration && (m_scope.bindings.assemblyWords.find(declaration->id())
			|| declaration->referenceLocation() == VariableDeclaration::Location::CallData))
		return false;
	if (!SolcFacts::expressionAs<Identifier>(&SolcFacts::functionExpression(lhs)))
	{
		auto const resolution = ResolvedLValue::classify(m_ctx, lhs);
		if (resolution.isAddressed()) return resolution.isMemory();
	}
	return !EvmSlotLowering::isStorageStateRef(lhs) && declaration
		&& declaration->referenceLocation() == VariableDeclaration::Location::Memory
		&& !m_scope.bindings.arenaAggregates.get(declaration->id()).empty();
}

std::optional<std::shared_ptr<awst::Expression>>
SolAssignment::tryHandleAddressedWrite()
{
	auto const& lhs = m_assignment.leftHandSide();
	auto const* type = lhs.annotation().type;
	if (!type) return std::nullopt;
	// `arr.push() = v` keeps its push-with-value lowering.
	if (m_assignment.assignmentOperator() == Token::Assign && pushCallTarget(lhs))
		return std::nullopt;
	auto resolution = ResolvedLValue::classify(m_ctx, lhs);
	// Aggregate storage copies and memory-local rebinds retain their dedicated
	// copy/reference policies. Leaves all share one address/read/write path.
	bool const memoryLeaf = type && type->dataStoredIn(DataLocation::Memory)
		&& !SolcFacts::expressionAs<Identifier>(&SolcFacts::functionExpression(lhs));
	if ((!type->isValueType() && !memoryLeaf)
		|| !resolution.isAddressed()) return std::nullopt;
	if (memoryLeaf && !type->isValueType() && resolution.isMemory()
		&& m_assignment.assignmentOperator() == Token::Assign)
	{
		if (auto slot = heldStorageSource())
		{
			ResolvedLValue target(m_ctx, lhs, m_loc, std::move(resolution));
			auto offset = target.writeMemoryReference(MemoryReference::copyFromStorage(m_ctx, m_scope, std::move(slot),
				m_assignment.rightHandSide().annotation().type, type, m_loc));
			return m_resultUsed && !m_referenceResult ? MemoryReference::readArenaValue(m_ctx, std::move(offset), type, m_loc) : offset;
		}
		return rebindMemoryReference(type, [&](std::shared_ptr<awst::Expression> offset) {
			ResolvedLValue target(m_ctx, lhs, m_loc, std::move(resolution));
			return target.writeMemoryReference(std::move(offset));
		});
	}
	auto rhs = m_ctx.lower(m_assignment.rightHandSide());
	auto value = m_ctx.emitSequencedOperand(std::move(rhs.effects), std::move(rhs.value), true, m_loc);
	ResolvedLValue target(m_ctx, lhs, m_loc, std::move(resolution));
	auto op = m_assignment.assignmentOperator();
	value = computeAggregateStoreValue(op, op == Token::Assign ? nullptr : target.read(),
		std::move(value), m_ctx.typeMapper.map(type));
	return target.write(std::move(value), op == Token::Assign ? &m_assignment.rightHandSide() : nullptr);
}

std::optional<std::shared_ptr<awst::Expression>>
SolAssignment::tryHandleArenaRespill()
{
	if (m_assignment.assignmentOperator() != Token::Assign)
		return std::nullopt;
	auto const* lvd = SolcFacts::referencedVariable(&m_assignment.leftHandSide());
	if (!lvd
		|| lvd->referenceLocation() != VariableDeclaration::Location::Memory
		|| m_scope.bindings.arenaAggregates.get(lvd->id()).empty())
		return std::nullopt;
	// Repoint the backing offset.
	return rebindMemoryReference(lvd->type(), [&](std::shared_ptr<awst::Expression> offset) {
		m_ctx.preEffects().push_back(awst::makeAssignmentStatement(awst::makeVarExpression(
			m_scope.bindings.arenaAggregates.get(lvd->id()), awst::WType::uint64Type(), m_loc), offset, m_loc));
		return offset;
	});
}

std::shared_ptr<awst::Expression> SolAssignment::rebindMemoryReference(
	Type const* _type,
	std::function<std::shared_ptr<awst::Expression>(std::shared_ptr<awst::Expression>)> const& _bind)
{
	auto offset = _bind(ResolvedOperand(m_ctx, m_scope, m_assignment.rightHandSide(), m_loc).address(_type).offset);
	return m_resultUsed && !m_referenceResult ? MemoryReference::readArenaValue(m_ctx, std::move(offset), _type, m_loc) : offset;
}

std::optional<std::shared_ptr<awst::Expression>>
SolAssignment::tryHandleEvmStorageWrite()
{
	auto const& lhsExpr = m_assignment.leftHandSide();
	if (!EvmSlotLowering::isStorageStateRef(lhsExpr))
		return std::nullopt;

	// A source that is not in storage is lowered once, by the path that takes it: the copy of its object in
	// memory, or the store of its value.
	ResolvedOperand operand(m_ctx, m_scope, m_assignment.rightHandSide(), m_loc);
	if (auto result = tryEvmStoragePointerRebind(lhsExpr, operand)) return result;
	if (auto result = tryEvmCopy(lhsExpr, operand)) return result;
	if (m_assignment.assignmentOperator() != Token::Assign)
		throw std::runtime_error("Unsupported aggregate compound assignment");
	auto const& rhsExpr = m_assignment.rightHandSide();
	// The destination is an aggregate here (a value destination is an addressed write), solc converts no value
	// to one, and an aggregate in storage was copied in place (tryEvmCopy): the source is not in storage.
	solAssert(!operand.namesStoragePlace(), "a stored source is assigned to a storage aggregate as a value");
	auto const converted = [&](std::shared_ptr<awst::Expression> value) {
		// A shorter static source converts at its own length: the write copies
		// it and clears the destination's tail (solc), so a destination too
		// large for one value still takes it.
		auto const* destination = lhsExpr.annotation().type;
		if (auto const* target = typeAs<ArrayType>(destination); target && !target->isDynamicallySized())
			if (auto const* source = typeAs<ArrayType>(rhsExpr.annotation().type);
				source && !source->isDynamicallySized() && source->length() < target->length())
				destination = TypeProvider::withLocation(TypeProvider::array(DataLocation::Storage, target->baseType(), source->length()),
					DataLocation::Storage, false);
		return convertValue(rhsExpr.annotation().type, destination, m_ctx.typeMapper.map(destination),
			ConversionContext::Assignment, std::move(value), m_loc, &m_ctx.preEffects());
	};
	// An object in memory is read where it is stored: solc takes its reference here, runs the left side, then
	// copies the object as it is by then. A source without one is a value nothing on the left side reaches (the
	// analysis holds in memory what the right side refers to whenever the left side runs code).
	if (auto object = operand.sameObject())
	{
		ResolvedLValue target(m_ctx, lhsExpr, m_loc);
		auto value = converted(MemoryReference::readArenaValue(m_ctx, std::move(object->offset), rhsExpr.annotation().type, m_loc));
		if (!value) return awst::makeIntegerConstant(0, m_loc); // already reported
		return target.write(m_ctx.emitSequencedOperand({}, std::move(value), true, m_loc), &rhsExpr);
	}
	auto rhs = m_ctx.lowerOperand([&] { return converted(std::move(operand).value()); });
	if (!rhs.value) return awst::makeIntegerConstant(0, m_loc); // already reported
	auto value = m_ctx.emitSequencedOperand(std::move(rhs.effects), std::move(rhs.value), true, m_loc);
	return ResolvedLValue(m_ctx, lhsExpr, m_loc).write(std::move(value), &rhsExpr);
}

std::optional<std::shared_ptr<awst::Expression>>
SolAssignment::tryEvmCopy(Expression const& lhs, ResolvedOperand& operand)
{
	auto const* target = lhs.annotation().type;
	auto const* source = operand.type();
	if (m_assignment.assignmentOperator() != Token::Assign) return std::nullopt;
	// solc evaluates the source first.
	auto from = operand.copySource(target);
	if (!from) return std::nullopt;
	EvmSlotLowering low(m_ctx, m_scope, m_loc);
	auto to = low.resolveHeld(lhs);
	if (!to) throw std::runtime_error("Cannot resolve storage copy destination");
	auto copy = m_ctx.lowerOperand([&] {
		std::vector<std::shared_ptr<awst::Statement>> body;
		return low.assignFrom(*to, *from, target, source, body) ? std::optional{std::move(body)} : std::nullopt;
	});
	if (!copy.value) return awst::makeIntegerConstant(0, m_loc); // already reported
	// A copy from storage onto its own slot is skipped inside the copy, as solc skips it at every level.
	awst::appendAll(m_ctx.preEffects(), copy.effects.pre);
	awst::appendAll(m_ctx.preEffects(), *copy.value);
	awst::appendAll(m_ctx.preEffects(), copy.effects.post);
	return to->slot;
}

std::optional<std::shared_ptr<awst::Expression>>
SolAssignment::tryEvmStoragePointerRebind(Expression const& _lhs, ResolvedOperand& _operand)
{
	// Storage POINTER rebind: `ptr = <storage ref>` on a storage local
	// re-points the biguint slot handle (a runtime value, so safe in
	// conditionals).
	if (m_assignment.assignmentOperator() != Token::Assign)
		return {};
	auto const* lvd = SolcFacts::referencedVariable(&_lhs);
	if (!lvd || lvd->isStateVariable() || !lvd->isLocalVariable()
		|| lvd->referenceLocation() != VariableDeclaration::Location::Storage)
		return {};
	auto const* rhsT = m_assignment.rightHandSide().annotation().type;
	bool rhsStorage = rhsT
		&& (typeAs<MappingType>(rhsT)
			|| (dynamic_cast<ReferenceType const*>(rhsT)
				&& rhsT->dataStoredIn(DataLocation::Storage)));
	if (!rhsStorage)
		return {};
	EvmSlotLowering low(m_ctx, m_scope, m_loc);
	auto r = std::move(_operand).place(/*_held=*/false);
	auto l = low.resolve(_lhs);
	if (!r || !l)
		throw std::runtime_error("Cannot resolve storage pointer rebind");
	// PRE-pending, and the expression VALUE is the pointer:
	// `(m = m2)[2] = 21` indexes the assignment's value, so the
	// write lands in m2 after the rebind.
	m_ctx.preEffects().push_back(awst::makeAssignmentStatement(l->slot, r->slot, m_loc));
	return l->slot;
}

std::shared_ptr<awst::Expression>
SolAssignment::convertCompoundRhs(std::shared_ptr<awst::Expression> _value)
{
	// Solidity `a op= b` is `a = a op T(b)` for every operator but a shift: the RHS
	// converts to the TARGET type FIRST. A string or number literal has no built-in operators, so it
	// converts to the bytesN target as in a plain binary operation. A
	// narrower SIGNED rhs must reach the compound compute in
	// the target's CANONICAL form — computeCompound builds both
	// operand builders at the TARGET type, so the signed-div/mod path
	// sign-extends from the target width and a not-yet-widened negative
	// divisor read as huge-positive (`int128 x; int16 y=-32768; x /= y`
	// divided by +1.8e19). Shared by every compound site (addressed, transient,
	// slot-scalar) so they can't drift.
	auto const* rhsSolType = m_assignment.rightHandSide().annotation().type;
	auto const* tgtSolType = m_assignment.leftHandSide().annotation().type;
	if (_value && (typeAs<StringLiteralType>(rhsSolType) || typeAs<RationalNumberType>(rhsSolType))
		&& typeAs<FixedBytesType>(tgtSolType))
		return convertValue(rhsSolType, tgtSolType, m_ctx.typeMapper.map(tgtSolType),
			ConversionContext::Argument, std::move(_value), m_loc, &m_ctx.preEffects());
	return builder::IntCoercion::convertInteger(std::move(_value), rhsSolType, tgtSolType,
		m_ctx.typeMapper.map(tgtSolType), m_loc, /*explicit*/ false);
}

std::shared_ptr<awst::Expression> SolAssignment::computeAggregateStoreValue(
	Token _op,
	std::shared_ptr<awst::Expression> _current,
	std::shared_ptr<awst::Expression> _rhs,
	awst::WType const* _nativeW)
{
	if (_op == Token::Assign)
	{
		auto const* source = m_assignment.rightHandSide().annotation().type;
		// A storage pointer value (a `T storage` local or a call's result) assigned to a
		// memory variable copies the stored value, as an initializer or a return does;
		// storage targets never get here (tryHandleEvmStorageWrite).
		return EvmSlotLowering::convertOperand(m_ctx, m_scope, std::move(_rhs), source,
			m_assignment.leftHandSide().annotation().type, _nativeW, ConversionContext::Assignment, m_loc);
	}
	if (!awst::structurallyEquivalent(_current->wtype, _nativeW))
		_current = awst::makeARC4Decode(std::move(_current), _nativeW, m_loc);
	auto const* target = m_assignment.leftHandSide().annotation().type;
	auto const* operand = target;
	// `a <<= b` is `a = a << b`: the amount of a shift keeps its own type, every other right side takes the target's.
	if (TokenTraits::isShiftOp(TokenTraits::AssignmentToBinaryOp(_op)))
		operand = ownTypedRightOperand(m_ctx, target, m_assignment.rightHandSide().annotation().type, _rhs, m_loc);
	else
		_rhs = convertCompoundRhs(std::move(_rhs));
	_rhs = AssignmentHelper::computeCompound(
		m_ctx, _op, target, std::move(_current), operand, std::move(_rhs), m_loc);
	return builder::TypeCoercion::coerceForAssignment(
		std::move(_rhs), _nativeW, m_loc, &m_ctx.preEffects());
}

} // namespace puyasol::builder
