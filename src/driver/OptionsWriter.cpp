#include "driver/OptionsWriter.h"

#include <nlohmann/json.hpp>

namespace puyasol::driver
{

using njson = nlohmann::json;

bool writeOptions(
	boost::filesystem::path const& _path,
	std::vector<std::string> const& _contractNames,
	std::string const& _outputDir,
	int _optimizationLevel,
	bool _outputIr,
	std::set<std::string> const& _linkedLibraries,
	driver::Digest& _digest,
	std::string& _error
)
{
	if (_contractNames.empty())
	{
		_error = "options compilation set cannot be empty";
		return false;
	}
	njson opts;
	opts["compilation_set"] = njson::object();
	for (auto const& name: _contractNames)
	{
		if (name.empty())
		{
			_error = "options compilation target name cannot be empty";
			return false;
		}
		if (opts["compilation_set"].contains(name))
		{
			_error = "duplicate compilation target: " + name;
			return false;
		}
		opts["compilation_set"][name] = _outputDir;
	}
	opts["output_teal"] = true;
	opts["output_source_map"] = false;
	opts["output_arc32"] = false;
	opts["output_arc56"] = true;
	opts["output_bytecode"] = true;
	opts["debug_level"] = 1;
	opts["optimization_level"] = _optimizationLevel;
	opts["target_avm_version"] = 13;
	// ARC-4 methods and logic signatures check each argument they decode; set here, not left to Puya's default.
	opts["validate_abi_args"] = true;
	opts["template_vars_prefix"] = "TMPL_";
	opts["cli_template_definitions"] = njson::object();
	// --link-library calls and `address(L)`: the deployer links each library's app id.
	for (auto const& library: _linkedLibraries)
		opts["cli_template_definitions"]["LIB_" + library] = 0;
	if (_outputIr)
	{
		opts["output_ssa_ir"] = true;
		opts["output_optimization_ir"] = true;
		opts["output_destructured_ir"] = true;
		opts["output_memory_ir"] = true;
	}

	return driver::writeJsonAtomically(
		_path, opts.dump(2) + '\n', _digest, _error);
}

} // namespace puyasol::driver
