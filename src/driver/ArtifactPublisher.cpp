#include "driver/ArtifactPublisher.h"
#include "driver/OptionsWriter.h"
#include "AvmLimits.h"
#include "Logger.h"

#include <boost/filesystem.hpp>
#include <libsolutil/CommonData.h>

#include <algorithm>
#include <cctype>
#include <cstdint>
#include <map>
#include <nlohmann/json.hpp>
#include <optional>
#include <set>
#include <string_view>

namespace fs = boost::filesystem;
using njson = nlohmann::json;

namespace puyasol::driver
{

namespace
{

/// The pages Puya splits a compiled program into: byte values, each at most one AVM value.
constexpr std::uintmax_t c_programPageBytes = avm::maxAvmBytesSize;
constexpr std::size_t c_approvalPages = avm::maxProgramPageValues;
constexpr std::uintmax_t c_approvalBytes = c_programPageBytes * c_approvalPages;
/// The longest file name the file systems the backend writes to accept.
constexpr std::size_t c_fileNameBytes = 255;
/// `<contract>.abi.json`, solc's JSON ABI of an EVM-profile contract (--output-evm-abi), and its manifest role.
constexpr std::string_view c_evmAbiSuffix = ".abi.json";
constexpr char const* c_evmAbiRole = "frontend-evm-abi";

/// What the longest file the backend writes for a program adds to its stem: `.approval.teal` (`.teal` for a logic
/// signature), or with --output-ir an intermediate file `<stem>.approval.<step>.ssa.array.opt.ir`, the step up to
/// four digits.
std::size_t longestFileSuffix(bool _logicSig, bool _irFiles)
{
	std::size_t const kind = _logicSig ? 0 : std::string_view(".approval").size();
	return kind + (_irFiles ? std::string_view(".0000.ssa.array.opt.ir") : std::string_view(".teal")).size();
}

/// A Solidity identifier ([A-Za-z_$][A-Za-z0-9_$]*): contract names such as `$BOOME`
/// are valid, and solc writes their artifacts under the same name.
bool validArtifactStem(std::string const& _stem)
{
	if (_stem.empty()
		|| !(std::isalpha(static_cast<unsigned char>(_stem.front()))
			|| _stem.front() == '_' || _stem.front() == '$'))
		return false;
	return std::all_of(_stem.begin() + 1, _stem.end(), [](unsigned char c) {
		return std::isalnum(c) || c == '_' || c == '$';
	});
}

bool belongsToTarget(std::string const& _fileName, std::string const& _stem)
{
	if (!_fileName.starts_with(_stem + "."))
		return false;
	return _fileName.ends_with(".bin")
		|| _fileName.ends_with(".teal")
		|| _fileName.ends_with(".arc32.json")
		|| _fileName.ends_with(".arc56.json")
		|| _fileName.ends_with(c_evmAbiSuffix)
		|| _fileName.ends_with(".stats.txt")
		|| _fileName.ends_with(".assembly-report")
		|| _fileName.ends_with(".puya.map")
		|| _fileName.ends_with(".ir")
		|| _fileName.ends_with(".mir");
}

/// `<stem>.ir`: the directory Puya fills with one file per IR stage under --output-ir.
bool isIrDirectory(fs::path const& _path)
{
	boost::system::error_code ec;
	return _path.extension() == ".ir" && fs::is_directory(fs::symlink_status(_path, ec));
}

/// The regular files of an IR directory, by name.
bool irFiles(fs::path const& _directory, std::vector<fs::path>& _files, std::string& _error)
{
	boost::system::error_code ec;
	for (fs::directory_iterator it(_directory, ec), end; !ec && it != end; it.increment(ec))
	{
		if (!fs::is_regular_file(it->symlink_status(ec)))
		{
			_error = "unexpected entry in backend IR directory: " + it->path().string();
			return false;
		}
		_files.push_back(it->path());
	}
	if (ec)
	{
		_error = "cannot enumerate backend IR directory " + _directory.string() + ": " + ec.message();
		return false;
	}
	std::sort(_files.begin(), _files.end());
	return true;
}

bool addRecord(
	std::vector<driver::Record>& _records,
	driver::Record _record,
	std::string& _error)
{
	auto existing = std::find_if(_records.begin(), _records.end(),
		[&](driver::Record const& record) {
			return record.path == _record.path;
		});
	if (existing == _records.end())
	{
		_records.push_back(std::move(_record));
		return true;
	}
	if (existing->digest.bytes != _record.digest.bytes
		|| existing->digest.sha256 != _record.digest.sha256)
	{
		_error = "artifact changed during validation: " + _record.path;
		return false;
	}
	return true;
}

std::string backendRole(std::string const& _fileName)
{
	if (_fileName.ends_with(".bin")) return "backend-bytecode";
	if (_fileName.ends_with(".teal")) return "backend-teal";
	if (_fileName.ends_with(".arc56.json")) return "backend-arc56";
	if (_fileName.ends_with(".json")) return "backend-json";
	if (_fileName.ends_with(".ir") || _fileName.ends_with(".mir"))
		return "backend-ir";
	return "backend-output";
}

} // namespace

bool prepareChildDeployArtifacts(
	std::string const& _outputDir,
	std::set<std::string> const& _childContracts,
	std::string& _error)
{
	auto const outputDir = fs::path(_outputDir);
	for (auto const& childName: _childContracts)
		for (auto const* suffix: {".approval.bin", ".clear.bin", ".arc56.json"})
			if (!driver::removeFileIfPresent(
				outputDir / (childName + suffix), _error))
				return false;
	return true;
}

std::optional<BackendTargets> BackendTargets::collect(
	std::vector<Target> const& _targets,
	bool _irFiles,
	std::string& _error)
{
	BackendTargets result;
	for (auto const& [stem, id, logicSig]: _targets)
	{
		if (!validArtifactStem(stem))
		{
			_error = "invalid backend artifact target name: " + stem;
			return std::nullopt;
		}
		if (auto const room = c_fileNameBytes - longestFileSuffix(logicSig, _irFiles); stem.size() > room)
		{
			_error = "program name '" + stem.substr(0, 32) + "...' (" + std::to_string(stem.size())
				+ " characters) is too long for its output files: a file name holds at most "
				+ std::to_string(c_fileNameBytes) + " bytes, which leaves " + std::to_string(room) + " for the name"
				+ (_irFiles ? " with --output-ir" : "");
			return std::nullopt;
		}
		if (auto [it, inserted] = result.m_stems.emplace(stem, id); !inserted)
		{
			_error = "backend artifact name collision: " + stem + " (" + it->second + " and " + id + ")";
			return std::nullopt;
		}
		result.m_ids.push_back(id);
		auto suffixes = logicSig
			? std::vector<std::string>{".bin", ".teal"}
			: std::vector<std::string>{".approval.bin", ".clear.bin", ".approval.teal", ".clear.teal", ".arc56.json"};
		for (auto const& suffix: suffixes) result.m_requiredFiles.insert(stem + suffix);
	}
	return result;
}

std::optional<BackendTargets> BackendTargets::collect(
	AwstRoots const& _roots,
	bool _irFiles,
	std::string& _error)
{
	std::vector<Target> targets;
	for (auto const& root: _roots)
		if (auto const* contract = dynamic_cast<awst::Contract const*>(root.get()))
			targets.push_back({contract->name, contract->id, false});
		else if (auto const* logicSig = dynamic_cast<awst::LogicSignature const*>(root.get()))
			targets.push_back({logicSig->shortName, logicSig->id, true});
	return collect(targets, _irFiles, _error);
}

bool BackendTargets::owns(std::string const& filename) const
{
	return std::any_of(m_stems.begin(), m_stems.end(), [&](auto const& target) {
		return belongsToTarget(filename, target.first);
	});
}

bool prepareBackendTargetArtifacts(
	std::string const& _outputDir,
	BackendTargets const& _targets,
	std::string& _error)
{
	auto const outputDir = fs::path(_outputDir);
	boost::system::error_code ec;
	std::vector<fs::path> stalePaths;
	for (fs::directory_iterator it(outputDir, ec), end; !ec && it != end;
		it.increment(ec))
	{
		if (_targets.owns(it->path().filename().string()))
			stalePaths.push_back(it->path());
	}
	if (ec)
	{
		_error = "cannot enumerate backend artifact directory "
			+ outputDir.string() + ": " + ec.message();
		return false;
	}
	for (auto const& path: stalePaths)
	{
		if (isIrDirectory(path))
		{
			std::vector<fs::path> files;
			if (!irFiles(path, files, _error)) return false;
			for (auto const& file: files)
				if (!driver::removeFileIfPresent(file, _error)) return false;
			if (!fs::remove(path, ec) || ec)
			{
				_error = "cannot remove stale backend IR directory " + path.string() + ": " + ec.message();
				return false;
			}
		}
		else if (!driver::removeFileIfPresent(path, _error))
			return false;
	}
	return true;
}

bool recordChildPrograms(
	std::string const& _outputDir,
	std::set<std::string> const& _childContracts,
	std::vector<driver::Record>& _records,
	std::string& _error)
{
	for (auto const& childName: _childContracts)
	{
		auto const approvalBin = fs::path(_outputDir) / (childName + ".approval.bin");
		std::vector<std::uint8_t> approval;
		driver::Digest approvalDigest;
		if (!driver::readBinary(approvalBin, approval, approvalDigest, _error, c_approvalBytes))
			return false;
		if (approval.empty())
		{
			_error = "child program is empty: " + approvalBin.string();
			return false;
		}
		_records.push_back({approvalBin.filename().string(), "child-approval-bytecode", std::move(approvalDigest)});
	}
	return true;
}

bool collectBackendTargetArtifacts(
	std::string const& _outputDir,
	BackendTargets const& _targets,
	std::vector<driver::Record>& _records,
	std::string& _error)
{
	auto const outputDir = fs::path(_outputDir);
	boost::system::error_code ec;
	std::set<std::string> foundFiles;
	auto record = [&](fs::path const& path, std::string const& fileName) {
		std::vector<std::uint8_t> contents;
		driver::Digest digest;
		if (!driver::readBinary(path, contents, digest, _error))
			return false;
		if (contents.empty())
		{
			_error = "backend artifact is empty: " + path.string();
			return false;
		}
		if (fileName.ends_with(".json"))
		{
			std::string json(contents.begin(), contents.end());
			if (njson::parse(json, nullptr, false).is_discarded())
			{
				_error = "backend emitted invalid JSON: " + path.string();
				return false;
			}
		}
		if (!addRecord(_records,
			{fileName, backendRole(fileName), std::move(digest)}, _error))
			return false;
		foundFiles.insert(fileName);
		return true;
	};
	for (fs::directory_iterator it(outputDir, ec), end; !ec && it != end;
		it.increment(ec))
	{
		auto const fileName = it->path().filename().string();
		if (!_targets.owns(fileName))
			continue;
		if (!isIrDirectory(it->path()))
		{
			if (!record(it->path(), fileName)) return false;
			continue;
		}
		std::vector<fs::path> files;
		if (!irFiles(it->path(), files, _error)) return false;
		for (auto const& file: files)
			if (!record(file, fileName + "/" + file.filename().string())) return false;
	}
	if (ec)
	{
		_error = "cannot enumerate backend artifacts in " + outputDir.string()
			+ ": " + ec.message();
		return false;
	}
	for (auto const& fileName: _targets.requiredFiles())
		if (!foundFiles.contains(fileName))
		{
			_error = "missing backend artifact "
				+ (outputDir / fileName).string();
			return false;
		}
	return true;
}

bool ArtifactPublisher::begin()
{
	boost::system::error_code error;
	fs::create_directories(m_output, error);
	if (error)
	{
		m_error = "Cannot create artifact output directory " + m_output.string() + ": " + error.message();
		return false;
	}
	// Failed compilation must never leave a prior run's commit marker valid.
	if (!driver::removeFileIfPresent(m_output / "artifact-manifest.json", m_error)
		|| !prepareChildDeployArtifacts(m_options.outputDir, {}, m_error)) return false;
	if (m_options.outputLogs && !Logger::instance().setOutputLogFile((m_output / "puya-sol.log").string()))
	{
		m_error = "Cannot open compilation log: " + (m_output / "puya-sol.log").string();
		return false;
	}
	return true;
}

bool ArtifactPublisher::writeFrontend(std::string const& json, AwstRoots const& roots,
	std::set<std::string> const& children, std::set<std::string> const& linkedLibraries,
	driver::LifecycleRoutes lifecycle, std::map<std::string, std::string> const& evmAbi)
{
	m_lifecycle = std::move(lifecycle);
	m_childPrograms = children;
	m_targets = BackendTargets::collect(roots, m_options.outputIr, m_error);
	if (!m_targets || !prepareChildDeployArtifacts(m_options.outputDir, children, m_error)
		|| !prepareBackendTargetArtifacts(m_options.outputDir, *m_targets, m_error)) return false;
	driver::Digest digest;
	if (!driver::writeJsonAtomically(awstPath(), json, digest, m_error)) return false;
	m_records.push_back({"awst.json", "frontend-awst", std::move(digest)});
	if (!puyasol::driver::writeOptions(optionsPath(), m_targets->ids(), m_options.outputDir,
		m_options.optimizationLevel, m_options.outputIr, linkedLibraries, digest, m_error)) return false;
	m_records.push_back({"options.json", "backend-options", std::move(digest)});
	// After the stale files of the targets are gone: a compile without the option leaves no JSON ABI of an earlier one.
	for (auto const& [contract, abi]: evmAbi)
	{
		auto const name = contract + std::string(c_evmAbiSuffix);
		if (!m_targets->owns(name))
		{
			m_error = "internal compiler error: no program is named `" + contract + "`, whose JSON ABI was asked for";
			return false;
		}
		if (!driver::writeJsonAtomically(m_output / name, abi, digest, m_error)) return false;
		m_records.push_back({name, c_evmAbiRole, std::move(digest)});
	}
	return publish(m_options.noPuya ? "frontend-only" : "frontend-ready");
}

namespace
{
/// A JSON file of the output folder, with the digest of its bytes.
bool readJson(fs::path const& _path, njson& _json, driver::Digest& _digest, std::string& _error)
{
	std::vector<std::uint8_t> contents;
	if (!driver::readBinary(_path, contents, _digest, _error)) return false;
	_json = njson::parse(contents.begin(), contents.end(), nullptr, false);
	if (!_json.is_discarded()) return true;
	_error = "invalid JSON: " + _path.string();
	return false;
}

/// The string member `_key` of a JSON object, or the empty string.
std::string text(njson const& _object, char const* _key)
{
	auto const member = _object.find(_key);
	return member != _object.end() && member->is_string() ? member->get<std::string>() : std::string();
}
} // namespace

bool ArtifactPublisher::resumeFrontend(std::set<std::string>& children)
{
	return readFrontend(children);
}

bool ArtifactPublisher::readFrontend(std::set<std::string>& children)
{
	auto const manifestPath = m_output / "artifact-manifest.json";
	auto refuse = [&](std::string const& _why) {
		m_error = "frontend artifact manifest " + manifestPath.string() + ": " + _why;
		return false;
	};
	njson manifest, awst, options;
	driver::Digest manifestDigest, awstDigest, optionsDigest;
	if (!readJson(manifestPath, manifest, manifestDigest, m_error)) return false;
	if (text(manifest, "schema") != "puya-sol/artifact-manifest/v1") return refuse("unknown schema");
	if (auto const phase = text(manifest, "phase"); phase != "frontend-only" && phase != "frontend-ready")
		return refuse("phase '" + phase + "' is not a frontend's");
	if (!readJson(awstPath(), awst, awstDigest, m_error) || !readJson(optionsPath(), options, optionsDigest, m_error))
		return false;

	// A frontend's records are those of its two files and of the JSON ABI files (--output-evm-abi), which must be
	// the files of the folder.
	std::map<std::string, std::pair<std::string, driver::Digest const*>> const written{
		{"awst.json", {"frontend-awst", &awstDigest}}, {"options.json", {"backend-options", &optionsDigest}}};
	auto const files = manifest.find("files");
	if (files == manifest.end() || !files->is_array()) return refuse("it lists no files");
	std::size_t found = 0;
	for (auto const& file: *files)
	{
		auto const path = text(file, "path");
		auto const role = text(file, "role");
		driver::Digest abiDigest;
		driver::Digest const* digest = nullptr;
		if (auto const expected = written.find(path); expected != written.end())
		{
			if (role == expected->second.first) digest = expected->second.second;
		}
		else if (role == c_evmAbiRole && path.ends_with(c_evmAbiSuffix) && fs::path(path).filename() == path)
		{
			njson abi;
			if (!readJson(m_output / path, abi, abiDigest, m_error)) return false;
			digest = &abiDigest;
		}
		if (!digest
			|| std::any_of(m_records.begin(), m_records.end(), [&](auto const& record) { return record.path == path; }))
			return refuse("unexpected record '" + path + "'");
		auto const bytes = file.find("bytes");
		if (bytes == file.end() || !bytes->is_number_unsigned() || bytes->get<std::uintmax_t>() != digest->bytes
			|| text(file, "sha256") != digest->sha256)
			return refuse(path + " differs from its record");
		m_records.push_back({path, role, *digest});
		found += written.contains(path);
	}
	if (found != written.size()) return refuse("its files are not the frontend's");
	if (auto const lifecycle = manifest.find("lifecycle"); lifecycle != manifest.end())
		for (auto const& [contract, routes]: lifecycle->items())
		{
			if (!lifecycle->is_object() || !routes.is_object()) return refuse("malformed lifecycle routes");
			for (auto const& [name, route]: routes.items())
			{
				// A manifest written before the completion was recorded: every route was a NoOp call.
				auto completion = text(route, "completion");
				m_lifecycle[contract][name] = {text(route, "signature"), text(route, "selector"),
					completion.empty() ? "NoOp" : std::move(completion)};
			}
		}

	// The programs of the AWST, as BackendTargets::collect reads them from its roots.
	std::vector<BackendTargets::Target> targets;
	for (auto const& root: awst)
		if (auto const type = text(root, "_type"); type == "Contract")
			targets.push_back({text(root, "name"), text(root, "id"), false});
		else if (type == "LogicSignature")
			targets.push_back({text(root, "short_name"), text(root, "id"), true});
	auto const irFiles = options.find("output_ssa_ir");
	m_targets = BackendTargets::collect(targets,
		irFiles != options.end() && irFiles->is_boolean() && irFiles->get<bool>(), m_error);
	if (!m_targets) return false;
	for (auto const& record: m_records)
		if (record.role == c_evmAbiRole && !m_targets->owns(record.path))
			return refuse("'" + record.path + "' belongs to no program of the AWST");

	if (auto const listed = manifest.find("childPrograms"); listed != manifest.end())
	{
		if (!listed->is_array()) return refuse("malformed child programs");
		for (auto const& child: *listed)
		{
			if (!child.is_string()) return refuse("malformed child programs");
			children.insert(child.get<std::string>());
		}
	}
	m_childPrograms = children;
	return true;
}

void reportProgramSizes(std::vector<driver::Record> const& _records)
{
	constexpr std::uintmax_t applicationBytes = avm::maxAppTotalProgramSize,
		logicSigBytes = avm::maxAbsoluteLogicSigProgramSize;
	std::string const approval = ".approval.bin", clear = ".clear.bin", logicSig = ".bin";
	std::map<std::string, std::uintmax_t> sizes;
	for (auto const& record: _records)
		if (record.role == "backend-bytecode") sizes[record.path] = record.digest.bytes;
	for (auto const& [path, bytes]: sizes)
		if (path.ends_with(approval))
		{
			auto const name = path.substr(0, path.size() - approval.size());
			auto const cleared = sizes.find(name + clear);
			auto const clearBytes = cleared == sizes.end() ? 0 : cleared->second;
			Logger::instance().info("built " + name + ": approval " + std::to_string(bytes) + " bytes, clear "
				+ std::to_string(clearBytes) + " bytes");
			if (bytes + clearBytes > applicationBytes)
				Logger::instance().warning("program " + name + " is " + std::to_string(bytes + clearBytes)
					+ " bytes (approval " + std::to_string(bytes) + ", clear " + std::to_string(clearBytes)
					+ "): an application's approval and clear programs hold at most "
					+ std::to_string(applicationBytes) + " bytes together, so the network refuses it. "
					"--creation-runtime-separation, --child-programs-via-box and --link-library reduce a program's "
					"size (see \"Program size\" in the documentation)");
		}
		else if (!path.ends_with(clear))
		{
			auto const name = path.substr(0, path.size() - logicSig.size());
			Logger::instance().info("built LogicSig " + name + ": " + std::to_string(bytes) + " bytes");
			if (bytes > logicSigBytes)
				Logger::instance().warning("LogicSig program " + name + " is " + std::to_string(bytes)
					+ " bytes: a LogicSig program holds at most " + std::to_string(logicSigBytes)
					+ " bytes, so the network refuses it");
		}
}

bool ArtifactPublisher::finishBackend(std::set<std::string> const& children)
{
	if (recordChildPrograms(m_options.outputDir, children, m_records, m_error)
		&& collectBackendTargetArtifacts(m_options.outputDir, m_targets.value(), m_records, m_error)
		&& publish("backend-complete"))
	{
		reportProgramSizes(m_records);
		return true;
	}
	return false;
}

bool ArtifactPublisher::publish(std::string const& phase)
{
	auto path = m_output / "artifact-manifest.json";
	if (!driver::writeManifest(path, phase, m_records, m_lifecycle, m_childPrograms, m_error)) return false;
	Logger::instance().debug("Wrote: " + path.string());
	return true;
}

} // namespace puyasol::driver
