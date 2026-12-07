#pragma once

#include "AvmLimits.h"

#include <algorithm>
#include <stdexcept>
#include <vector>

namespace puyasol::builder
{

/// Immutable scratch-space allocation for one compilation.
///
/// The compiler's fixed slots take the bottom of scratch space (call results 0,
/// MSIZE 1, delegate context 2..7, constructing flag 8, re-entry frames 9..10),
/// then the ten AVM.sol group-scratch slots 11..20 and the transient-cleanup
/// flag 21. EVM memory pages take the TOP N slots, 256-N..255: an access past
/// the last page addresses slot 256, which faults, so memory accesses carry no
/// end-of-memory check (a page's slot is base + offset / 4096).
///
/// Group-scratch slots do not depend on N: `Scratch.load` reads another
/// txn's slots by number, and every contract sees the same 11..20.
///
/// All reservations participate in backend scratch allocation.
class ScratchLayout
{
public:
	/// A memory page: the memory model's size, no larger than the one AVM value its scratch slot holds.
	static constexpr int slotSize = 4096;
	static_assert(slotSize <= avm::maxAvmBytesSize);
	static constexpr int flashSlotCount = 10;
	static constexpr int maxScratchSlot = avm::maxScratchSlotNumber;
	static constexpr int defaultMemorySlots = 5;
	/// Call results must survive callsub without aliasing linear EVM memory.
	/// Reserved only by contracts that use the return-data transport. Backend
	/// scratch allocation must respect it.
	static constexpr int returnDataSlot = 0;
	/// MSIZE when tracked (tracksMemorySize). Reserved only on use.
	static constexpr int memorySizeSlot = 1;
	/// --delegatable execution context (ExecutionContext.h), set by the entry
	/// prologue: storage app, code app, storage escrow, msg.sender, msg.value,
	/// and the calling application (0 for an account; msg.sender comparisons).
	static constexpr int contextAppSlot = 2;
	static constexpr int contextCodeAppSlot = 3;
	static constexpr int contextAddressSlot = 4;
	static constexpr int contextSenderSlot = 5;
	static constexpr int contextValueSlot = 6;
	static constexpr int contextCallerAppSlot = 7;
	/// Nonzero while this program's constructor runs (set by __postInit of a
	/// self-calling contract): a self-call then finds no code, as on EVM.
	static constexpr int constructingSlot = 8;
	/// --reentrant-calls: in a re-entry frame, its depth (0 elsewhere) and the apps above it,
	/// itob(A) ++ itob(F1) ++ ... (nearest last).
	static constexpr int frameDepthSlot = 9;
	static constexpr int frameChainSlot = 10;
	static constexpr int flashBase = 11;
	/// Nonzero once this call may have transient boxes to delete (TransientStorage).
	static constexpr int transientFlagSlot = flashBase + flashSlotCount;
	/// Memory takes the top slots: a page past the last one faults (loads/stores
	/// of slot 256), so accesses need no end-of-memory check.
	static constexpr int maxMemorySlots = maxScratchSlot - transientFlagSlot;

	explicit ScratchLayout(int _memorySlots = defaultMemorySlots, bool _trackMemorySize = false)
		: m_memorySlots(_memorySlots), m_trackMemorySize(_trackMemorySize)
	{
		if (_memorySlots < 1 || _memorySlots > maxMemorySlots)
			throw std::invalid_argument("EVM memory scratch-slot count is out of range");
	}

	int memoryFirst() const { return maxScratchSlot + 1 - m_memorySlots; }
	int memoryLast() const { return maxScratchSlot; }
	int memoryCount() const { return m_memorySlots; }
	/// MSIZE lives in memorySizeSlot, reserved only when a program reads it.
	bool tracksMemorySize() const { return m_trackMemorySize; }
	int flashFirst() const { return flashBase; }
	int flashLast() const { return flashBase + flashSlotCount - 1; }

	std::vector<int> memorySlots() const
	{
		std::vector<int> result;
		result.reserve(static_cast<size_t>(m_memorySlots));
		for (int slot = memoryFirst(); slot <= memoryLast(); ++slot)
			result.push_back(slot);
		return result;
	}

	std::vector<int> reservedSlots() const
	{
		auto result = memorySlots();
		result.reserve(static_cast<size_t>(m_memorySlots + flashSlotCount + 1));
		for (int slot = flashFirst(); slot <= flashLast(); ++slot)
			result.push_back(slot);
		if (m_trackMemorySize) result.push_back(memorySizeSlot);
		return result;
	}

private:
	int m_memorySlots;
	bool m_trackMemorySize;
};

} // namespace puyasol::builder
