#include "driver/PuyaRunner.h"
#include "Logger.h"

#include <algorithm>
#include <cerrno>
#include <csignal>
#include <cstring>
#include <fcntl.h>
#include <iostream>
#include <poll.h>
#include <spawn.h>
#include <string_view>
#include <sys/wait.h>
#include <unistd.h>
#include <vector>

extern char** environ;

namespace puyasol::driver
{

namespace
{
/// The backend's output on its way through, a line at a time: to this process's stderr, and into the compilation
/// log without colour codes. A line holding one of `_dropped` goes to neither.
class BackendOutput
{
public:
	BackendOutput(int _fd, std::vector<std::string> const& _dropped): m_fd(_fd), m_dropped(_dropped)
	{
		::fcntl(m_fd, F_SETFL, ::fcntl(m_fd, F_GETFL) | O_NONBLOCK);
	}
	~BackendOutput() { ::close(m_fd); }
	/// Forward what can be read now; false at the end of the output.
	bool drain()
	{
		char buffer[4096];
		for (;;)
		{
			auto const count = ::read(m_fd, buffer, sizeof(buffer));
			if (count > 0) { take(std::string_view(buffer, static_cast<size_t>(count))); continue; }
			if (count < 0 && errno == EINTR) continue;
			if (count < 0 && (errno == EAGAIN || errno == EWOULDBLOCK)) return true;
			if (!m_line.empty()) forward();
			return false;
		}
	}
	/// Wait up to `_ms` for more output.
	void wait(int _ms) const
	{
		pollfd ready{m_fd, POLLIN, 0};
		::poll(&ready, 1, _ms);
	}
private:
	void take(std::string_view _text)
	{
		for (char c: _text)
			if (c == '\n') forward();
			else m_line += c;
	}
	void forward()
	{
		auto plain = withoutColour(m_line);
		if (std::none_of(m_dropped.begin(), m_dropped.end(),
			[&](std::string const& _part) { return plain.find(_part) != std::string::npos; }))
		{
			std::cerr << m_line << std::endl;
			Logger::instance().appendToLogFile(plain);
		}
		m_line.clear();
	}
	/// Drop ANSI escape sequences (ESC '[' parameters, then a final byte 0x40..0x7E).
	static std::string withoutColour(std::string const& _line)
	{
		std::string plain;
		for (size_t i = 0; i < _line.size(); ++i)
		{
			if (_line[i] == '\033' && i + 1 < _line.size() && _line[i + 1] == '[')
			{
				i += 2;
				while (i < _line.size() && !(_line[i] >= 0x40 && _line[i] <= 0x7E)) ++i;
				continue;
			}
			plain += _line[i];
		}
		return plain;
	}
	int m_fd;
	std::vector<std::string> const& m_dropped;
	std::string m_line;
};
}

int PuyaRunner::Result::exitCode() const
{
	if (status == Status::Exited) return detail;
	if (status == Status::Signalled) return 128 + detail;
	return 1;
}

PuyaRunner::Result PuyaRunner::run(
	std::string const& awstPath, std::string const& optionsPath,
	std::string const& logLevel, volatile std::sig_atomic_t const* signal,
	std::vector<std::string> const& dropped) const
{
	using Status = Result::Status;
	if (signal && *signal) return {Status::Signalled, *signal};
	// posix_spawnp reports exec errors separately from a backend that exits 127.
	// No shell: paths and log levels remain literal arguments.
	char* const args[] = {
		const_cast<char*>(m_puyaPath.c_str()), const_cast<char*>("--awst"),
		const_cast<char*>(awstPath.c_str()), const_cast<char*>("--options"),
		const_cast<char*>(optionsPath.c_str()), const_cast<char*>("--log-level"),
		const_cast<char*>(logLevel.c_str()), nullptr};
	// The backend is the one at the given path: a PYTHONPATH of the caller's shell would put another puya's
	// modules ahead of it.
	std::vector<char*> environment;
	for (char** entry = environ; entry && *entry; ++entry)
		if (!std::string_view(*entry).starts_with("PYTHONPATH=")) environment.push_back(*entry);
	// Puya colours its lines unless NO_COLOR is set: only for a terminal.
	static char noColour[] = "NO_COLOR=1";
	if (!::isatty(STDERR_FILENO)) environment.push_back(noColour);
	environment.push_back(nullptr);
	// Both of the backend's streams come through one pipe (BackendOutput).
	int output[2];
	if (::pipe(output) != 0)
	{
		int const error = errno;
		Logger::instance().error("cannot launch puya backend: " + std::string(std::strerror(error)));
		return {Status::LaunchFailed, error};
	}
	posix_spawn_file_actions_t actions;
	posix_spawnattr_t attributes;
	int error = ::posix_spawn_file_actions_init(&actions);
	bool const actionsInitialized = !error;
	if (!error) error = ::posix_spawn_file_actions_adddup2(&actions, output[1], STDOUT_FILENO);
	if (!error) error = ::posix_spawn_file_actions_adddup2(&actions, output[1], STDERR_FILENO);
	if (!error) error = ::posix_spawn_file_actions_addclose(&actions, output[0]);
	if (!error) error = ::posix_spawn_file_actions_addclose(&actions, output[1]);
	if (!error) error = ::posix_spawnattr_init(&attributes);
	pid_t child = -1;
	if (!error)
	{
		error = ::posix_spawnattr_setflags(&attributes, POSIX_SPAWN_SETPGROUP);
		if (!error) error = ::posix_spawnattr_setpgroup(&attributes, 0);
		if (!error) error = ::posix_spawnp(&child, m_puyaPath.c_str(), &actions,
			&attributes, args, environment.data());
		::posix_spawnattr_destroy(&attributes);
	}
	if (actionsInitialized) ::posix_spawn_file_actions_destroy(&actions);
	::close(output[1]);
	BackendOutput forwarded(output[0], dropped);
	if (error)
	{
		Logger::instance().error("cannot launch puya backend: " + std::string(std::strerror(error)));
		return {Status::LaunchFailed, error};
	}

	int status = 0;
	for (;;)
	{
		forwarded.drain();
		auto waited = ::waitpid(child, &status, WNOHANG);
		if (waited == child)
		{
			// what it wrote before it exited; a subprocess it left holding the pipe does not hold this up
			for (int rounds = 0; forwarded.drain() && rounds < 100; ++rounds) forwarded.wait(10);
			break;
		}
		if (waited < 0)
		{
			if (errno == EINTR) continue;
			error = errno;
			Logger::instance().error("cannot wait for puya backend: " + std::string(std::strerror(error)));
			return {Status::WaitFailed, error};
		}
		if (signal && *signal)
		{
			// The child is not reaped yet, so its PID cannot be recycled. Its
			// dedicated process group includes subprocesses it may have started.
			::kill(-child, SIGKILL);
			while (::waitpid(child, &status, 0) < 0 && errno == EINTR) {}
			Logger::instance().error("puya backend interrupted");
			return {Status::Signalled, *signal};
		}
		forwarded.wait(10);
	}
	Result result = WIFEXITED(status) ? Result{Status::Exited, WEXITSTATUS(status)}
		: Result{Status::Signalled, WTERMSIG(status)};
	if (result.exitCode())
		Logger::instance().error("puya exited with code: " + std::to_string(result.exitCode()));
	return result;
}

} // namespace puyasol::driver
