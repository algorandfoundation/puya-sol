#include "driver/CompilerSetup.h"
#include "driver/CompilerIdentity.h"
#include "driver/XchainTemplate.h"
#include "Logger.h"

#include <libsolidity/interface/ImportRemapper.h>
#include <liblangutil/SourceReferenceFormatter.h>


#include <algorithm>
#include <fstream>
#include <iostream>
#include <iterator>
#include <sstream>
#include <stdexcept>
#include <vector>

namespace fs = boost::filesystem;

namespace puyasol::driver
{
namespace
{

std::map<std::string, std::string> sourceFileAliases(
	solidity::frontend::FileReader const& reader)
{
	using Reader = solidity::frontend::FileReader;
	std::map<std::string, std::string> result;
	auto prefixes = reader.includePaths();
	prefixes.push_back(reader.basePath());
	for (auto const& [unit, _]: reader.sourceUnits())
	{
		// FileReader has no public resolved-path map. Match its normalized
		// base/include candidates only after a successful read, never basenames.
		std::string path = unit.starts_with("file://") ? unit.substr(7) : unit;
		auto const filesUnder = [&](std::vector<fs::path> const& _prefixes) {
			std::set<fs::path> candidates;
			for (auto const& prefix: _prefixes)
			{
				// A candidate under a directory this user cannot stat (a verified
				// remapping's /root/... target) is not a match, never an error.
				fs::path candidate;
				try
				{
					candidate = Reader::normalizeCLIPathForVFS(prefix / path, Reader::SymlinkResolution::Enabled);
				}
				catch (fs::filesystem_error const&)
				{
					continue;
				}
				boost::system::error_code statError;
				if (fs::is_regular_file(candidate, statError)) candidates.insert(std::move(candidate));
			}
			return candidates;
		};
		auto candidates = filesUnder(prefixes);
		// An absolute name that no prefix holds was read by its own path (SourceInput::readAbsolute).
		if (candidates.empty() && fs::path(path).is_absolute()) candidates = filesUnder({fs::path()});
		if (candidates.size() == 1) result.emplace(candidates.begin()->string(), unit);
	}
	return result;
}

solidity::frontend::FileReader setupFileReader(
	Options const& _opts,
	fs::path const& _mainPath)
{
	auto const _sourceDir = _mainPath.parent_path();
	// Preserve the explicit-root policy; solc owns all source-unit normalization.
	std::optional<fs::path> importRoot;
	for (auto const& path: _opts.importPaths)
	{
		auto root = fs::absolute(path).lexically_normal();
		auto relative = _mainPath.lexically_normal().lexically_relative(root);
		if (relative.empty() || *relative.begin() == "..") continue;
		if (!importRoot || std::distance(root.begin(), root.end())
			< std::distance(importRoot->begin(), importRoot->end()))
			importRoot = std::move(root);
	}
	// Without --import-path the source's parent folder (imports like "../lib/x.sol"), but never the file system's
	// root: a source in /tmp does not make every file readable.
	auto const parent = _sourceDir.parent_path();
	auto const _projectRoot = importRoot.value_or(parent == parent.root_path() ? _sourceDir : parent);
	fs::path nodeModules = _projectRoot / "node_modules";

	solidity::frontend::FileReader fileReader(
		_projectRoot, // base path
		{}            // allowed directories (populated below)
	);

	fileReader.allowDirectory(_sourceDir);
	fileReader.allowDirectory(_projectRoot);

	// Add node_modules as include path (for @openzeppelin etc.)
	boost::system::error_code nodeModulesError;
	if (fs::exists(nodeModules, nodeModulesError))
	{
		fileReader.addIncludePath(nodeModules);
		fileReader.allowDirectory(nodeModules);
	}

	// Resolve stdlib roots from the executable's path (/proc/self/exe; _NSGetExecutablePath on macOS).
	// CMake stages the supported layout next to a build-tree executable and
	// installs it one directory above bin/:
	//   <exe-dir>/share/puya-sol/       — build tree
	//   <exe-dir>/../share/puya-sol/    — installed tree
	try
	{
		if (auto const executable = executableDirectory())
		{
			fs::path exeDir(executable->string());
			std::vector<fs::path> libsBases{
				exeDir / "share" / "puya-sol",
				exeDir.parent_path() / "share" / "puya-sol",
			};
			bool found = false;
			for (auto const& libsBase: libsBases)
			{
				if (fs::exists(libsBase / "libs"))
				{
					fileReader.addIncludePath(libsBase);
					fileReader.allowDirectory(libsBase);
					Logger::instance().debug("bundled libraries: " + (libsBase / "libs").string());
					found = true;
					break;
				}
			}
			if (!found)
				Logger::instance().debug("no bundled libraries next to " + exeDir.string()
					+ ": an import of libs/AVM.sol will not resolve");
		}
	}
	catch (...) { /* best-effort, never fatal */ }

	// User-specified import paths.
	for (auto const& ip: _opts.importPaths)
	{
		auto absIp = solidity::frontend::FileReader::normalizeCLIPathForVFS(ip);
		if (absIp != fileReader.basePath()
			&& std::find(fileReader.includePaths().begin(),
				fileReader.includePaths().end(), absIp) == fileReader.includePaths().end())
			fileReader.addIncludePath(absIp);
		fileReader.allowDirectory(absIp);
	}

	return fileReader;
}

std::optional<std::string> readSourceFile(std::string const& _path)
{
	boost::system::error_code error;
	if (!fs::is_regular_file(_path, error)) return std::nullopt;
	std::ifstream file(_path, std::ios::binary);
	if (!file.is_open()) return std::nullopt;
	std::ostringstream ss;
	ss << file.rdbuf();
	if (file.bad() || ss.bad()) return std::nullopt;
	return ss.str();
}

void applyRemappings(
	solidity::frontend::CompilerStack& _compiler,
	solidity::frontend::FileReader& _fileReader,
	std::vector<std::string> const& _remappings)
{
	if (_remappings.empty())
		return;

	auto& logger = puyasol::Logger::instance();
	std::vector<solidity::frontend::ImportRemapper::Remapping> parsedRemappings;
	for (auto const& remapStr: _remappings)
	{
		auto parsed = solidity::frontend::ImportRemapper::parseRemapping(remapStr);
		if (!parsed) throw std::logic_error("a remapping accepted at option parsing does not parse: " + remapStr);
		parsedRemappings.push_back(parsed.value());
		logger.debug("Remapping: '" + parsed->prefix + "' => '" + parsed->target + "'");
		// An absolute target is allowed, not searched: SourceInput::reader reads the files under it by their
		// own path. A verified remapping can name another machine's directory (/root/..., /Users/...): one
		// this user cannot stat is skipped, not thrown on, as every optional path this setup probes.
		fs::path targetPath(parsed->target);
		boost::system::error_code statError;
		if (targetPath.is_absolute() && fs::exists(targetPath, statError))
			_fileReader.allowDirectory(targetPath);
	}
	_compiler.setRemappings(parsedRemappings);
}

} // namespace

std::optional<CompilerSettings> resolveCompilerSettings(Options const& opts)
{
	using solidity::langutil::EVMVersion;
	// solc's default, its current version; a later one is experimental, which solc selects only in its
	// experimental mode (--experimental).
	auto version = opts.evmVersion.empty()
		? std::optional<EVMVersion>{EVMVersion::current()}
		: EVMVersion::fromString(opts.evmVersion);
	if (!version)
	{
		Logger::instance().error("Unknown EVM version '" + opts.evmVersion + "' (expected a solc-supported name)");
		return std::nullopt;
	}
	if (version->isExperimental())
	{
		Logger::instance().error("EVM version '" + version->name() + "' is experimental: solc selects it only in "
			"experimental mode, which puya-sol does not have (the latest version is " + EVMVersion::current().name() + ")");
		return std::nullopt;
	}
	CompilerSettings settings{*version, opts.target};
	auto& target = settings.target;
	bool const evmAbi = opts.contractAbi == "evm";
	target.evmSelectors |= evmAbi;
	target.evmEvents = opts.events == "evm";
	target.contractAbi = evmAbi ? builder::ContractAbi::Evm : builder::ContractAbi::Arc4;
	// Option conflicts, reported in this order; the first one stops.
	std::pair<bool, std::string> const conflicts[] = {
		// A linked library call runs a delegate copy of the library's app.
		{!target.linkedLibraryCalls.empty() && !(target.delegatable && target.delegateCalls),
			"--link-library requires --delegatable (the library is a delegatecall target) and --delegate-calls (its "
			"callers delegate to it)"},
		{!opts.events.empty() && opts.events != "arc28" && opts.events != "evm", "--events must be arc28 or evm"},
		{target.delegatableChildren && !target.delegatable, "--delegatable-children requires --delegatable"},
		{target.evmCalldataRoutes && evmAbi,
			"--evm-calldata-routes applies to --contract-abi arc4 (EVM-ABI contracts always take EVM calldata)"},
		{opts.outputEvmAbi && !evmAbi,
			"--output-evm-abi requires --contract-abi evm (solc's JSON ABI describes the calls of an EVM-profile "
			"program; an ARC-4 contract is described by its ARC-56 file)"},
		{opts.xchainTemplate.empty() && opts.xchainPlaceholder != Options{}.xchainPlaceholder,
			"--xchain-placeholder requires --xchain-template"},
		{!opts.xchainTemplate.empty() && !evmAbi,
			"--xchain-template requires --contract-abi evm (the xchain account model lives in the 160-bit namespace)"},
	};
	for (auto const& [conflict, message]: conflicts)
		if (conflict)
		{
			Logger::instance().error(message);
			return std::nullopt;
		}
	// The EVM profile always has an account template: an Ethereum identity E names the LogicSig account A(E), so
	// no 160-bit address is ever paid, read or adopted as a keyless account.
	if (evmAbi)
	{
		auto const& bytes = opts.xchainTemplate.empty() ? defaultXchainTemplate() : opts.xchainTemplate;
		auto const& placeholder = opts.xchainPlaceholder;
		auto match = std::search(bytes.begin(), bytes.end(), placeholder.begin(), placeholder.end());
		if (placeholder.size() != 20 || match == bytes.end()
			|| std::search(match + 1, bytes.end(), placeholder.begin(), placeholder.end()) != bytes.end())
		{
			Logger::instance().error("--xchain-template must contain the owner placeholder exactly once");
			return std::nullopt;
		}
		// From version 13 the node rejects a LogicSig whose program hash is an
		// Ed25519 point. A fixed template cannot salt per owner, so about half
		// of all owners' accounts would be unusable.
		if (bytes.front() >= 13)
		{
			Logger::instance().error("--xchain-template is a version " + std::to_string(bytes.front())
				+ " program; assemble the LogicSig template as version 12 or lower (from 13 the node rejects "
				"programs whose hash is an Ed25519 point, about half of all owners)");
			return std::nullopt;
		}
		target.xchainAccounts = builder::TargetProfile::XchainAccounts{
			{bytes.begin(), match}, {match + 20, bytes.end()}};
	}
	return settings;
}

SourceInput::SourceInput(Options const& options):
	m_options(options), m_mainPath(fs::absolute(options.sourceFiles.at(0)).lexically_normal()),
	m_reader(setupFileReader(options, m_mainPath))
{}

solidity::frontend::ReadCallback::Callback SourceInput::reader()
{
	using solidity::frontend::ReadCallback;
	// solc looks a source unit name up under the base path and the include paths, an absolute one as well: a tree
	// that keeps `/abs/lib/X.sol` at `<base path>/abs/lib/X.sol` compiles. An absolute name those do not hold (an
	// import through a remapping with an absolute target) names its file by itself, as it does for solc run
	// without a base path.
	return [this, lookup = m_reader.reader()](std::string const& kind, std::string const& unit) {
		std::string const path = unit.starts_with("file://") ? unit.substr(7) : unit;
		auto found = lookup(kind, unit);
		if (found.success || kind != ReadCallback::kindString(ReadCallback::Kind::ReadFile)
			|| !fs::path(path).is_absolute() || !found.responseOrErrorMessage.starts_with("File not found"))
			return found;
		auto own = readAbsolute(unit, path);
		// The lookup's message lists where it searched.
		return own.success || own.responseOrErrorMessage != "File not found." ? own : found;
	};
}

solidity::frontend::ReadCallback::Result SourceInput::readAbsolute(std::string const& unit, fs::path const& path)
{
	using Reader = solidity::frontend::FileReader;
	using Result = solidity::frontend::ReadCallback::Result;
	auto const normal = [](fs::path const& p) { return Reader::normalizeCLIPathForVFS(p, Reader::SymlinkResolution::Enabled); };
	try
	{
		auto const file = normal(path);
		boost::system::error_code statError;
		if (!fs::exists(file, statError)) return Result{false, "File not found."};
		auto allowed = m_reader.allowedDirectories();
		allowed.insert(m_reader.basePath());
		allowed.insert(m_reader.includePaths().begin(), m_reader.includePaths().end());
		if (std::none_of(allowed.begin(), allowed.end(), [&](fs::path const& directory) {
				return Reader::isPathPrefix(normal(directory), file); }))
			return Result{false, "File outside of allowed directories."};
		auto contents = readSourceFile(file.string());
		if (!contents) return Result{false, "Not a valid file."};
		if (m_reader.cliPathToSourceUnitName(file) == unit) m_reader.addOrUpdateFile(file, *contents);
		else
		{
			auto units = m_reader.sourceUnits();
			units[unit] = *contents;
			m_reader.setSourceUnits(std::move(units));
		}
		return Result{true, std::move(*contents)};
	}
	catch (fs::filesystem_error const&)
	{
		return Result{false, "File not found."};
	}
}

bool SourceInput::load(solidity::frontend::CompilerStack& compiler)
{
	auto& logger = Logger::instance();
	// Remapping include paths must be finalized before naming any explicit file.
	applyRemappings(compiler, m_reader, m_options.remappings);
	solidity::frontend::FileReader::FileSystemPathSet paths;
	for (auto const& path: m_options.sourceFiles) paths.insert(fs::absolute(path));
	auto collisions = m_reader.detectSourceUnitNameCollisions(paths);
	for (auto const& [unit, files]: collisions)
	{
		std::string message = "Source unit name collision detected: " + unit + " matches";
		for (auto const& file: files) message += " '" + file.string() + "'";
		logger.error(message);
	}
	if (!collisions.empty()) return false;
	for (size_t i = 0; i < m_options.sourceFiles.size(); ++i)
	{
		auto path = fs::absolute(m_options.sourceFiles[i]);
		auto unit = m_reader.cliPathToSourceUnitName(path);
		m_explicitAliases[path.string()] = unit;
		if (i == 0) m_mainUnit = unit;
		// Repeated spellings of the same normalized file are one source.
		// Different files were rejected above.
		if (m_reader.sourceUnits().contains(unit)) continue;
		auto contents = readSourceFile(path.string());
		if (!contents)
		{
			logger.error("Cannot read source file: " + path.string());
			return false;
		}
		m_reader.addOrUpdateFile(path, std::move(*contents));
		logger.debug(i == 0 ? "Source: " + path.string() : "Additional source: " + unit);
	}
	compiler.setSources(m_reader.sourceUnits());
	return true;
}

std::map<std::string, std::string> SourceInput::aliases() const
{
	auto result = sourceFileAliases(m_reader);
	for (auto const& [path, unit]: m_explicitAliases) result[path] = unit;
	return result;
}

std::set<std::string> SourceInput::sourceUnits() const
{
	std::set<std::string> units;
	for (auto const& [path, unit]: m_explicitAliases) units.insert(unit);
	return units;
}

void reportCompilerDiagnostics(solidity::frontend::CompilerStack const& _compiler)
{
	auto& logger = puyasol::Logger::instance();
	for (auto const& error: _compiler.errors())
	{
		auto message = solidity::langutil::SourceReferenceFormatter::formatErrorInformation(
			*error, _compiler, false, true);
		while (!message.empty() && message.back() == '\n') message.pop_back();
		using Severity = solidity::langutil::Error::Severity;
		// The bundled library's stubs are not the user's code: solc's remarks on them would come with every compile.
		if (auto const* location = error->sourceLocation(); error->severity() != Severity::Error && location
			&& location->sourceName && *location->sourceName == "libs/AVM.sol") continue;
		switch (error->severity())
		{
		case Severity::Info: logger.info(message); break;
		case Severity::Warning: logger.warning(message); break;
		case Severity::Error: logger.error(message); break;
		}
	}
}

} // namespace puyasol::driver
