#include "builder/types/ScratchLayout.h"

#include <cstddef>
#include <iostream>
#include <stdexcept>

namespace
{

bool require(bool _condition, char const* _message)
{
	if (_condition)
		return true;
	std::cerr << _message << '\n';
	return false;
}

} // namespace

int main()
{
	using puyasol::builder::ScratchLayout;
	bool ok = true;

	ScratchLayout defaults;
	ok &= require(defaults.memoryFirst() == 251 && defaults.memoryLast() == 255,
		"default memory is not the top five slots");
	ok &= require(defaults.reservedSlots().size() == 15,
		"default reservations are incomplete");

	ScratchLayout extended{7};
	ok &= require(extended.memoryFirst() == 249 && extended.memoryLast() == 255,
		"extended memory does not end at slot 255");
	ok &= require(ScratchLayout::transientFlagSlot == 21 && extended.flashFirst() == 11 && extended.flashLast() == 20,
		"fixed reservations moved");
	// The transient-cleanup flag is reserved only when a program uses it.
	auto extendedSlots = extended.reservedSlots();
	bool contiguous = extendedSlots.size() == 17;
	for (size_t i = 0; contiguous && i < extendedSlots.size(); ++i)
		contiguous = extendedSlots[i] == static_cast<int>(i < 7 ? 249 + i : 11 + i - 7);
	ok &= require(contiguous, "extended reservations are not memory then group scratch");

	ok &= require(ScratchLayout::maxMemorySlots == 234 && ScratchLayout::maxMemorySlots
			== ScratchLayout::maxScratchSlot - ScratchLayout::transientFlagSlot,
		"maximum memory-slot policy changed");
	ScratchLayout maximum{ScratchLayout::maxMemorySlots};
	ok &= require(maximum.memoryFirst() == ScratchLayout::transientFlagSlot + 1 && maximum.memoryLast() == 255,
		"maximum CLI layout overlaps the fixed slots");
	ScratchLayout tracked{ScratchLayout::maxMemorySlots, true};
	auto trackedSlots = tracked.reservedSlots();
	ok &= require(tracked.memoryCount() == maximum.memoryCount()
		&& trackedSlots.size() == maximum.reservedSlots().size() + 1
		&& trackedSlots.back() == ScratchLayout::memorySizeSlot
		&& trackedSlots.back() < tracked.flashFirst(),
		"MSIZE bookkeeping overlaps memory or reduces its capacity");

	for (int invalid: {0, ScratchLayout::maxMemorySlots + 1})
	{
		bool rejected = false;
		try { ScratchLayout layout{invalid}; (void)layout; }
		catch (std::invalid_argument const&) { rejected = true; }
		ok &= require(rejected, "invalid scratch layout was accepted");
	}

	return ok ? 0 : 1;
}
