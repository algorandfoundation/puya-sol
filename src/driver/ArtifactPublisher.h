/// @file ArtifactPublisher.h
/// Artifact publication around the backend run: target validation, stale-output
/// cleanup, the new-C() deploy template, and the phase manifest.
#pragma once

#include "driver/ArtifactIO.h"
#include "awst/Node.h"
#include "driver/CliOptions.h"

#include <memory>
#include <map>
#include <optional>
#include <set>
#include <string>
#include <vector>

namespace puyasol::driver
{

using AwstRoots = std::vector<std::shared_ptr<awst::RootNode>>;

/// Validate target identities once, before deleting or publishing their files.
class BackendTargets
{
public:
	/// One program of the compilation: the stem of its artifacts, its AWST id, and whether it is a logic signature.
	struct Target { std::string stem; std::string id; bool logicSig = false; };
	/// `irFiles`: the backend also writes its intermediate representations (--output-ir), whose file names are longer.
	static std::optional<BackendTargets> collect(std::vector<Target> const& targets, bool irFiles, std::string& error);
	static std::optional<BackendTargets> collect(AwstRoots const& roots, bool irFiles, std::string& error);
	std::vector<std::string> const& ids() const { return m_ids; }
	std::set<std::string> const& requiredFiles() const { return m_requiredFiles; }
	bool owns(std::string const& filename) const;
private:
	std::vector<std::string> m_ids;
	std::map<std::string, std::string> m_stems;
	std::set<std::string> m_requiredFiles;
};

/// Invalidate the compiled programs of box-provisioned children before invoking
/// the backend, so a missing output can never be satisfied by a previous run.
bool prepareChildDeployArtifacts(
	std::string const& _outputDir,
	std::set<std::string> const& _childContracts,
	std::string& _error);

/// Remove every compiler-owned output for the current deployable target names
/// before the backend runs.
bool prepareBackendTargetArtifacts(
	std::string const& _outputDir,
	BackendTargets const& _targets,
	std::string& _error);

/// Append the record of each box-provisioned new-C() child's approval program,
/// which the deployer provisions into the parent's `__cp_<C>` box, to `_records`.
bool recordChildPrograms(
	std::string const& _outputDir,
	std::set<std::string> const& _childContracts,
	std::vector<driver::Record>& _records,
	std::string& _error);

/// Require primary backend outputs and hash every fresh file emitted for the
/// current deployable target names.
bool collectBackendTargetArtifacts(
	std::string const& _outputDir,
	BackendTargets const& _targets,
	std::vector<driver::Record>& _records,
	std::string& _error);

/// Each program of `_records` and its size, and a warning for each the network refuses for its size: an
/// application's approval and clear programs over 16,384 bytes together, a LogicSig program over 16,000. The sizes
/// are those of the emitted `.bin` files; values a deployment fills in (`TMPL_*`) come on top.
void reportProgramSizes(std::vector<driver::Record> const& _records);

/// Publication state for a single run. The manifest is its phase commit marker.
class ArtifactPublisher
{
public:
	explicit ArtifactPublisher(Options const& options): m_options(options), m_output(options.outputDir) {}
	bool begin();
	/// `evmAbi`: per contract, the text of `<contract>.abi.json` (--output-evm-abi).
	bool writeFrontend(std::string const& json, AwstRoots const& roots,
		std::set<std::string> const& children, std::set<std::string> const& linkedLibraries = {},
		driver::LifecycleRoutes lifecycle = {}, std::map<std::string, std::string> const& evmAbi = {});
	/// The state `writeFrontend` left, read back from the output folder of a frontend run: the records of its
	/// manifest (`awst.json`, `options.json` and the JSON ABI files), each checked against its file, the targets of
	/// `awst.json` and the manifest's box-provisioned children (`children`). For a backend that another tool ran on
	/// those files.
	bool resumeFrontend(std::set<std::string>& children);
	bool finishBackend(std::set<std::string> const& children);
	boost::filesystem::path awstPath() const { return m_output / "awst.json"; }
	boost::filesystem::path optionsPath() const { return m_output / "options.json"; }
	std::string const& error() const { return m_error; }
private:
	bool readFrontend(std::set<std::string>& children);
	bool publish(std::string const& phase);
	Options const& m_options;
	boost::filesystem::path m_output;
	std::optional<BackendTargets> m_targets;
	std::vector<driver::Record> m_records;
	driver::LifecycleRoutes m_lifecycle;
	/// The contracts created from a box (`--child-programs-via-box`), listed in the manifest.
	std::set<std::string> m_childPrograms;
	std::string m_error;
};

} // namespace puyasol::driver
