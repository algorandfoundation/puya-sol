/// @file ArtifactIO.h
/// Verified, atomic persistence for compiler artifacts.
#pragma once

#include <boost/filesystem/path.hpp>

#include <cstdint>
#include <limits>
#include <map>
#include <set>
#include <string>
#include <utility>
#include <vector>

namespace puyasol::driver
{

struct Digest
{
	std::uintmax_t bytes = 0;
	std::string sha256;
};

struct Record
{
	std::string path;
	std::string role;
	Digest digest;
};

/// Read one regular file completely, enforcing an upper bound and returning a
/// digest of the exact bytes read.
bool readBinary(
	boost::filesystem::path const& _path,
	std::vector<std::uint8_t>& _contents,
	Digest& _digest,
	std::string& _error,
	std::uintmax_t _maxBytes = std::numeric_limits<std::uintmax_t>::max());

/// Write the JSON text to a fresh sibling temporary file, then atomically rename
/// it over the destination. `_digest` covers the bytes written.
bool writeJsonAtomically(
	boost::filesystem::path const& _path,
	std::string const& _json,
	Digest& _digest,
	std::string& _error);

/// Remove one compiler-owned file if present. Directories are rejected rather
/// than recursively removed.
bool removeFileIfPresent(
	boost::filesystem::path const& _path,
	std::string& _error);

/// Atomically write the integrity manifest for a coherent artifact phase.
/// The manifest intentionally does not hash itself.
/// `_lifecycle`: per contract, each EVM-profile lifecycle route's signature,
/// selector hex and the completion the call must have, "NoOp" or
/// "UpdateApplication" (empty in the ARC-4 profile, whose routes are in the
/// ARC-56 with their actions).
struct LifecycleRoute { std::string signature; std::string selector; std::string completion = "NoOp"; };
using LifecycleRoutes = std::map<std::string, std::map<std::string, LifecycleRoute>>;
/// `_childPrograms`: the contracts that --child-programs-via-box parents create from a box, `__cp_<C>`, which
/// the deployer provisions with `<C>.approval.bin`.
bool writeManifest(
	boost::filesystem::path const& _path,
	std::string const& _phase,
	std::vector<Record> _records,
	LifecycleRoutes const& _lifecycle,
	std::set<std::string> const& _childPrograms,
	std::string& _error);

} // namespace puyasol::driver
