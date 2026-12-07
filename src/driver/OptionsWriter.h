#pragma once

#include "driver/ArtifactIO.h"

#include <boost/filesystem/path.hpp>

#include <set>
#include <string>
#include <vector>

namespace puyasol::driver
{

/// Atomically write the puya options.json for the complete compilation set.
bool writeOptions(
	boost::filesystem::path const& _path,
	std::vector<std::string> const& _contractNames,
	std::string const& _outputDir,
	int _optimizationLevel,
	bool _outputIr,
	std::set<std::string> const& _linkedLibraries,
	driver::Digest& _digest,
	std::string& _error
);

} // namespace puyasol::driver
