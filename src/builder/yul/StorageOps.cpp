/// @file StorageOps.cpp
/// EVM storage opcodes: sload, sstore, tload and tstore.

#include "builder/yul/AssemblyBuilder.h"
#include "builder/storage/TransientStorage.h"
#include "builder/storage/slot/SlotHandleAccess.h"
#include "awst/NameGen.h"

namespace puyasol::builder
{

std::shared_ptr<awst::Expression> AssemblyBuilder::handleTload(
	std::vector<std::shared_ptr<awst::Expression>> const& _args,
	awst::SourceLocation const& _loc
)
{
	return TransientStorage::readWord(m_typeMapper, TransientStorage::wordKey(ensureBiguint(_args[0], _loc), _loc), _loc);
}


void AssemblyBuilder::handleTstore(
	std::vector<std::shared_ptr<awst::Expression>> const& _args,
	awst::SourceLocation const& _loc,
	std::vector<std::shared_ptr<awst::Statement>>& _out
)
{
	auto slot = awst::Local::fresh("__tstore_slot_", "AssemblyBuilder.tstoreSlot", awst::WType::biguintType()).at(_loc);
	_out.push_back(awst::makeAssignmentStatement(slot, ensureBiguint(_args[0], _loc), _loc));
	_out.push_back(TransientStorage::writeWord(m_typeMapper, TransientStorage::wordKey(slot, _loc),
		ensureBiguint(_args[1], _loc), _loc));
}


void AssemblyBuilder::handleSstore(
	std::vector<std::shared_ptr<awst::Expression>> const& _args,
	awst::SourceLocation const& _loc,
	std::vector<std::shared_ptr<awst::Statement>>& _out
)
{
	// Full-width slot: __storage_write takes the 256-bit slot (no truncation).
	auto slotArg = slotHandleArg(_args[0], _loc);
	auto valueArg = ensureBiguint(_args[1], _loc);
	_out.push_back(SlotHandleAccess::writeSlot(std::move(slotArg), std::move(valueArg), _loc));
}


std::shared_ptr<awst::Expression> AssemblyBuilder::handleForSlot(awst::Expression const* _slot) const
{
	auto found = m_frame.slotHandles.find(_slot);
	return found == m_frame.slotHandles.end() ? nullptr : found->second.second;
}

std::shared_ptr<awst::Expression> AssemblyBuilder::slotHandleArg(
	std::shared_ptr<awst::Expression> const& _slot, awst::SourceLocation const& _loc)
{
	if (auto handle = handleForSlot(_slot.get())) return handle;
	return ensureBiguint(_slot, _loc, /*_slotArg=*/true);
}

std::shared_ptr<awst::Expression> AssemblyBuilder::handleSload(
	std::vector<std::shared_ptr<awst::Expression>> const& _args,
	awst::SourceLocation const& _loc
)
{
	// Full-width slot: __storage_read takes the 256-bit slot (no truncation).
	auto slotArg = slotHandleArg(_args[0], _loc);

	return SlotHandleAccess::readSlot(std::move(slotArg), _loc);
}

} // namespace puyasol::builder
