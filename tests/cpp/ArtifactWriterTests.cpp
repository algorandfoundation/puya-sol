/// Regression coverage for transactional compiler artifacts.
#include "driver/ArtifactIO.h"
#include "driver/ArtifactPublisher.h"
#include "driver/OptionsWriter.h"

#include <boost/filesystem.hpp>
#include <libsolutil/picosha2.h>
#include <nlohmann/json.hpp>

#include <cstdint>
#include <fstream>
#include <iostream>
#include <map>
#include <set>
#include <string>
#include <vector>

namespace fs = boost::filesystem;
using njson = nlohmann::json;

namespace
{

bool require(bool _condition, std::string const& _message)
{
	if (_condition)
		return true;
	std::cerr << "FAIL: " << _message << '\n';
	return false;
}

void writeBytes(fs::path const& _path, std::vector<std::uint8_t> const& _bytes)
{
	std::ofstream out(_path.string(), std::ios::binary | std::ios::trunc);
	if (!_bytes.empty())
		out.write(reinterpret_cast<char const*>(_bytes.data()),
			static_cast<std::streamsize>(_bytes.size()));
}

void writeText(fs::path const& _path, std::string const& _text)
{
	std::ofstream out(_path.string(), std::ios::binary | std::ios::trunc);
	out << _text;
}

std::string readText(fs::path const& _path)
{
	std::ifstream in(_path.string(), std::ios::binary);
	return {std::istreambuf_iterator<char>(in), std::istreambuf_iterator<char>()};
}

bool noTemporaryArtifacts(fs::path const& _directory)
{
	for (fs::directory_iterator it(_directory), end; it != end; ++it)
		if (it->path().filename().string().find(".tmp-") != std::string::npos)
			return false;
	return true;
}

} // namespace

int main()
{
	bool ok = true;
	auto const tempDir = fs::temp_directory_path()
		/ fs::unique_path("puya-sol-artifacts-%%%%%%%%");
	boost::system::error_code ec;
	fs::create_directories(tempDir, ec);
	if (ec)
	{
		std::cerr << "failed to create test directory: " << ec.message() << '\n';
		return 1;
	}

	std::string error;
	puyasol::driver::Digest digest;
	ok &= require(puyasol::driver::removeFileIfPresent(
		tempDir / "never-existed.json", error),
		"invalidating a fresh output directory must accept absent files");
	auto const atomicPath = tempDir / "atomic.json";
	writeText(atomicPath, "{\"old\":true}\n");
	auto const replacement = std::string("{\"new\":true}\n");
	ok &= require(puyasol::driver::writeJsonAtomically(
		atomicPath, replacement, digest, error),
		"valid JSON must atomically replace an artifact: " + error);
	ok &= require(readText(atomicPath) == replacement,
		"atomic replacement must preserve exact bytes");
	ok &= require(digest.bytes == replacement.size()
		&& digest.sha256.size() == 64,
		"atomic writes must return a size and SHA-256 digest");

	auto const optionsPath = tempDir / "options.json";
	puyasol::driver::Digest optionsDigest;
	error.clear();
	ok &= require(puyasol::driver::writeOptions(
		optionsPath, {"a.C", "b.D"}, tempDir.string(), 2, true, {"L"},
		optionsDigest, error),
		"multi-target options must write successfully: " + error);
	auto options = njson::parse(readText(optionsPath));
	ok &= require(options["compilation_set"].size() == 2
		&& options["cli_template_definitions"].size() == 1 && options["validate_abi_args"] == true,
		"options schema must contain every target and linked-library template variable");
	auto const optionsBefore = readText(optionsPath);
	error.clear();
	ok &= require(!puyasol::driver::writeOptions(
		optionsPath, {}, tempDir.string(), 1, false, {}, optionsDigest, error),
		"an empty compilation set must be rejected");
	ok &= require(readText(optionsPath) == optionsBefore,
		"invalid options must not replace the last valid file");
	error.clear();
	ok &= require(!puyasol::driver::writeOptions(
		optionsPath, {"a.C", "a.C"}, tempDir.string(), 1, false, {}, optionsDigest, error),
		"duplicate compilation identities must not silently coalesce");
	ok &= require(readText(optionsPath) == optionsBefore,
		"duplicate identities must preserve the last valid options");

	auto const approvalPath = tempDir / "Child.approval.bin";
	auto const clearPath = tempDir / "Child.clear.bin";
	auto const schemaPath = tempDir / "Child.arc56.json";
	writeBytes(approvalPath, {1});
	writeBytes(clearPath, {2});
	writeText(schemaPath, "stale");
	error.clear();
	ok &= require(puyasol::driver::prepareChildDeployArtifacts(
		tempDir.string(), {"Child"}, error),
		"deployment preparation must succeed: " + error);
	ok &= require(!fs::exists(approvalPath) && !fs::exists(clearPath) && !fs::exists(schemaPath),
		"deployment preparation must remove every stale child output");

	std::vector<puyasol::driver::Record> records;
	error.clear();
	ok &= require(!puyasol::driver::recordChildPrograms(
		tempDir.string(), {"Child"}, records, error),
		"a missing child program must fail its record");

	writeBytes(approvalPath, std::vector<std::uint8_t>(16385, 0xaa));
	writeBytes(clearPath, {1});
	error.clear();
	ok &= require(!puyasol::driver::recordChildPrograms(
		tempDir.string(), {"Child"}, records, error),
		"an approval program larger than four pages must fail");

	std::vector<std::uint8_t> approval(3 * 4096 + 100);
	for (std::size_t i = 0; i < approval.size(); ++i)
		approval[i] = static_cast<std::uint8_t>(i);
	writeBytes(approvalPath, approval);
	error.clear();
	ok &= require(puyasol::driver::recordChildPrograms(
		tempDir.string(), {"Child"}, records, error),
		"a program over three pages must pass: " + error);
	ok &= require(records.size() == 1 && records.front().path == "Child.approval.bin"
		&& records.front().role == "child-approval-bytecode"
		&& records.front().digest.sha256 == picosha2::hash256_hex_string(approval.begin(), approval.end()),
		"each child's approval program must be recorded with its digest");

	auto contract = std::make_shared<puyasol::awst::Contract>();
	contract->id = "fixture.Target";
	contract->name = "Target";
	puyasol::driver::AwstRoots roots{contract};
	writeText(tempDir / "Target.sol", "must survive");
	for (auto const& name: {
		"Target.approval.bin", "Target.clear.bin", "Target.approval.teal",
		"Target.clear.teal", "Target.arc56.json", "Target.000.ssa.ir"})
		writeText(tempDir / name, "stale");
	auto colliding = std::make_shared<puyasol::awst::Contract>(*contract);
	colliding->id = "other.Target";
	error.clear();
	ok &= require(!puyasol::driver::BackendTargets::collect({contract, colliding}, false, error),
		"distinct identities must not share an artifact stem");
	ok &= require(readText(tempDir / "Target.approval.bin") == "stale",
		"collision validation must precede backend artifact deletion");
	// `<stem>.approval.teal` must fit a 255-byte file name, and with --output-ir `<stem>.approval.NNNN.ssa.array.opt.ir`.
	auto named = [](std::size_t _length, bool _logicSig) {
		return puyasol::driver::BackendTargets::Target{"C" + std::string(_length - 1, 'a'), "fixture.C", _logicSig};
	};
	error.clear();
	ok &= require(puyasol::driver::BackendTargets::collect({named(241, false)}, false, error).has_value()
		&& !puyasol::driver::BackendTargets::collect({named(242, false)}, false, error)
		&& error.find("is too long for its output files") != std::string::npos
		&& puyasol::driver::BackendTargets::collect({named(224, false)}, true, error).has_value()
		&& !puyasol::driver::BackendTargets::collect({named(225, false)}, true, error)
		&& puyasol::driver::BackendTargets::collect({named(250, true)}, false, error).has_value()
		&& !puyasol::driver::BackendTargets::collect({named(251, true)}, false, error),
		"a program name must leave room for the longest file the backend writes");
	error.clear();
	auto targets = puyasol::driver::BackendTargets::collect(roots, false, error);
	if (!require(targets.has_value(), "valid target inventory: " + error)) return 1;
	ok &= require(targets->ids() == std::vector<std::string>{contract->id}
		&& targets->requiredFiles().size() == 5 && !targets->owns("Target.sol"),
		"one inventory must supply identity, required files and ownership");
	ok &= require(puyasol::driver::prepareBackendTargetArtifacts(
		tempDir.string(), *targets, error),
		"backend target preparation must succeed: " + error);
	ok &= require(readText(tempDir / "Target.sol") == "must survive",
		"backend preparation must not remove a same-stem source file");
	ok &= require(!fs::exists(tempDir / "Target.approval.bin")
		&& !fs::exists(tempDir / "Target.000.ssa.ir"),
		"backend preparation must remove primary and diagnostic stale outputs");
	writeBytes(tempDir / "Target.approval.bin", {1});
	writeBytes(tempDir / "Target.clear.bin", {2});
	writeText(tempDir / "Target.approval.teal", "#pragma version 13\n");
	writeText(tempDir / "Target.clear.teal", "#pragma version 13\n");
	std::vector<puyasol::driver::Record> backendRecords;
	error.clear();
	ok &= require(!puyasol::driver::collectBackendTargetArtifacts(
		tempDir.string(), *targets, backendRecords, error),
		"missing requested ARC56 must fail backend completion");
	writeText(tempDir / "Target.arc56.json", "{}\n");
	writeText(tempDir / "Target.000.ssa.ir", "block:\n");
	backendRecords.clear();
	error.clear();
	ok &= require(puyasol::driver::collectBackendTargetArtifacts(
		tempDir.string(), *targets, backendRecords, error),
		"fresh backend outputs must validate: " + error);
	ok &= require(backendRecords.size() == 6,
		"every fresh backend output for the current target must be hashed");
	writeText(tempDir / "Target.arc56.json", "not-json");
	backendRecords.clear();
	error.clear();
	ok &= require(!puyasol::driver::collectBackendTargetArtifacts(
		tempDir.string(), *targets, backendRecords, error),
		"invalid backend JSON must fail artifact validation");

	auto const manifestPath = tempDir / "artifact-manifest.json";
	error.clear();
	ok &= require(puyasol::driver::writeManifest(
		manifestPath, "backend-complete", records, {}, {"Child"}, error),
		"artifact manifest must write successfully: " + error);
	auto manifest = njson::parse(readText(manifestPath));
	ok &= require(manifest["schema"] == "puya-sol/artifact-manifest/v1"
		&& manifest["phase"] == "backend-complete"
		&& manifest["files"].size() == records.size(),
		"artifact manifest must identify its schema, phase, and every record");
	ok &= require(manifest["childPrograms"] == njson::array({"Child"}),
		"artifact manifest must list the contracts created from a box");

	error.clear();
	puyasol::driver::LifecycleRoutes const lifecycle{{"Target", {
		{"__postInit", {"__postInit(uint256)", "0x01020304", "UpdateApplication"}},
		{"__skipPostInit", {"__skipPostInit()", "0x05060708"}}}}};
	ok &= require(puyasol::driver::writeManifest(manifestPath, "backend-complete", records, lifecycle, {}, error),
		"artifact manifest must write its lifecycle routes: " + error);
	auto const routes = njson::parse(readText(manifestPath))["lifecycle"]["Target"];
	ok &= require(routes["__postInit"]["signature"] == "__postInit(uint256)"
		&& routes["__postInit"]["selector"] == "0x01020304"
		&& routes["__postInit"]["completion"] == "UpdateApplication"
		&& routes["__skipPostInit"]["completion"] == "NoOp",
		"each lifecycle route must carry its signature, selector and the completion its call needs");
	error.clear();
	ok &= require(puyasol::driver::writeManifest(manifestPath, "backend-complete", records, {}, {}, error),
		"artifact manifest must write successfully: " + error);

	auto duplicate = records;
	duplicate.push_back(records.front());
	error.clear();
	ok &= require(!puyasol::driver::writeManifest(
		manifestPath, "backend-complete", duplicate, {}, {}, error),
		"duplicate manifest paths must be rejected");
	ok &= require(njson::parse(readText(manifestPath))["files"].size() == records.size(),
		"a rejected manifest must preserve the prior valid manifest");
	ok &= require(noTemporaryArtifacts(tempDir),
		"atomic writers must clean every temporary artifact");

	auto logicSig = std::make_shared<puyasol::awst::LogicSignature>();
	logicSig->id = "fixture.Signature";
	logicSig->shortName = "Signature";
	auto mixedTargets = puyasol::driver::BackendTargets::collect({contract, logicSig}, false, error);
	ok &= require(mixedTargets && mixedTargets->ids().size() == 2
		&& mixedTargets->requiredFiles().contains("Signature.bin")
		&& mixedTargets->requiredFiles().contains("Signature.teal")
		&& !mixedTargets->requiredFiles().contains("Signature.clear.bin"),
		"inventory must distinguish contract and LogicSig primary outputs");

	for (bool frontendOnly: {false, true})
	{
		puyasol::driver::Options options;
		options.noPuya = frontendOnly;
		options.outputLogs = false;
		options.outputDir = (tempDir / (frontendOnly ? "frontend-only" : "backend-complete")).string();
		puyasol::driver::ArtifactPublisher publisher(options);
		if (!require(publisher.begin() && publisher.writeFrontend("[]\n", roots, {}),
			"publish frontend: " + publisher.error())) return 1;
		auto directory = fs::path(options.outputDir);
		auto phase = [&] { return njson::parse(readText(directory / "artifact-manifest.json"))["phase"]; };
		ok &= require(phase() == (frontendOnly ? "frontend-only" : "frontend-ready"),
			"frontend phase must distinguish deferred backend work");
		if (!frontendOnly)
		{
			for (auto const& name: {"Target.approval.bin", "Target.clear.bin", "Target.approval.teal", "Target.clear.teal"})
				writeText(directory / name, "fresh");
			writeText(directory / "Target.arc56.json", "{}");
			ok &= require(publisher.finishBackend({}) && phase() == "backend-complete",
				"only validated backend outputs may commit completion: " + publisher.error());
		}
	}

	// A valid child bundle must be invalidated if another target's required
	// outputs are missing after the backend returns success.
	puyasol::driver::Options lateFailure;
	lateFailure.outputLogs = false;
	lateFailure.outputDir = (tempDir / "late-failure").string();
	puyasol::driver::ArtifactPublisher publisher(lateFailure);
	if (!require(publisher.begin() && publisher.writeFrontend("[]\n", roots, {"Child"}),
		"prepare late-failure fixture: " + publisher.error())) return 1;
	auto lateDirectory = fs::path(lateFailure.outputDir);
	writeBytes(lateDirectory / "Child.approval.bin", {1});
	writeBytes(lateDirectory / "Child.clear.bin", {2});
	writeText(lateDirectory / "Child.arc56.json",
		R"({"state":{"schema":{"global":{"ints":1,"bytes":0},"local":{"ints":0,"bytes":0}}}})");
	ok &= require(!publisher.finishBackend({"Child"})
		&& njson::parse(readText(lateDirectory / "artifact-manifest.json"))["phase"] == "frontend-ready",
		"failed backend validation must remove the child bundle and retain only frontend-ready status");

	fs::remove_all(tempDir, ec);
	std::cout << (ok ? "Artifact writers: all cases pass\n"
		: "Artifact writers: FAILURES\n");
	return ok ? 0 : 1;
}
