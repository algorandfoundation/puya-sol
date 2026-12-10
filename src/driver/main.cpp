/// @file main.cpp
/// Fixed compiler pipeline. Scoped owners retain solc, callback and AWST lifetimes.

#include "Logger.h"
#include "builder/program/AWSTBuilder.h"
#include "builder/types/EncodedSize.h"
#include "driver/ArtifactPublisher.h"
#include "driver/CliOptions.h"
#include "driver/CompilerIdentity.h"
#include "driver/CompilerSetup.h"
#include "awst/AWSTSerializer.h"
#include "driver/PuyaRunner.h"

#include <libsolidity/interface/ABI.h>
#include <libsolutil/CommonData.h>
#include <libsolutil/JSON.h>
#include <libsolutil/UTF8.h>

#include <array>
#include <boost/filesystem.hpp>
#include <exception>
#include <iostream>
#include <system_error>
#include <unistd.h>

namespace
{
using namespace puyasol;
using namespace puyasol::driver;

// Only the CLI owns process signal policy. The handler does no work beyond
// setting a flag; PuyaRunner kills the backend group and reaps its child.
// SIGHUP is what a closed terminal or a dropped session sends; the backend runs in its own process group, so a
// signal that ends the compiler unhandled would leave it running and writing programs.
struct BackendSignals
{
	static inline volatile std::sig_atomic_t pending = 0;
	static constexpr std::array<int, 4> handled{SIGINT, SIGTERM, SIGHUP, SIGQUIT};
	std::array<struct sigaction, handled.size()> previous{};
	BackendSignals()
	{
		pending = 0;
		struct sigaction action{};
		action.sa_handler = [](int signal) { pending = signal; };
		sigemptyset(&action.sa_mask);
		for (size_t i = 0; i < handled.size(); ++i)
			if (::sigaction(handled[i], &action, &previous[i]))
			{
				auto const error = errno;
				restore(i);
				throw std::system_error(error, std::generic_category(),
					"install the handler of signal " + std::to_string(handled[i]));
			}
	}
	~BackendSignals() { restore(handled.size()); }
	/// The handlers before the first `_count` were installed.
	void restore(size_t _count) const
	{
		for (size_t i = 0; i < _count; ++i)
			::sigaction(handled[i], &previous[i], nullptr);
	}
};

/// The AWST, the options of the backend and the manifest are JSON, and JSON text is UTF-8: a path they name
/// that is not UTF-8 is an error.
bool pathsAreUtf8(Options const& opts, SourceInput const& input, solidity::frontend::CompilerStack const& compiler)
{
	std::set<std::string> paths{opts.outputDir};
	for (auto const& name: compiler.sourceNames()) paths.insert(name);
	for (auto const& [path, unit]: input.aliases()) paths.insert(path);
	bool valid = true;
	for (auto const& path: paths)
		if (!solidity::util::validateUTF8(path))
		{
			Logger::instance().error("path is not valid UTF-8: " + path);
			valid = false;
		}
	return valid;
}

/// The exit status of a run: 0 built; 1 the sources did not compile; 2 a usage error; 3 the backend failed or left
/// incomplete artifacts; 128 + n interrupted by signal n.
constexpr int backendFailed = 3;

/// The step after the backend: its artifacts are checked and the manifest is published. The exit status.
int finishBackend(ArtifactPublisher& artifacts, std::set<std::string> const& children)
{
	if (!artifacts.finishBackend(children))
	{
		Logger::instance().error("Backend artifact validation failed: " + artifacts.error());
		return backendFailed;
	}
	Logger::instance().debug("Backend artifacts validated successfully");
	return 0;
}

/// --finish-backend: that step alone, on the output folder of a frontend run whose backend another tool ran.
int finishOutputDirectory(Options const& opts)
{
	if (!opts.sourceFiles.empty())
	{
		std::cerr << "Error: --finish-backend compiles no source: it takes --output-dir only" << std::endl;
		return 2;
	}
	ArtifactPublisher artifacts(opts);
	std::set<std::string> children;
	if (!artifacts.resumeFrontend(children))
	{
		Logger::instance().error("Cannot read frontend artifacts: " + artifacts.error());
		return 1;
	}
	return finishBackend(artifacts, children);
}

int compile(Options const& opts, char const* program)
{
	auto& logger = Logger::instance();
	// Usage errors exit 2, as an unknown option does (parseArgs).
	if (opts.sourceFiles.empty())
	{
		logger.error(std::string("--source is required. Run ") + program + " --help for the options.");
		return 2;
	}
	if (!opts.noPuya && opts.puyaPath.empty())
	{
		logger.error("--puya-path is required (or use --no-puya)");
		return 2;
	}
	// The paths, before the frontend runs. A --puya-path without a slash is looked up in PATH when it runs.
	if (!opts.noPuya && opts.puyaPath.find('/') != std::string::npos && ::access(opts.puyaPath.c_str(), X_OK) != 0)
	{
		logger.error("--puya-path " + opts.puyaPath + ": not an executable file");
		return 2;
	}
	// An import path known not to be a directory; one this process cannot even look at is left to the compile.
	for (auto const& path: opts.importPaths)
	{
		boost::system::error_code error;
		auto const type = boost::filesystem::status(path, error).type();
		if (type == boost::filesystem::file_not_found || type == boost::filesystem::regular_file)
		{
			logger.error("--import-path " + path + ": no such directory");
			return 2;
		}
	}
	auto settings = resolveCompilerSettings(opts);
	if (!settings) return 2;

	ArtifactPublisher artifacts(opts);
	if (!artifacts.begin())
	{
		logger.error(artifacts.error());
		return 1;
	}
	logger.debug("puya-sol " + puyasol::driver::compilerIdentity().version);
	if (opts.target.reentrantCalls)
		logger.warning("--reentrant-calls is EXPERIMENTAL and unfinished: storage boxes a re-entered frame writes are"
			" limited to 4096 bytes, and a failing re-entered call aborts the transaction.");
	// Destruction is reversed: roots, builder, compiler, then its input/callback.
	SourceInput input(opts);
	solidity::frontend::CompilerStack compiler(input.reader());
	if (!input.load(compiler)) return 1;
	compiler.setEVMVersion(settings->evmVersion);
	logger.debug("EVM version set to: " + settings->evmVersion.name());
	logger.debug("Parsing and type-checking...");
	bool success = compiler.parseAndAnalyze();
	reportCompilerDiagnostics(compiler);
	// Never lower partial solc semantic annotations.
	if (!success || logger.hasErrors())
	{
		logger.error("Compilation failed.");
		return 1;
	}
	if (!pathsAreUtf8(opts, input, compiler)) return 1;
	logger.debug("Parse and type-check successful!");
	logger.debug("Building AWST...");
	builder::AWSTBuilder builder;
	std::vector<std::shared_ptr<awst::RootNode>> roots;
	{
		// The lowering's warnings and errors print in source order, not the order it visits functions.
		DiagnosticsInSourceOrder sourceOrder;
		roots = builder.build(compiler, input.mainUnit(), input.sourceUnits(),
			opts.ensureBudget, input.aliases(), std::move(settings->target));
	}
	if (logger.hasErrors())
	{
		logger.error("AWST generation failed.");
		return 1;
	}
	if (roots.empty())
	{
		logger.error("nothing to build: the sources declare no deployable contract (an interface, an abstract contract "
			"or a library with internal functions only is not built on its own)");
		return 1;
	}
	logger.debug("Generated " + std::to_string(roots.size()) + " AWST root node(s)");
	auto serialized = awst::AWSTSerializer{}.serialize(roots).dump() + '\n';
	// --child-programs-via-box: the children created from a box, which the manifest lists for the deployer.
	std::set<std::string> const children = opts.target.childProgramsViaBox
		? builder.artifacts().childContracts : std::set<std::string>{};
	// EVM profile: the lifecycle routes' signatures, selectors and required completions, for deploy tooling.
	driver::LifecycleRoutes lifecycle;
	for (auto const& [contract, routes]: builder.artifacts().lifecycleRoutes)
		for (auto const& [name, route]: routes)
			lifecycle[contract][name] = {route.signature,
				solidity::util::toHex(route.selector, solidity::util::HexPrefix::Add),
				route.update ? "UpdateApplication" : "NoOp"};
	// --output-evm-abi: solc's JSON ABI of each contract whose program routes Solidity's ABI, as `solc --abi
	// --pretty-json` prints it.
	std::map<std::string, std::string> evmAbi;
	if (opts.outputEvmAbi)
		for (auto const& [name, contract]: builder.artifacts().evmAbiContracts)
			evmAbi[name] = solidity::util::jsonPrettyPrint(solidity::frontend::ABI::generate(*contract)) + '\n';
	if (!artifacts.writeFrontend(serialized, roots, children, builder.artifacts().linkedLibraries, std::move(lifecycle),
		evmAbi))
	{
		logger.error("Cannot publish frontend artifacts: " + artifacts.error());
		return 1;
	}
	if (opts.dumpAwst) std::cout << serialized;
	if (!opts.noPuya)
	{
		logger.debug("Invoking puya backend...");
		driver::PuyaRunner runner(opts.puyaPath);
		BackendSignals signals;
		// The backend's progress lines show at puya-sol's debug level; its warnings and errors always.
		// The EVM profile's approval program routes calls itself: the ARC-4 router Puya builds for the bare create
		// that publishes ARC-56 (appendDummyArc4Method) is meant to go unused, and Puya's warning about it says nothing.
		std::vector<std::string> dropped;
		if (opts.contractAbi == "evm")
			dropped.push_back("has routable methods but does not have a router");
		int exitCode = runner.run(artifacts.awstPath().string(),
			artifacts.optionsPath().string(), opts.logLevel == "info" ? "warning" : opts.logLevel,
			&signals.pending, dropped).exitCode();
		if (exitCode >= 128) return exitCode;
		// Puya's exit code for an internal error (ErrorExitCode.internal); its errors in the program exit with 1.
		int constexpr backendInternalError = 2;
		if (exitCode == backendInternalError)
			logger.info("the backend stopped on an internal error: a fault of the compiler, not of the contract"
				+ std::string(opts.optimizationLevel > 0
					? "; a lower --optimization-level runs fewer of the backend's passes and can avoid it" : ""));
		if (exitCode != 0) return backendFailed;
		if (int const status = finishBackend(artifacts, children)) return status;
	}
	else logger.info("Frontend only (--no-puya): " + artifacts.awstPath().string() + " written.");
	if (logger.warningCount())
		logger.info("Completed with " + std::to_string(logger.warningCount()) + " warning(s)");
	return 0;
}

/// The errors are reported; the constructs after the one that could not be built were not lowered.
void stoppedAfterReportedError()
{
	Logger::instance().info("compilation stopped at the first construct the reported error(s) left unbuilt");
}
} // namespace

int main(int argc, char* argv[])
{
	try
	{
		auto options = puyasol::driver::parseArgs(argc, argv);
		puyasol::driver::configureLogger(options);
		return options.finishBackend ? finishOutputDirectory(options) : compile(options, argv[0]);
	}
	catch (puyasol::ReportedError const&)
	{
		stoppedAfterReportedError();
	}
	catch (puyasol::builder::SizeError const& error)
	{
		auto const& site = puyasol::LoweringSite::failed();
		puyasol::Logger::instance().error(error.what(), site ? *site : puyasol::awst::SourceLocation{});
	}
	catch (boost::filesystem::filesystem_error const& error)
	{
		puyasol::Logger::instance().error(std::string("Filesystem error: ") + error.what());
	}
	catch (std::exception const& error)
	{
		// After a reported error the lowering goes on from placeholders, to report what else it finds: a check of
		// its own that fails there follows from that error and is not the compiler's.
		if (puyasol::Logger::instance().hasErrors())
			stoppedAfterReportedError();
		else
		{
			// The source the lowering was at, for an error that has no location of its own.
			auto const& site = puyasol::LoweringSite::failed();
			puyasol::Logger::instance().error(std::string("Internal compiler error: ") + error.what(),
				site ? *site : puyasol::awst::SourceLocation{});
		}
	}
	catch (...)
	{
		if (puyasol::Logger::instance().hasErrors())
			stoppedAfterReportedError();
		else
			puyasol::Logger::instance().error("Internal compiler error: unknown exception");
	}
	return 1;
}
