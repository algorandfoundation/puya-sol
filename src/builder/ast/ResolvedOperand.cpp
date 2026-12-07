/// @file ResolvedOperand.cpp

#include "builder/ast/ResolvedOperand.h"
#include "builder/ast/MemoryOperand.h"
#include "builder/solc/SourceAnalysis.h"
#include "builder/solc/SolcFacts.h"
#include "builder/solc/SolcTypes.h"

#include <liblangutil/Exceptions.h>

#include <stdexcept>
#include <libsolidity/ast/Types.h>

namespace puyasol::builder
{

using namespace solidity::frontend;

namespace
{

ResolvedOperand::Kind kindOf(Type const* _type)
{
	if (!_type || _type->isValueType()) return ResolvedOperand::Kind::Value;
	if (_type->dataStoredIn(DataLocation::Storage)) return ResolvedOperand::Kind::StorageReference;
	if (_type->dataStoredIn(DataLocation::Memory)) return ResolvedOperand::Kind::MemoryReference;
	if (_type->dataStoredIn(DataLocation::CallData)) return ResolvedOperand::Kind::CalldataReference;
	// A literal, a tuple, a type: no place.
	return ResolvedOperand::Kind::Value;
}

} // namespace

ResolvedOperand::ResolvedOperand(ContractContext& _ctx, Context& _scope, Expression const& _source,
	awst::SourceLocation const& _loc):
	m_ctx(_ctx), m_scope(_scope), m_source(_source), m_loc(_loc), m_kind(kindOf(_source.annotation().type))
{}

Type const* ResolvedOperand::type() const
{
	return m_source.annotation().type;
}

bool ResolvedOperand::namesStoragePlace(Expression const& _source)
{
	return EvmSlotLowering::isStorageStateRef(_source);
}

bool ResolvedOperand::namesStorageAggregate(Expression const& _source)
{
	auto const* type = _source.annotation().type;
	return type && !type->isValueType() && type->dataStoredIn(DataLocation::Storage) && namesStoragePlace(_source);
}

std::optional<MemoryAddress> ResolvedOperand::sameObject()
{
	solAssert(!m_lowered, "an operand is lowered once");
	if (m_kind != Kind::MemoryReference) return std::nullopt;
	auto pointer = MemoryOperand::holdReference(m_ctx, m_scope, m_source, m_loc);
	if (!pointer) return std::nullopt;
	m_lowered = true;
	return MemoryAddress(std::move(pointer));
}

MemoryAddress ResolvedOperand::address(Type const* _as, bool _copy, Expr* _fresh) &&
{
	solAssert(!m_lowered, "an operand is lowered once");
	m_lowered = true;
	return MemoryAddress(MemoryOperand::buildMemoryReference(m_ctx, m_scope, m_source, _as, m_loc, _copy, _fresh));
}

ResolvedOperand::Expr ResolvedOperand::captured()
{
	solAssert(!m_lowered, "an operand is lowered once");
	if (auto const* array = typeAs<ArrayType>(type()); array && array->isByteArrayOrString())
		return std::move(*this).address(type()).offset;
	auto object = sameObject();
	return object ? std::move(object->offset) : nullptr;
}

ResolvedOperand::Expr ResolvedOperand::slot(bool _held) &&
{
	solAssert(!m_lowered, "an operand is lowered once");
	m_lowered = true;
	return EvmSlotLowering(m_ctx, m_scope, m_loc).slotOf(m_source, _held);
}

std::optional<EvmSlotLowering::Addr> ResolvedOperand::place(bool _held) &&
{
	solAssert(!m_lowered, "an operand is lowered once");
	m_lowered = true;
	EvmSlotLowering low(m_ctx, m_scope, m_loc);
	return _held ? low.resolveHeld(m_source) : low.resolve(m_source);
}

ResolvedOperand::Expr ResolvedOperand::heldSlot()
{
	solAssert(!m_lowered, "an operand is lowered once");
	auto const& node = SolcFacts::unparenthesized(m_source);
	if (m_kind != Kind::StorageReference || !namesStoragePlace(node)) return nullptr;
	m_lowered = true;
	auto slot = EvmSlotLowering(m_ctx, m_scope, m_loc).slotOf(node, true);
	return slot ? slot : awst::makeIntegerConstant(0, m_loc); // already reported
}

std::optional<EvmSlotLowering::CopySource> ResolvedOperand::copySource(Type const* _target)
{
	solAssert(!m_lowered, "an operand is lowered once");
	if (namesStoragePlace())
	{
		// An aggregate in storage, whatever its size: its words may be the destination's.
		if (type()->isValueType() || typeAs<MappingType>(type())) return std::nullopt;
		auto from = std::move(*this).place();
		if (!from) throw std::runtime_error("Cannot resolve storage copy source");
		return EvmSlotLowering::CopySource(std::move(*from));
	}
	if (m_kind != Kind::MemoryReference || !EvmSlotLowering::copyable(_target, type())
		|| !EvmSlotLowering::valueMayExceed(m_ctx.typeMapper, type())) return std::nullopt;
	// The object the operand refers to, or the object an operand that may not fit one AVM value is built as.
	auto from = sameObject();
	if (!from)
	{
		if (!mayExceedOneValue(m_ctx.typeMapper, m_source)) return std::nullopt;
		from = std::move(*this).address(type());
	}
	return EvmSlotLowering::CopySource(std::move(*from));
}

std::optional<CalldataReference> ResolvedOperand::coordinates() &&
{
	solAssert(!m_lowered, "an operand is lowered once");
	m_lowered = true;
	return CalldataReference::resolve(m_ctx, m_source, m_loc);
}

ResolvedOperand::Expr ResolvedOperand::value() &&
{
	solAssert(!m_lowered, "an operand is lowered once");
	m_lowered = true;
	return m_ctx.buildExpr(m_source);
}

} // namespace puyasol::builder
