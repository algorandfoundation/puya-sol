#pragma once

#include <csignal>
#include <string>
#include <utility>
#include <vector>

namespace puyasol::driver
{

/// Invokes the puya CLI backend to compile AWST JSON to TEAL.
class PuyaRunner
{
public:
	explicit PuyaRunner(std::string path): m_puyaPath(std::move(path)) {}

	struct Result
	{
		enum class Status { Exited, Signalled, LaunchFailed, WaitFailed };
		Status status;
		/// Exit code, signal, or errno, according to status.
		int detail = 0;
		int exitCode() const;
	};

	/// Run puya with the given awst.json and options.json. A set `_signal` flag
	/// (owned by the caller's handler; none is installed here) kills and reaps this
	/// invocation's process group only. Its output, both streams, goes to this process's
	/// stderr and into the compilation log (Logger::appendToLogFile), but for the lines
	/// that hold one of `_dropped`.
	Result run(
		std::string const& _awstPath,
		std::string const& _optionsPath,
		std::string const& _logLevel = "info",
		volatile std::sig_atomic_t const* _signal = nullptr,
		std::vector<std::string> const& _dropped = {}
	) const;

private:
	std::string m_puyaPath;
};

} // namespace puyasol::driver
