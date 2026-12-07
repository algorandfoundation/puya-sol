#include "driver/CliOptions.h"

#include "driver/CompilerIdentity.h"
#include "driver/HexBytes.h"
#include "Logger.h"
#include "builder/avm/EvmFeaturePolicy.h"
#include "builder/types/ScratchLayout.h"

#include <libsolidity/interface/ImportRemapper.h>

#include <algorithm>
#include <array>
#include <iomanip>
#include <set>
#include <string_view>
#include <vector>
#include <cstdlib>
#include <iostream>
#include <string_view>

namespace puyasol::driver
{

namespace
{
/// Checked numeric option parse: whole-string, non-negative decimal.
/// Malformed input (including trailing garbage like "12abc") is a fatal usage
/// error with the option named, never an uncaught std::invalid_argument.
unsigned long long parseNumber(std::string const& _opt, std::string const& _val)
{
	if (_val.empty()
		|| _val.find_first_not_of("0123456789") != std::string::npos)
	{
		std::cerr << "Error: " << _opt << " expects a non-negative integer, got '"
			<< _val << "'" << std::endl;
		std::exit(2);
	}
	try
	{
		return std::stoull(_val);
	}
	catch (std::exception const&)
	{
		std::cerr << "Error: " << _opt << " value out of range: '" << _val
			<< "'" << std::endl;
		std::exit(2);
	}
}

int parseBoundedInt(
	std::string const& _opt,
	std::string const& _val,
	unsigned long long _min,
	unsigned long long _max)
{
	auto const value = parseNumber(_opt, _val);
	if (value < _min || value > _max)
	{
		std::cerr << "Error: " << _opt << " expects a value in [" << _min
			<< ", " << _max << "], got '" << _val << "'" << std::endl;
		std::exit(2);
	}
	return static_cast<int>(value);
}

std::string parseUint256Decimal(
	std::string const& _opt, std::string const& _value)
{
	if (_value.empty()
		|| _value.find_first_not_of("0123456789") != std::string::npos)
	{
		std::cerr << "Error: " << _opt << " expects a decimal uint256, got '"
			<< _value << "'" << std::endl;
		std::exit(2);
	}
	auto first = _value.find_first_not_of('0');
	std::string normalized = first == std::string::npos ? "0" : _value.substr(first);
	static constexpr std::string_view maxU256 =
		"115792089237316195423570985008687907853269984665640564039457584007913129639935";
	if (normalized.size() > maxU256.size()
		|| (normalized.size() == maxU256.size() && normalized > maxU256))
	{
		std::cerr << "Error: " << _opt << " value exceeds uint256: '"
			<< _value << "'" << std::endl;
		std::exit(2);
	}
	return normalized;
}

/// Validate a hex BLOB argument at parse time with the strict decoder.
/// _expectedBytes 0 = any nonzero even length. Returns the decoded
/// bytes for profile validation.
std::vector<uint8_t> parseHexBlob(
	std::string const& _opt, std::string value, size_t _expectedBytes)
{
	auto bytes = hexToBytes(value, _expectedBytes);
	if (!bytes)
	{
		std::cerr << "Error: " << _opt << " expects "
			<< (_expectedBytes ? std::to_string(_expectedBytes) + " bytes as "
					+ std::to_string(_expectedBytes * 2) + " hex digits"
				: std::string("an even-length run of hex digits"))
			<< " (optional 0x prefix), got '" << value << "'" << std::endl;
		std::exit(2);
	}
	return std::move(*bytes);
}

/// One CLI flag: its spelling, argument, help, and the handler that applies it
/// (`_value` is empty for bare flags). Handlers exit with status 2 on a
/// malformed value.
struct FlagSpec
{
	char const* name;
	char const* valueName;
	std::string help;
	void (*apply)(Options& _opts, std::string const& _value);
};

/// Index of `_value` among `_choices`; anything else is a usage error that
/// lists them ("a or b", "a, b, or c").
size_t choose(std::string const& _opt, std::string const& _value, std::vector<std::string_view> const& _choices)
{
	auto it = std::find(_choices.begin(), _choices.end(), _value);
	if (it != _choices.end())
		return static_cast<size_t>(it - _choices.begin());
	std::cerr << "Error: " << _opt << " expects ";
	for (size_t i = 0; i < _choices.size(); ++i)
		std::cerr << (i == 0 ? "" : _choices.size() == 2 ? " or " : i + 1 < _choices.size() ? ", " : ", or ") << _choices[i];
	std::cerr << "; got '" << _value << "'" << std::endl;
	std::exit(2);
}

std::vector<std::string_view> const kLogLevels(std::begin(Logger::levelNames), std::end(Logger::levelNames));

void applyEnsureBudget(Options& _opts, std::string const& _spec)
{
	// Format: name:budget or name(types):budget
	auto colon = _spec.rfind(':');
	if (colon == std::string::npos || colon == 0)
	{
		std::cerr << "Error: --ensure-budget expects <function>:<budget>, got '"
			<< _spec << "'" << std::endl;
		std::exit(2);
	}
	auto const key = _spec.substr(0, colon);
	auto const budget = parseNumber("--ensure-budget", _spec.substr(colon + 1));
	auto const [entry, added] = _opts.ensureBudget.emplace(key, budget);
	if (!added && entry->second != budget)
	{
		std::cerr << "Error: --ensure-budget '" << key << "' is given twice, with " << entry->second << " and "
			<< budget << std::endl;
		std::exit(2);
	}
}

void applyAllowDivergence(Options& _opts, std::string const& _value)
{
	std::string name = _value;
	if (!builder::EvmFeaturePolicy::isAllowName(name))
	{
		std::cerr << "Error: --allow-divergence does not recognize '"
			<< name << "'. Valid names: "
			<< builder::EvmFeaturePolicy::allowedNames() << std::endl;
		std::exit(2);
	}
	_opts.target.allowedEvmDivergences.insert(std::move(name));
}

void applyRemapping(Options& _opts, std::string const& _value)
{
	if (!solidity::frontend::ImportRemapper::parseRemapping(_value))
	{
		std::cerr << "Error: --remapping expects [context:]prefix=target, got '" << _value << "'" << std::endl;
		std::exit(2);
	}
	_opts.remappings.push_back(_value);
}

FlagSpec const kFlags[] = {
	{"--source", "<file>",
		"Solidity source file (required, repeatable for multi-file)",
		[](Options& o, std::string const& v) { o.sourceFiles.push_back(v); }},
	{"--import-path", "<path>",
		"Import path for resolving imports (repeatable)",
		[](Options& o, std::string const& v) { o.importPaths.push_back(v); }},
	{"--remapping", "<map>",
		"Import remapping: prefix=target (repeatable)",
		applyRemapping},
	{"--output-dir", "<dir>",
		"Output directory (default: out)",
		[](Options& o, std::string const& v) { o.outputDir = v; }},
	{"--puya-path", "<path>",
		"Path to puya executable (required unless --no-puya)",
		[](Options& o, std::string const& v) { o.puyaPath = v; }},
	{"--log-level", "<level>",
		"Log level: debug, info, warning, error (default: info)",
		[](Options& o, std::string const& v) { choose("--log-level", v, kLogLevels); o.logLevel = v; }},
	{"--dump-awst", "",
		"Dump AWST JSON to stdout",
		[](Options& o, std::string const&) { o.dumpAwst = true; }},
	{"--no-puya", "",
		"Skip puya invocation (only generate JSON)",
		[](Options& o, std::string const&) { o.noPuya = true; }},
	{"--ensure-budget", "<f:N>",
		"Inject ensure_budget(N) into function f (repeatable). A bare name matches\n"
			"every overload and internal copy; a signature such as\n"
			"f(uint256) selects one overload; fallback and receive name those\n"
			"two functions. Unmatched names are errors.",
		applyEnsureBudget},
	{"--optimization-level", "<N>",
		"Puya optimization level: 0, 1, 2 (default: 2)",
		[](Options& o, std::string const& v) {
			o.optimizationLevel = parseBoundedInt("--optimization-level", v, 0, 2); }},
	{"--evm-memory-slots", "<N>",
		"Scratch slots for EVM memory, the top N slots (default 5 = 20KB,\n"
			"max " + std::to_string(builder::ScratchLayout::maxMemorySlots)
			+ ")",
		[](Options& o, std::string const& v) {
			o.target.scratchLayout = builder::ScratchLayout(parseBoundedInt(
				"--evm-memory-slots", v, 1, builder::ScratchLayout::maxMemorySlots)); }},
	{"--storage-hash", "<hash>",
		"Slot derivation hash: keccak (default, solc's slot numbers) or sha256\n"
			"(about 95 opcodes cheaper per mapping key or array\n"
			"base; slot numbers no longer match solc). Refused for\n"
			"programs whose assembly computes storage slots.",
		[](Options& o, std::string const& v) {
			o.target.storageHashSha256 = choose("--storage-hash", v, {"keccak", "sha256"}) == 1; }},
	{"--no-memory-promotion", "",
		"Keep every memory object in scratch memory (solc's word geometry).",
		[](Options& o, std::string const&) { o.target.memoryPromotion = false; }},
	{"--output-ir", "",
		"Output all intermediate representations (SSA IR, MIR, TEAL)",
		[](Options& o, std::string const&) { o.outputIr = true; }},
	{"--output-evm-abi", "",
		"Write <Contract>.abi.json, solc's JSON ABI of each contract\n"
			"(--contract-abi evm)",
		[](Options& o, std::string const&) { o.outputEvmAbi = true; }},
	{"--no-output-logs", "",
		"Disable writing compilation logs to output directory",
		[](Options& o, std::string const&) { o.outputLogs = false; }},
	{"--codegen", "<pipeline>",
		"Solidity codegen semantics to follow: via-ir (default) or legacy.\n"
			"Evaluation order, constructor/initializer order and\n"
			"modifier lowering follow the chosen solc pipeline;\n"
			"pass the one the source was compiled with.",
		[](Options& o, std::string const& v) {
			o.target.viaIRSequencing = choose("--codegen", v, {"via-ir", "legacy"}) == 0; }},
	{"--revert-strings", "<mode>",
		"Revert reasons, as solc's option: default or strip (string reasons\n"
			"revert with no data; custom errors keep their\n"
			"payload).",
		[](Options& o, std::string const& v) {
			o.target.stripRevertStrings = choose("--revert-strings", v, {"default", "strip"}) == 1; }},
	{"--evm-selectors", "",
		"Expose keccak-based Solidity function/event selectors,\n"
			"interface IDs, msg.sig, and selector-bearing ABI values.\n"
			"ARC-4 selectors remain the route in the ARC-4 profile. E.selector\n"
			"follows this option; what `emit` logs follows --events.",
		[](Options& o, std::string const&) { o.target.evmSelectors = true; }},
	{"--evm-calldata-routes", "",
		"ARC-4 profile: also accept EVM calldata ([keccak selector, ABI body]) on\n"
			"every method, answering in EVM ABI, for callers using\n"
			".call(abi.encode*(...)). Off by default (~50-100 B/method).",
		[](Options& o, std::string const&) { o.target.evmCalldataRoutes = true; }},
	{"--contract-abi", "<mode>",
		"Contract entry/return wire ABI: arc4 (default) or evm.\n"
			"EVM mode takes selector in ApplicationArgs[0] and one\n"
			"canonical ABI body blob in ApplicationArgs[1].",
		[](Options& o, std::string const& v) { choose("--contract-abi", v, {"arc4", "evm"}); o.contractAbi = v; }},
	{"--events", "<mode>",
		"What `emit` logs: arc28 (an ARC-28 event, described in ARC-56) or evm\n"
			"(solc's topics and ABI data, as Yul log0-4).\n"
			"Default: arc28 (evm costs a 32-byte topic per event). E.selector\n"
			"follows --evm-selectors, not this option: each is chosen on its own.",
		[](Options& o, std::string const& v) { o.events = v; }},
	{"--evm-version", "<name>",
		"EVM version for the Solidity parser: solc's names,\n"
			"homestead..osaka (solc's later, experimental ones are\n"
			"refused). Default: osaka, solc's default.",
		[](Options& o, std::string const& v) { o.evmVersion = v; }},
	{"--evm-chain-id", "<N>",
		"Compile-time uint256 returned by block.chainid. Without\n"
			"it, GenesisHash is used as an AVM network identity.",
		[](Options& o, std::string const& v) {
			o.target.evmChainId = parseUint256Decimal("--evm-chain-id", v); }},
	{"--evm-block-gas-limit", "<N>",
		"Compile-time uint256 returned by block.gaslimit.\n"
			"Without it, the group's app-call budget (GroupSize x 700).",
		[](Options& o, std::string const& v) {
			o.target.evmBlockGasLimit = parseUint256Decimal("--evm-block-gas-limit", v); }},
	{"--evm-coinbase", "<addr>",
		"Compile-time 20-byte hex block.coinbase value. Without it,\n"
			"block.coinbase needs --allow-divergence block-coinbase\n"
			"(the zero address).",
		[](Options& o, std::string const& v) {
			o.target.evmCoinbase = parseHexBlob("--evm-coinbase", v, 20); }},
	{"--allow-divergence", "<name>",
		"Explicitly acknowledge one non-EVM lowering. Repeatable.\n"
			"Valid names: "
			+ builder::EvmFeaturePolicy::allowedNames(), applyAllowDivergence},
	{"--xchain-template", "<hex>",
		"xchain LogicSig template bytecode (20-byte owner\n"
			"placeholder inside; see --xchain-placeholder) for the\n"
			"EVM profile's account model. Default: AlgoXEvmLsig of\n"
			"algorandfoundation/xchain-accounts (ce3e1f4).",
		[](Options& o, std::string const& v) {
			o.xchainTemplate = parseHexBlob("--xchain-template", v, 0); }},
	{"--xchain-placeholder", "<hex>",
		"The 20-byte owner placeholder inside the\n"
			"template (default ee x20).",
		[](Options& o, std::string const& v) {
			o.xchainPlaceholder = parseHexBlob("--xchain-placeholder", v, 20); }},
	{"--child-programs-via-box", "",
		"`new C()` child approval programs load from a\n"
			"deployer-provisioned __cp_<Child> box instead of\n"
			"embedded template constants (16KB-cap relief).",
		[](Options& o, std::string const&) { o.target.childProgramsViaBox = true; }},
	{"--delegatable", "",
		"Every contract can be the target of a delegatecall: it\n"
			"publishes its runtime program (__cp_$delegate box),\n"
			"and a caller runs a transient copy of it against the\n"
			"caller's own storage, escrow and msg context.",
		[](Options& o, std::string const&) { o.target.delegatable = true; }},
	{"--delegate-calls", "",
		"Every contract can make delegatecalls (`delegatecall`,\n"
			"Yul delegatecall, --link-library calls): it creates\n"
			"the copies of the targets, which work on its boxes.\n"
			"Without it a delegatecall is an error.",
		[](Options& o, std::string const&) { o.target.delegateCalls = true; }},
	{"--self-calls", "",
		"A contract that calls itself (this.f(),\n"
			"address(this).call) is built as --delegatable and\n"
			"--delegate-calls build it, that contract alone: each\n"
			"such call runs in a transient copy of its program.\n"
			"Without it (or both) a call to itself is an error.",
		[](Options& o, std::string const&) { o.target.selfCalls = true; }},
	{"--delegatable-children", "",
		"With --delegatable: every contract created with `new`\n"
			"gets its own creator and publishes its program, so\n"
			"it can be a delegatecall target (default: only\n"
			"children whose code delegates).",
		[](Options& o, std::string const&) { o.target.delegatableChildren = true; }},
	{"--link-library", "<name>",
		"With --delegatable and --delegate-calls: calls to library\n"
			"<name>'s public/external functions DELEGATECALL its\n"
			"deployed app (TMPL_LIB_<name>) instead of inlining.\n"
			"Repeatable.",
		[](Options& o, std::string const& v) { o.target.linkedLibraryCalls.insert(v); }},
	{"--delegate-routes", "",
		"With --delegatable: delegate copies take the program\n"
			"box their target names for the calldata selector\n"
			"(\"__cp_r\" ++ selector), else __cp_$delegate.",
		[](Options& o, std::string const&) { o.target.delegateRoutes = true; }},
	{"--reuse-delegate-copies", "",
		"With --delegate-calls: a delegatecall reuses the copy an earlier call\n"
			"to the same target program created for the storage\n"
			"app (kept, its id in a storage-app box) instead of\n"
			"creating and deleting one per call.",
		[](Options& o, std::string const&) { o.target.reuseDelegateCopies = true; }},
	{"--reentrant-calls", "",
		"EXPERIMENTAL (unfinished). Re-entrant calls (A calls B, B\n"
			"calls A back) run in per-depth frame apps (A built with\n"
			"--delegatable); a frame's storage writes are\n"
			"copy-on-write overlays in its own boxes, merged into\n"
			"the caller frame on return.",
		[](Options& o, std::string const&) { o.target.reentrantCalls = true; }},
	{"--creation-runtime-separation", "",
		"A contract whose constructor is deferred to __postInit\n"
			"is built as two programs: <C>, its creation\n"
			"program, answers creation and __postInit only, and\n"
			"__postInit must be an UpdateApplication call that\n"
			"installs <C>__runtime, its runtime program.",
		[](Options& o, std::string const&) { o.target.creationRuntimeSeparation = true; }},
	{"--finish-backend", "",
		"For tools that ran the backend themselves on the awst.json\n"
			"and options.json of a --no-puya run: check the backend's\n"
			"artifacts in --output-dir and publish the manifest, as a\n"
			"full run does after its backend. Compiles nothing.",
		[](Options& o, std::string const&) { o.finishBackend = true; }},
	{"--help", "", "Show this help message (also -h)", nullptr},
	{"--version", "", "Show the compiler's version, the solc it is built\non and the commit of its build", nullptr},
};

FlagSpec const* findFlag(std::string const& _arg)
{
	for (auto const& flag: kFlags)
		if (_arg == flag.name)
			return &flag;
	return nullptr;
}

/// Removed options whose behaviour another option now has: the option to use instead.
std::array<std::pair<std::string_view, std::string_view>, 1> const kReplacedFlags{{
	{"--reentry-overlays", "--reentrant-calls"},
}};
} // namespace

/// The sections of --help, as reference/cli.md has them.
std::vector<std::pair<char const*, std::vector<std::string_view>>> const kSections{
	{"Input and output", {"--source", "--import-path", "--remapping", "--output-dir", "--puya-path", "--no-puya",
		"--dump-awst", "--output-ir", "--output-evm-abi", "--no-output-logs", "--log-level", "--finish-backend", "--help", "--version"}},
	{"Solidity semantics", {"--codegen", "--revert-strings", "--evm-version"}},
	{"ABI and wire format", {"--contract-abi", "--events", "--evm-selectors", "--evm-calldata-routes"}},
	{"Memory and storage", {"--evm-memory-slots", "--no-memory-promotion", "--storage-hash"}},
	{"Backend and opcode budget", {"--optimization-level", "--ensure-budget"}},
	{"EVM environment values", {"--evm-chain-id", "--evm-block-gas-limit", "--evm-coinbase"}},
	{"Acknowledging divergences", {"--allow-divergence"}},
	{"Cross-chain accounts (EVM profile)", {"--xchain-template", "--xchain-placeholder"}},
	{"Contract creation and size", {"--child-programs-via-box", "--creation-runtime-separation"}},
	{"Delegate calls and libraries", {"--delegatable", "--delegate-calls", "--self-calls", "--delegatable-children",
		"--link-library", "--delegate-routes", "--reuse-delegate-copies"}},
	{"Experimental", {"--reentrant-calls"}},
};

void printUsage(char const* _progName)
{
	std::cout << "Usage: " << _progName << " --source <file> --puya-path <path> [options]\n";
	auto const print = [](FlagSpec const& flag) {
		std::string label = std::string("  ") + flag.name;
		if (*flag.valueName) label += std::string(" ") + flag.valueName;
		std::string help = flag.help;
		for (size_t at = 0; (at = help.find('\n', at)) != std::string::npos; at += 34)
			help.insert(at + 1, 33, ' ');
		std::cout << std::left << std::setw(32) << label << " " << help << '\n';
	};
	std::set<std::string_view> shown;
	for (auto const& [title, names]: kSections)
	{
		std::cout << '\n' << title << ":\n";
		for (auto const name: names)
			if (auto const* flag = findFlag(std::string(name))) { print(*flag); shown.insert(flag->name); }
	}
	// an option no section names still shows
	bool other = false;
	for (auto const& flag: kFlags)
		if (!shown.contains(flag.name))
		{
			if (!other) std::cout << "\nOther:\n";
			other = true;
			print(flag);
		}
}

Options parseArgs(int _argc, char* _argv[])
{
	Options opts;

	for (int i = 1; i < _argc; ++i)
	{
		std::string arg = _argv[i];

		if (arg == "--help" || arg == "-h")
		{
			printUsage(_argv[0]);
			std::exit(0);
		}
		if (arg == "--version")
		{
			std::cout << versionText();
			std::exit(0);
		}
		auto const* flag = findFlag(arg);
		if (!flag)
		{
			std::cerr << "Unknown option: " << arg;
			for (auto const& [removed, replacement]: kReplacedFlags)
				if (arg == removed) std::cerr << " (removed: use " << replacement << ")";
			std::cerr << ". Run " << _argv[0] << " --help for the options." << std::endl;
			std::exit(2);
		}
		if (*flag->valueName && (i + 1 >= _argc || findFlag(_argv[i + 1])))
		{
			std::cerr << "Error: " << arg << " requires " << flag->valueName << std::endl;
			std::exit(2);
		}
		flag->apply(opts, *flag->valueName ? std::string(_argv[++i]) : std::string());
	}

	return opts;
}

void configureLogger(Options const& _opts)
{
	auto it = std::find(kLogLevels.begin(), kLogLevels.end(), _opts.logLevel);
	puyasol::Logger::instance().setMinLevel(it == kLogLevels.end()
		? puyasol::LogLevel::Info : static_cast<puyasol::LogLevel>(it - kLogLevels.begin()));
}

} // namespace puyasol::driver
