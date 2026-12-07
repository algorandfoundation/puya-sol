#include "builder/ast/SolFunctionCall.h"
#include "builder/ast/MemoryOperand.h"
#include "builder/ast/ResolvedOperand.h"
#include "builder/memory/MemoryReference.h"
#include "builder/ast/exprs/SolIndexAccess.h"
#include "builder/storage/slot/EvmSlotLowering.h"
#include "builder/types/TypeMapper.h"
#include "builder/types/ConversionPlan.h"
#include "builder/ast/values/AssignmentHelper.h"
#include "builder/solc/SolcTypes.h"

#include <libsolidity/ast/Types.h>

namespace puyasol::builder
{

std::shared_ptr<awst::Expression> SolFunctionCall::lowerStructConstruction()
{
	if (auto offset = MemoryOperand::resolveArenaOffset(m_ctx, m_scope, m_call, m_loc))
		return MemoryReference::readArenaValue(m_ctx, std::move(offset), m_solType, m_loc);
	auto const* structure = typeAs<solidity::frontend::StructType>(m_solType);
	auto const* representation = wtypeAs<awst::ARC4Struct>(m_wtype);
	solAssert(structure && representation, "struct construction without a struct type and its representation");
	auto const args = m_call.sortedArguments();
	auto const* constructor = structure->constructorType();
	solAssert(args.size() == constructor->parameterTypes().size(), "struct construction: the argument count differs from the member count");
	auto result = awst::makeNewStruct(representation, m_loc);
	// solc owns the argument/member conversion; ARC4 packing is a separate
	// representation step, shared with ordinary field assignments.
	// A storage argument (`S(p, 1)`, `S({inner: f()})` with `p`/`f()` a slot handle) is copied.
	auto member = [&](std::shared_ptr<awst::Expression> value, size_t i) {
		auto const* memberType = constructor->parameterTypes()[i];
		return EvmSlotLowering::convertOperand(m_ctx, m_scope, std::move(value), args[i]->annotation().type, memberType,
			m_ctx.typeMapper.map(memberType), ConversionContext::Initialization, m_loc);
	};
	auto encoded = [&](std::shared_ptr<awst::Expression> value, size_t i) {
		return AssignmentHelper::arc4EncodeForType(
			m_ctx, std::move(value), representation->fields().at(i).second, m_loc);
	};
	// Legacy copies a storage argument as it is evaluated. IR converts the arguments after all of them ran
	// (IRGeneratorForStatements, StructConstructorCall): a storage argument is the slot it names where it is
	// evaluated, and is copied then.
	std::vector<bool> held(args.size());
	auto values = CallOperands::build(m_ctx, m_call, m_loc,
		[&](solidity::frontend::Expression const& source, size_t i) {
		if (m_ctx.viaIRSequencing())
			if (auto slot = ResolvedOperand(m_ctx, m_scope, source, m_loc).heldSlot())
			{
				held[i] = true;
				return slot;
			}
		auto const* sourceType = source.annotation().type;
		auto value = member(m_ctx.buildExpr(source), i);
		if (!sourceType->isValueType() && sourceType->dataStoredIn(solidity::frontend::DataLocation::Storage))
			value = m_ctx.emitSequencedOperand({}, std::move(value), true, m_loc);
		return encoded(std::move(value), i);
	});
	for (size_t i = 0; i < values.size(); ++i)
	{
		if (held[i])
			values[i] = encoded(m_ctx.emitSequencedOperand({}, member(std::move(values[i]), i), true, m_loc), i);
		result->values[constructor->parameterNames()[i]] = std::move(values[i]);
	}
	return result;
}

} // namespace puyasol::builder
