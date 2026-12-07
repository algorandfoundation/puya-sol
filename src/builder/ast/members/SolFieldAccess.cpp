/// @file SolFieldAccess.cpp
/// Struct field access (ARC4Struct).

#include "builder/ast/SolMemberAccess.h"
#include "builder/memory/CalldataReference.h"
#include "builder/abi/EvmValueCodec.h"
#include "builder/types/TypeMapper.h"
#include "builder/storage/slot/EvmSlotLowering.h"
#include "builder/solc/SolcTypes.h"
#include "Logger.h"

#include <libsolidity/ast/AST.h>

namespace puyasol::builder
{

std::shared_ptr<awst::Expression> SolMemberAccess::lowerField()
{
	std::string member = memberName();

	using namespace solidity::frontend;
	// A function that is a member of something other than a struct (`a.pop`, a bound `x.f`, not called) is
	// not a field: there is nothing to read, and what it is taken from is evaluated by buildMemberAccess, once.
	if (typeAs<FunctionType>(m_memberAccess.annotation().type)
		&& !typeAs<StructType>(baseExpression().annotation().type))
		return nullptr;
	if (EvmSlotLowering::isStorageStateRef(m_memberAccess))
	{
		EvmSlotLowering low(m_ctx, m_scope, m_loc);
		auto addr = low.resolve(m_memberAccess);
		return addr ? low.readAny(*addr, m_solType) : nullptr;
	}

	if (auto reference = CalldataReference::resolve(m_ctx, m_memberAccess, m_loc))
		return reference->read(m_ctx, m_loc);

	if (typeAs<solidity::frontend::MappingType>(m_memberAccess.annotation().type))
	{
		Logger::instance().error("mapping member outside a storage state or slot-handle reference", m_loc);
		return nullptr;
	}

	auto base = m_ctx.buildExpr(baseExpression());
	if (!base)
		return nullptr; // reported by the base
	// A member of a temporary (a call's result, a constructed value): the temporary is taken here, where it is
	// evaluated, so the member is a place in it and reading the member runs nothing.
	if (!*baseExpression().annotation().isLValue)
		base = m_ctx.emitSequencedOperand({}, std::move(base), true, m_loc);

	if (base->wtype && base->wtype->kind() == awst::WTypeKind::ARC4Struct)
	{
		auto const* structType = static_cast<awst::ARC4Struct const*>(base->wtype);
		awst::WType const* arc4FieldType = awst::structFieldType(structType, member);

		std::shared_ptr<awst::Expression> field = awst::makeFieldExpression(std::move(base), member, arc4FieldType ? arc4FieldType
			: m_ctx.typeMapper.map(m_memberAccess.annotation().type), m_loc);
		if (!m_memberAccess.annotation().willBeWrittenTo)
			return valueFromArc4(m_ctx.typeMapper, m_solType, std::move(field), m_loc);
		return field;
	}

	// Every struct is an ARC4Struct: a tuple (several results, calldata coordinates) has no member to read.
	solAssert(!base->wtype || base->wtype->kind() != awst::WTypeKind::WTuple, "a member is read from a tuple");
	return nullptr;
}

} // namespace puyasol::builder
