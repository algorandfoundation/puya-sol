#pragma once

/// @file CompilerIdentity.h
/// What this compiler is: its version, the solc it is built on, and the commit it was built from. The commit comes
/// from the build manifest beside the binary, not from the binary itself, so a commit that changes no source leaves
/// the binary (and every cache keyed on it) as it was.

#include <filesystem>
#include <optional>
#include <string>

namespace puyasol::driver
{

/// The directory of the running executable (/proc/self/exe; _NSGetExecutablePath on macOS).
std::optional<std::filesystem::path> executableDirectory();

struct CompilerIdentity
{
	/// The project version (CMake's).
	std::string version;
	/// solc's version string, with its commit.
	std::string solc;
	/// The repository commit of the build and whether its tree was "clean" or "dirty": empty without a build
	/// manifest beside the binary or in the installed share directory.
	std::string commit;
	std::string treeState;
};

CompilerIdentity compilerIdentity();

/// What `--version` prints.
std::string versionText();

}
