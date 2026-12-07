/// @file StorageRoutines.cpp
/// Declared in StorageRoutines.h.

#include "builder/storage/slot/runtime/StorageRoutines.h"
#include "builder/storage/StorageLayout.h"

#include <stdexcept>
#include <unordered_map>

namespace puyasol::builder
{
namespace
{
constexpr StorageRoutineInfo kRoutines[] = {
#define PUYASOL_STORAGE_ROUTINE_ROW(Routine, Name, Family, Use, OwnSubroutine) \
	{StorageRoutine::Routine, Name, StorageRoutineFamily::Family, StorageUse::Use, OwnSubroutine},
	PUYASOL_STORAGE_ROUTINES(PUYASOL_STORAGE_ROUTINE_ROW)
#undef PUYASOL_STORAGE_ROUTINE_ROW
};
} // namespace

StorageRoutineInfo const& storageRoutineInfo(StorageRoutine _routine)
{
	return kRoutines[static_cast<size_t>(_routine)];
}

std::string storageRoutineName(StorageRoutine _routine, bool _keyed, std::span<unsigned const> _shape)
{
	auto const& info = storageRoutineInfo(_routine);
	if (_keyed && info.family != StorageRoutineFamily::Bytes)
		throw std::logic_error("a keyed flavour asked of a storage routine that is not a bytes routine");
	if (!_shape.empty() && info.family != StorageRoutineFamily::DynArray)
		throw std::logic_error("an instance asked of a storage routine that is not a dynamic-array codec");
	std::string name(info.name);
	for (unsigned const number: _shape) name += "_" + std::to_string(number);
	if (_keyed) name += "_k";
	return name;
}

std::string storageRoutineId(StorageRoutine _routine, bool _keyed, std::span<unsigned const> _shape)
{
	return genericSlotPrefix + storageRoutineName(_routine, _keyed, _shape);
}

std::optional<StorageRoutine> storageRoutineOf(std::string_view _id)
{
	static std::unordered_map<std::string_view, StorageRoutine> const byName = [] {
		std::unordered_map<std::string_view, StorageRoutine> names;
		for (auto const& info: kRoutines) names.emplace(info.name, info.routine);
		return names;
	}();
	if (!_id.starts_with(genericSlotPrefix)) return std::nullopt;
	auto const found = byName.find(_id.substr(std::string_view(genericSlotPrefix).size()));
	return found == byName.end() ? std::nullopt : std::optional(found->second);
}

} // namespace puyasol::builder
