#include "driver/CompilerIdentity.h"

#include <libsolidity/interface/Version.h>

#include <unistd.h>
#ifdef __APPLE__
#include <mach-o/dyld.h>
#endif

#include <cstring>
#include <fstream>

namespace fs = std::filesystem;

namespace puyasol::driver
{

std::optional<fs::path> executableDirectory()
{
	char path[4096];
#ifdef __APPLE__
	uint32_t size = sizeof(path);
	ssize_t length = _NSGetExecutablePath(path, &size) == 0 ? static_cast<ssize_t>(std::strlen(path)) : -1;
#else
	ssize_t length = ::readlink("/proc/self/exe", path, sizeof(path) - 1);
#endif
	if (length <= 0)
		return std::nullopt;
	path[length] = '\0';
	std::error_code error;
	auto resolved = fs::canonical(fs::path(path), error);
	if (error)
		return std::nullopt;
	return resolved.parent_path();
}

CompilerIdentity compilerIdentity()
{
	CompilerIdentity identity{PUYA_SOL_VERSION, solidity::frontend::VersionString, {}, {}};
	auto const directory = executableDirectory();
	if (!directory)
		return identity;
	// CMake writes the manifest beside a build-tree binary and installs it under share/ (as the bundled library).
	for (auto const& base: {*directory, directory->parent_path() / "share" / "puya-sol"})
	{
		std::ifstream manifest(base / "puya-sol-build-manifest.txt");
		for (std::string line; std::getline(manifest, line);)
			if (line.rfind("root_commit=", 0) == 0)
				identity.commit = line.substr(12);
			else if (line.rfind("root_tree_state=", 0) == 0)
				identity.treeState = line.substr(16);
		if (!identity.commit.empty())
			break;
	}
	return identity;
}

std::string versionText()
{
	auto const identity = compilerIdentity();
	std::string text = "puya-sol " + identity.version + "\nsolc: " + identity.solc + "\n";
	if (!identity.commit.empty())
		text += "commit: " + identity.commit + (identity.treeState == "dirty" ? " (with uncommitted changes)" : "") + "\n";
	return text;
}

}
