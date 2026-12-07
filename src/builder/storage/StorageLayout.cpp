/// @file StorageLayout.cpp
/// Loads solc's canonical storage layout for Solidity contracts.

#include <limits>
#include <algorithm>
#include "builder/storage/StorageLayout.h"
#include "Logger.h"

#include <libsolidity/ast/AST.h>
#include <libsolidity/ast/TypeProvider.h>
#include <libsolidity/ast/Types.h>

namespace puyasol::builder
{

using namespace solidity::frontend;

void StorageLayout::computeLayout(
	ContractDefinition const& _contract,
	TypeMapper& _typeMapper
)
{
	m_variables.clear();
	m_varById.clear();
	m_totalSlots = 0;

	// `contract C layout at N`: shift base slot via storageLayoutSpecifier().baseSlot.
	solidity::u256 baseSlot = 0;
	if (auto const* spec = _contract.storageLayoutSpecifier())
		if (spec->annotation().baseSlot.set())
			baseSlot = *spec->annotation().baseSlot;
	m_contract = &_contract;

	// `linearizedStateVariables(DataLocation::Storage)` is solc's authoritative
	// (declaration, slot, byteOffset) assignment; slot storage keys its words
	// by it.
	auto const* ct = solidity::frontend::TypeProvider::contract(_contract);
	std::map<solidity::u256, unsigned> variablesInSlot;
	for (auto const& [decl, slot, offset]:
		ct->linearizedStateVariables(solidity::frontend::DataLocation::Storage))
	{
		if (!decl || !decl->type())
			continue;
		SlotVariable sv;
		// solc already folds the `layout at N` base into each slot.
		sv.slot = slot;
		sv.byteOffset = offset;
		sv.byteSize = decl->type()->storageBytes();
		// The declared type is mapped here, in layout order: the type caches fill and a type with no mapping is
		// reported. A huge sparse array has no whole value (a size error), and keeps its slot facts.
		_typeMapper.tryMapStorageRepresentation(decl->type());
		auto span = decl->type()->storageSize();
		// Alone: a 32-byte or multi-slot variable, and (after the loop) a narrower one that shares its slot with none.
		sv.aloneInSlot = (sv.byteSize == 32) || span > 1;
		++variablesInSlot[sv.slot];

		m_varById[decl->id()] = m_variables.size();
		m_variables.push_back(sv);

		auto end = sv.slot + (span > 1 ? span : 1) - baseSlot;
		if (end > solidity::u256(m_totalSlots))
			m_totalSlots = end > solidity::u256(
					std::numeric_limits<unsigned>::max())
				? std::numeric_limits<unsigned>::max()
				: static_cast<unsigned>(end);
	}

	for (auto& variable: m_variables)
		variable.aloneInSlot = variable.aloneInSlot || variablesInSlot[variable.slot] == 1;

	Logger::instance().debug(
		"Storage layout (solc canonical): "
		+ std::to_string(m_variables.size()) + " variables in "
		+ std::to_string(m_totalSlots) + " slots",
		awst::SourceLocation{});
}

SlotVariable const* StorageLayout::getVarInfoById(int64_t _declId) const
{
	auto it = m_varById.find(_declId);
	return (it != m_varById.end()) ? &m_variables[it->second] : nullptr;
}

} // namespace puyasol::builder
