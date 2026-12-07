#pragma once

#include "builder/types/TargetProfile.h"
#include "driver/CliOptions.h"

#include <libsolidity/interface/CompilerStack.h>
#include <libsolidity/interface/FileReader.h>
#include <liblangutil/EVMVersion.h>

#include <map>
#include <optional>
#include <set>
#include <string>

namespace puyasol::driver
{

struct CompilerSettings
{
	solidity::langutil::EVMVersion evmVersion;
	builder::TargetProfile target;
};

/// Resolve option-only policy before opening files. Invalid options are logged.
std::optional<CompilerSettings> resolveCompilerSettings(Options const& options);

/// Own the VFS and callback state for one compilation. Must outlive CompilerStack.
class SourceInput
{
public:
	explicit SourceInput(Options const& options);
	SourceInput(SourceInput const&) = delete;
	SourceInput& operator=(SourceInput const&) = delete;

	solidity::frontend::ReadCallback::Callback reader();
	bool load(solidity::frontend::CompilerStack& compiler);
	std::map<std::string, std::string> aliases() const;
	/// The source unit of the first --source (after load).
	std::string const& mainUnit() const { return m_mainUnit; }
	/// The source units of the files given with --source (after load): their contracts are the ones built.
	std::set<std::string> sourceUnits() const;

private:
	/// Read the file an absolute source unit name spells, if an allowed directory holds it.
	solidity::frontend::ReadCallback::Result readAbsolute(std::string const& unit, boost::filesystem::path const& path);

	Options const& m_options;
	boost::filesystem::path m_mainPath;
	std::string m_mainUnit;
	solidity::frontend::FileReader m_reader;
	std::map<std::string, std::string> m_explicitAliases;
};

/// Preserve solc's severity, diagnostic IDs and primary/secondary source ranges.
void reportCompilerDiagnostics(solidity::frontend::CompilerStack const& compiler);

} // namespace puyasol::driver
