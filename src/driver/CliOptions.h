/// @file CliOptions.h
/// puya-sol CLI surface: the Options struct, --help text, argv parsing, and
/// Logger configuration, kept out of main.cpp so the driver stays a readable
/// pipeline.
#pragma once

#include "builder/types/TargetProfile.h"

#include <cstdint>
#include <map>
#include <set>
#include <string>
#include <vector>

namespace puyasol::driver
{

struct Options
{
	std::vector<std::string> sourceFiles;
	std::vector<std::string> importPaths;
	std::vector<std::string> remappings;
	std::string outputDir = "out";
	std::string puyaPath;
	std::string logLevel = "info";
	bool dumpAwst = false;
	bool noPuya = false;
	bool finishBackend = false; ///< --finish-backend: only the step after the backend, on --output-dir
	std::map<std::string, uint64_t> ensureBudget; // func_name → budget
	int optimizationLevel = 2;
	bool outputIr = false;
	bool outputEvmAbi = false; ///< --output-evm-abi: <Contract>.abi.json, solc's JSON ABI (EVM profile)
	bool outputLogs = true;
	std::string contractAbi = "arc4";
	std::string events; ///< --events arc28|evm; empty = arc28
	std::string evmVersion;     // empty = solc's default (osaka)
	// --xchain-template <hex>: compiled xchain LogicSig template bytecode
	// containing a 20-byte owner placeholder (--xchain-placeholder, default
	// 20x 0xee), in place of the default (driver/XchainTemplate.h). The EVM
	// profile's account model: native value transfers to 160-bit identities
	// route to the owner's derived LogicSig account sha512_256("Program" ||
	// template-with-owner-spliced), and a VERIFIED owner claim in the note is
	// msg.sender. The template must be PINNED — the derived address is the
	// exact program hash.
	std::vector<uint8_t> xchainTemplate;
	std::vector<uint8_t> xchainPlaceholder = std::vector<uint8_t>(20, 0xee);
	/// Flags that map one for one onto the target profile (--codegen legacy
	/// clears viaIRSequencing). resolveCompilerSettings fills the rest.
	builder::TargetProfile target{.viaIRSequencing = true, .scratchLayout = builder::ScratchLayout()};
};

void printUsage(char const* _progName);

Options parseArgs(int _argc, char* _argv[]);

/// Configure log filtering only. Artifact publication owns output/log files.
void configureLogger(Options const& _opts);

} // namespace puyasol::driver
