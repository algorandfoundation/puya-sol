#pragma once

#include "builder/types/TypeMapper.h"

#include <libsolidity/ast/ASTForward.h>
#include "builder/solc/SolcFwd.h"
#include <libsolutil/Numeric.h>

#include <cstddef>
#include <map>
#include <string>
#include <vector>

namespace puyasol::builder
{

/// Slots below this are the DECLARED region: their pages hold the words from
/// word 0 and keep them; pages above hold only their stored range and are given
/// back by zeros (storage-format.md). Keccak-derived slots are astronomically
/// larger, so a single runtime comparison splits the regimes. 2^16 is generous:
/// no real contract declares 65,536 top-level slots.
inline constexpr unsigned long long kEvmDenseSlotLimit = 1ULL << 16;
/// Slots per page box (64 x 32 B = 2048 B, exactly one box-reference budget).
inline constexpr unsigned kEvmSlotsPerPage = 64;
/// The root-subroutine ID prefix of the slot storage runtime (see EvmSlotCodec.h).
inline constexpr char genericSlotPrefix[] = "__puyasol_";

/// Describes a single state variable's position in solc's canonical storage layout.
struct SlotVariable
{
	solidity::u256 slot = 0;   ///< EVM slot number (layout-at bases can be near 2^256)
	unsigned byteOffset = 0;   ///< Byte offset within the 32-byte slot (EVM low-order)
	unsigned byteSize = 0;     ///< Size in bytes (from Type::storageBytes())
	bool aloneInSlot = false;  ///< True if no other variable shares its slot
};

/// Solidity's canonical logical storage layout. Slot/offset assignment always
/// comes from solc; StorageMapper binds immutables to their globals.
class StorageLayout
{
public:
	/// Compute solc's canonical slot assignment for a contract.
	void computeLayout(
		solidity::frontend::ContractDefinition const& _contract,
		TypeMapper& _typeMapper
	);

	/// The contract this layout was computed for (nullptr before compute).
	/// Used to tell "our var is missing" (a real layout bug) apart from "this
	/// declaration belongs to ANOTHER contract" (a foreign reference some pass
	/// speculatively lowered and will discard).
	solidity::frontend::ContractDefinition const* contract() const
	{
		return m_contract;
	}

	/// Look up a variable's slot info by declaration ID.
	SlotVariable const* getVarInfoById(int64_t _declId) const;

	/// Number of USED slots (relative count — layout-at bases don't inflate it).
	unsigned totalSlots() const { return m_totalSlots; }

private:
	std::vector<SlotVariable> m_variables;        ///< in layout order
	std::map<int64_t, size_t> m_varById;          ///< declId → index in m_variables
	unsigned m_totalSlots = 0;
	solidity::frontend::ContractDefinition const* m_contract = nullptr;
};

} // namespace puyasol::builder
