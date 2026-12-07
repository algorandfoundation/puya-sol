#include "builder/ast/ResolvedLValue.h"
#include "builder/ast/MemoryOperand.h"
#include "builder/memory/MemoryReference.h"
#include "builder/types/EncodedSize.h"
#include "builder/yul/AssemblyBoundary.h"
#include "builder/context/TranslationContext.h"
#include "builder/solc/SolcFacts.h"
#include "builder/storage/StoragePlace.hpp"
#include "builder/storage/slot/SlotHandleAccess.h"
#include "builder/ast/exprs/SolIndexAccess.h"
#include "builder/ast/calls/SolArrayMethod.h"
#include "builder/ast/calls/SolInternalCall.h"
#include "builder/ast/values/AssignmentHelper.h"
#include "builder/memory/EvmMemoryAccess.h"
#include "builder/memory/EvmMemoryCodec.h"
#include "builder/abi/EvmValueCodec.h"
#include "awst/NameGen.h"
#include "builder/storage/TransientStorage.h"
#include "builder/types/TypeCoercion.h"
#include "builder/types/TypeMapper.h"
#include "builder/solc/SolcTypes.h"

#include <libsolidity/ast/AST.h>
#include <algorithm>
#include <stdexcept>

namespace puyasol::builder
{
using namespace solidity::frontend;
using Expr = ResolvedLValue::Expr;

namespace
{
/// `arr.push()` on a storage array of value elements: the new element's slot.
MemberAccess const* storagePush(Expression const& source)
{
	auto const* call = SolcFacts::expressionAs<FunctionCall>(&source);
	auto const* member = call && call->arguments().empty()
		? SolcFacts::expressionAs<MemberAccess>(&call->expression()) : nullptr;
	auto const* array = member && SolcFacts::isArrayPush(*member)
		? dynamic_cast<ArrayType const*>(member->expression().annotation().type) : nullptr;
	return array && array->dataStoredIn(DataLocation::Storage) && !array->isByteArrayOrString()
		&& array->baseType()->isValueType() ? member : nullptr;
}

/// `data.push()` on storage bytes: the new byte.
MemberAccess const* storageBytesPush(Expression const& source)
{
	auto const* call = SolcFacts::expressionAs<FunctionCall>(&source);
	auto const* member = call && call->arguments().empty()
		? SolcFacts::expressionAs<MemberAccess>(&call->expression()) : nullptr;
	auto const* array = member && SolcFacts::isArrayPush(*member)
		? dynamic_cast<ArrayType const*>(member->expression().annotation().type) : nullptr;
	return array && array->dataStoredIn(DataLocation::Storage) && array->isByteArrayOrString() ? member : nullptr;
}

bool slotDestination(Expression const& source)
{
	return EvmSlotLowering::isStorageStateRef(source) || storagePush(source) || storageBytesPush(source);
}

VariableDeclaration const* transientDeclaration(ContractContext& ctx, Expression const& source)
{
	auto const* decl = SolcFacts::referencedVariable(&source);
	return decl && ctx.transientStorage && ctx.transientStorage->isTransient(*decl) ? decl : nullptr;
}

bool arenaRoot(ContractContext& ctx, Expression const& source)
{
	for (auto const* root: SolcFacts::referenceSources(source))
	{
		if (auto const* call = SolcFacts::expressionAs<FunctionCall>(root);
			call && call->annotation().type->dataStoredIn(DataLocation::Memory)
			&& SolInternalCall::hasReferenceReturns(*call, ctx.typeMapper)) return true;
		if (MemoryOperand::constructsObject(ctx, *root)) return true;
		if (auto const* id = SolcFacts::expressionAs<Identifier>(root))
			if (auto const* declaration = id->annotation().referencedDeclaration;
				declaration && !ctx.scope().bindings.arenaAggregates.get(declaration->id()).empty())
				return true;
	}
	return false;
}

/// Freeze address/key/index operands without snapshotting container contents: a later tuple store can change an
/// index/key variable. The original assignable path is preserved.
Expr freezeTarget(ContractContext& ctx, Expr target, awst::SourceLocation const& loc)
{
	if (auto const* index = dynamic_cast<awst::IndexExpression const*>(target.get()))
	{
		auto base = freezeTarget(ctx, index->base, loc);
		auto offset = ctx.emitSequencedOperand({}, index->index, true, loc);
		return awst::makeIndexExpression(std::move(base), std::move(offset), index->wtype, loc);
	}
	if (auto base = StoragePlace::projectionBase(target))
		return StoragePlace::withProjectionBase(target, freezeTarget(ctx, std::move(base), loc));
	if (auto const* state = dynamic_cast<awst::AppStateExpression const*>(target.get()); state && state->key)
		return awst::makeAppStateExpression(awst::makeReinterpretCast(
			ctx.emitSequencedOperand({}, state->key, true, loc), awst::WType::stateKeyType(), loc), state->wtype, loc);
	return target;
}

/// The base of a member or element chain that is no place (a call's result, a constructed value) is bound to a
/// local: the write goes to the object that temporary holds, as solc's does.
Expr bindTemporary(ContractContext& ctx, Expr target, awst::SourceLocation const& loc)
{
	auto base = StoragePlace::projectionBase(target);
	if (!base) return target;
	auto access = [](Expr const& node) {
		return dynamic_cast<awst::IndexExpression const*>(node.get()) || dynamic_cast<awst::FieldExpression const*>(node.get());
	};
	bool accessBelow = false;
	for (auto node = base; node; node = StoragePlace::projectionBase(node))
	{
		accessBelow |= access(node);
		if (!StoragePlace::projectionBase(node) && awst::isAssignableExpression(node.get())) return target;
	}
	// The innermost member or element: its base, casts included, is the temporary.
	if (access(target) && !accessBelow)
		return StoragePlace::withProjectionBase(target, ctx.emitSequencedOperand({}, std::move(base), true, loc));
	return StoragePlace::withProjectionBase(target, bindTemporary(ctx, std::move(base), loc));
}
} // namespace

ResolvedLValue::Resolution ResolvedLValue::classify(
	ContractContext& ctx, Expression const& source, bool alreadyBuilt)
{
	if (auto const* declaration = transientDeclaration(ctx, source)) return Resolution{declaration};
	if (alreadyBuilt) return {};
	if (slotDestination(source)) return Resolution{Resolution::Slot{}};
	if (arenaRoot(ctx, source)) return Resolution{Resolution::Arena{}};
	return {};
}

Expr ResolvedLValue::target() const
{
	if (auto const* plain = std::get_if<Target>(&m_destination)) return plain->value;
	return nullptr;
}

Expr ResolvedLValue::pin(Expr value)
{
	return m_ctx.emitSequencedOperand({}, std::move(value), true, m_loc);
}

ResolvedLValue::ResolvedLValue(ContractContext& ctx, Expression const& source,
	awst::SourceLocation const& loc, Expr built)
	: ResolvedLValue(ctx, source, loc, classify(ctx, source, bool(built)), built)
{}

ResolvedLValue::ResolvedLValue(ContractContext& ctx, Expression const& source,
	awst::SourceLocation const& loc, Resolution resolution, Expr built, bool deferredWrite)
	: m_ctx(ctx), m_type(source.annotation().type), m_native(ctx.typeMapper.map(m_type)), m_loc(loc)
{
	if (auto const* declaration = SolcFacts::referencedVariable(&source);
		declaration && ctx.scope().bindings.assemblyWords.find(declaration->id()))
	{
		m_destination = AssemblyWord{declaration};
		return;
	}
	if (auto const* declaration = std::get_if<VariableDeclaration const*>(&resolution.m_kind))
	{
		m_destination = Transient{*declaration};
		return;
	}
	auto const* index = SolcFacts::expressionAs<IndexAccess>(&SolcFacts::functionExpression(source));
	bool const bytesElement = index && EvmSlotLowering::isBytesLike(index->baseExpression().annotation().type);
	// `arr.push() += v` / `arr.push()++`: the new element, after the length grows.
	if (auto const* member = storagePush(source); member && std::holds_alternative<Resolution::Slot>(resolution.m_kind))
	{
		auto const* array = dynamic_cast<ArrayType const*>(member->expression().annotation().type);
		EvmSlotLowering low(ctx, ctx.scope(), loc);
		auto base = low.resolve(member->expression());
		if (!base) throw std::runtime_error("Cannot resolve storage assignment destination");
		auto temp = [&](std::shared_ptr<awst::Expression> _value) {
			return awst::makePinned(ctx.preEffects(), "__push_", "ResolvedLValue.push", std::move(_value), loc);
		};
		Slot slot{*SolArrayMethod::takeNextElement(ctx, low, temp(base->slot), array->baseType(), loc, temp), nullptr};
		slot.address.slot = pin(slot.address.slot);
		if (slot.address.byteOffset) slot.address.byteOffset = pin(slot.address.byteOffset);
		m_destination = std::move(slot);
		return;
	}
	// `data.push() |= v` / `delete data.push()` on storage bytes: the byte the push adds, at the old length.
	if (auto const* member = storageBytesPush(source); member && std::holds_alternative<Resolution::Slot>(resolution.m_kind))
	{
		ResolvedLValue base(ctx, SolArrayMethod::bytesBase(member->expression()), loc);
		auto address = base.storageAddress();
		if (!address) throw std::runtime_error("Cannot resolve storage assignment destination");
		EvmSlotLowering low(ctx, ctx.scope(), loc);
		Slot slot{*address, pin(low.bytesLength(*address))};
		low.pushBytesElement(slot.address, TypeCoercion::makeDefaultValue(m_native, loc), ctx.preEffects());
		m_destination = std::move(slot);
		return;
	}
	if (std::holds_alternative<Resolution::Slot>(resolution.m_kind))
	{
		EvmSlotLowering low(ctx, ctx.scope(), loc);
		auto address = low.resolve(bytesElement ? index->baseExpression() : source);
		if (!address) throw std::runtime_error("Cannot resolve storage assignment destination");
		Slot slot{std::move(*address), nullptr};
		slot.address.slot = pin(slot.address.slot);
		if (slot.address.byteOffset) slot.address.byteOffset = pin(slot.address.byteOffset);
		if (bytesElement)
		{
			slot.byteIndex = pin(EvmSlotLowering::bytesIndex(
				ctx.pinIfWriteBacks(ctx.lower(*index->indexExpression()), loc), loc));
			if (deferredWrite) ctx.queuePreExpression(awst::makeAssert(awst::makeNumericCompare(slot.byteIndex,
				awst::NumericComparison::Lt, low.bytesLength(slot.address), loc),
				loc, "bytes index out of range"), loc);
		}
		m_destination = std::move(slot);
		return;
	}
	if (std::holds_alternative<Resolution::Arena>(resolution.m_kind))
	{
		bool const referenceSlot = !m_type->isValueType()
			&& !SolcFacts::expressionAs<Identifier>(&source);
		auto offset = MemoryOperand::resolveArenaOffset(ctx, ctx.scope(), source, loc, !referenceSlot);
		if (m_type->isValueType() || referenceSlot) offset = pin(std::move(offset));
		if (offset)
		{
			m_destination = Arena{std::move(offset), bytesElement, referenceSlot};
			return;
		}
		// A call's result held as one value has no address: the write goes to a local that holds it (below).
		auto const roots = SolcFacts::referenceSources(source);
		if (!std::all_of(roots.begin(), roots.end(), [](auto const* root) { return SolcFacts::expressionAs<FunctionCall>(root); }))
			throw std::runtime_error("Cannot resolve memory assignment destination");
	}
	if (!built)
	{
		auto lowered = ctx.lower(source);
		built = ctx.emitSequencedOperand(std::move(lowered.effects), std::move(lowered.value), false, loc);
	}
	if (built) built = bindTemporary(ctx, std::move(built), loc);
	built = freezeTarget(ctx, std::move(built), loc);
	if (!built) throw std::runtime_error("Cannot resolve assignment destination");
	m_destination = Target{std::move(built)};
}

std::optional<EvmSlotLowering::Addr> ResolvedLValue::storageAddress() const
{
	if (auto const* slot = std::get_if<Slot>(&m_destination); slot && !slot->byteIndex) return slot->address;
	return std::nullopt;
}

Expr ResolvedLValue::read()
{
	if (auto const* word = std::get_if<AssemblyWord>(&m_destination))
		return readAssemblyScalar(m_ctx.scope(), m_ctx.typeMapper, *word->declaration, m_loc, m_ctx.preEffects());
	if (auto const* transient = std::get_if<Transient>(&m_destination))
		return m_ctx.transientStorage->buildRead(*transient->declaration, m_loc);
	if (auto const* slot = std::get_if<Slot>(&m_destination))
	{
		EvmSlotLowering low(m_ctx, m_ctx.scope(), m_loc);
		if (slot->byteIndex)
			return awst::makeReinterpretCast(low.bytesElement(slot->address, slot->byteIndex), m_native, m_loc);
		return low.readAny(slot->address, m_type);
	}
	if (auto const* arena = std::get_if<Arena>(&m_destination))
	{
		if (arena->packedByte)
			return awst::makeReinterpretCast(
				EvmMemoryAccess::readMemByte(m_ctx.typeMapper, arena->offset, m_loc), m_native, m_loc);
		return MemoryReference::readArenaValue(m_ctx, arena->referenceSlot
			? readEvmMemoryWord(m_ctx.typeMapper, arena->offset, m_loc)
			: arena->offset, m_type, m_loc);
	}
	auto value = target();
	if (auto const* index = dynamic_cast<awst::IndexExpression const*>(value.get());
		index && index->base->wtype->kind() == awst::WTypeKind::Bytes)
		value = awst::makeExtract3(index->base, index->index, awst::makeOne(m_loc), m_loc, m_native);
	return valueFromArc4(m_ctx.typeMapper, m_type, std::move(value), m_loc);
}

void ResolvedLValue::writeTarget(Expr target, Expr value)
{
	// A bytes view can nest casts, StateGet and ARC4Decode around a struct field.
	for (;;)
	{
		if (auto const* cast = dynamic_cast<awst::ReinterpretCast const*>(target.get())) target = cast->expr;
		else if (auto const* get = dynamic_cast<awst::StateGet const*>(target.get())) target = get->field;
		else if (auto const* decode = dynamic_cast<awst::ARC4Decode const*>(target.get())) target = decode->value;
		else break;
	}
	if (auto const* index = dynamic_cast<awst::IndexExpression const*>(target.get());
		index && index->base->wtype->kind() == awst::WTypeKind::Bytes)
	{
		writeTarget(index->base, awst::makeReplace3(index->base, index->index,
			awst::makeAsBytes(std::move(value), m_loc), m_loc));
		return;
	}
	value = AssignmentHelper::arc4EncodeForType(m_ctx, std::move(value), target->wtype, m_loc);
	if (auto const* field = dynamic_cast<awst::FieldExpression const*>(target.get()))
	{
		if (auto const* type = wtypeAs<awst::ARC4Struct>(field->base->wtype))
		{
			if (auto const* fieldType = awst::structFieldType(type, field->name); fieldType && value->wtype != fieldType)
				value = awst::makeARC4Encode(std::move(value), fieldType, m_loc);
			// Copy-on-write: each enclosing ARC4Struct is rebuilt with its new member, up to the first base that is
			// not one; that base is written, without ARC4Decode (puya rejects it as an lvalue).
			while (auto const* outer = dynamic_cast<awst::FieldExpression const*>(target.get()))
			{
				auto const* outerType = wtypeAs<awst::ARC4Struct>(outer->base->wtype);
				if (!outerType) break;
				auto base = outer->base;
				value = awst::makeStructWithReplacedField(outerType, base, outer->name, std::move(value), m_loc);
				target = std::move(base);
			}
			m_ctx.queuePreEffect(awst::makeAssignmentStatement(awst::makeWritableTarget(std::move(target)),
				std::move(value), m_loc));
			return;
		}
		// A member is one of an ARC4Struct (lowerField).
		solAssert(!wtypeAs<awst::WTuple>(field->base->wtype), "a member of a tuple is assigned");
	}
	value = TypeCoercion::coerceForAssignment(std::move(value), target->wtype, m_loc, &m_ctx.preEffects());
	target = awst::makeWritableTarget(std::move(target));
	m_ctx.queuePreEffect(awst::makeAssignmentStatement(std::move(target), std::move(value), m_loc));
}

Expr ResolvedLValue::write(Expr value, solidity::frontend::Expression const* source)
{
	if (auto const* word = std::get_if<AssemblyWord>(&m_destination);
		word && isAssemblyScalarCopy(value->wtype))
	{
		m_ctx.queuePreEffect(writeAssemblyScalar(m_ctx.scope(), m_ctx.typeMapper, *word->declaration, pin(value), m_loc));
		return read();
	}
	// A shorter static array is written as is: the slot write copies it and
	// clears the tail, without a whole-destination value (SolAssignment).
	auto const* shorter = wtypeAs<awst::ARC4StaticArray>(value->wtype);
	auto const* whole = wtypeAs<awst::ARC4StaticArray>(m_native);
	if (!(std::holds_alternative<Slot>(m_destination) && shorter && whole
			&& shorter->arraySize() < whole->arraySize()
			&& awst::structurallyEquivalent(shorter->elementType(), whole->elementType())))
		value = TypeCoercion::coerceForAssignment(std::move(value), m_native, m_loc, &m_ctx.preEffects());
	value = pin(std::move(value));
	if (auto const* word = std::get_if<AssemblyWord>(&m_destination))
		m_ctx.queuePreEffect(writeAssemblyScalar(m_ctx.scope(), m_ctx.typeMapper, *word->declaration, value, m_loc));
	else if (auto const* transient = std::get_if<Transient>(&m_destination))
		m_ctx.queuePreEffect(m_ctx.transientStorage->buildWrite(*transient->declaration, value, m_loc));
	else if (auto* slot = std::get_if<Slot>(&m_destination))
	{
		EvmSlotLowering low(m_ctx, m_ctx.scope(), m_loc);
		if (slot->byteIndex)
			low.writeBytesElement(slot->address, slot->byteIndex, value, m_ctx.preEffects());
		else if (!low.writeAny(slot->address, m_type, value, m_ctx.preEffects()))
			throw std::runtime_error("Cannot write storage assignment destination");
		if (!m_type->isValueType()) return slot->address.slot;
	}
	else if (auto const* arena = std::get_if<Arena>(&m_destination))
	{
		if (arena->referenceSlot)
		{
			// A value stored into a part of a memory object. One that may not fit is assigned as a reference
			// (SolAssignment::rebindMemoryReference, writeMemoryReference) and does not come here.
			auto reference = spillEvmMemoryValue(m_ctx.typeMapper, m_type, value,
				awst::NameGen::local("__memory_reference_", "ResolvedLValue.memoryReference"), m_loc, m_ctx.preEffects(),
				source ? OneValue::builtFrom(m_ctx.typeMapper, *source) : OneValue::held());
			if (!reference) throw std::runtime_error("Cannot allocate memory assignment destination");
			writeMemoryReference(std::move(reference));
		}
		else if (arena->packedByte)
			EvmMemoryAccess::writeMemByteDirect(m_ctx.typeMapper, arena->offset,
				awst::makeExtract(valueToEvmWord(m_ctx.typeMapper, m_type, value, m_loc), 0, 1, m_loc),
				m_loc, m_ctx.preEffects());
		else if (!writeEvmMemoryValueAt(m_ctx.typeMapper, m_type, value, arena->offset, m_loc, m_ctx.preEffects()))
			throw std::runtime_error("Cannot write memory assignment destination");
	}
	else
	{
		// Non-value storage classifies as Slot, never here.
		writeTarget(target(), value);
	}
	return value;
}

Expr ResolvedLValue::writeMemoryReference(Expr offset)
{
	offset = pin(std::move(offset));
	// A member of a temporary held as a value takes the object's value: there is no pointer to rebind.
	if (std::holds_alternative<Target>(m_destination))
	{
		write(MemoryReference::readArenaValue(m_ctx, offset, m_type, m_loc));
		return offset;
	}
	auto const& arena = std::get<Arena>(m_destination);
	solAssert(arena.referenceSlot, "a memory reference is assigned without the slot that holds it");
	writeEvmMemoryPointer(m_ctx.typeMapper, arena.offset, offset, m_loc, m_ctx.preEffects());
	return offset;
}

bool ResolvedLValue::isMemoryReference() const
{
	auto const* arena = std::get_if<Arena>(&m_destination);
	return arena && arena->referenceSlot;
}

void ResolvedLValue::clear()
{
	if (auto const* arena = std::get_if<Arena>(&m_destination); arena && !m_type->isValueType())
	{
		auto offset = defaultEvmMemoryValue(m_ctx.typeMapper, m_type, m_loc, m_ctx.preEffects());
		if (arena->referenceSlot) writeMemoryReference(std::move(offset));
		else m_ctx.queuePreEffect(awst::makeAssignmentStatement(arena->offset, std::move(offset), m_loc));
		return;
	}
	if (auto const* slot = std::get_if<Slot>(&m_destination); slot && !m_type->isValueType())
	{
		EvmSlotLowering low(m_ctx, m_ctx.scope(), m_loc);
		if (!low.clearAggregate(slot->address, m_type, m_ctx.preEffects(), EvmSlotLowering::ClearMode::Delete))
			throw std::runtime_error("Cannot clear storage assignment destination");
		return;
	}
	write(TypeCoercion::makeDefaultValue(m_native, m_loc));
}

} // namespace puyasol::builder
