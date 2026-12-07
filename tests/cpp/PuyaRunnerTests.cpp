#include "driver/PuyaRunner.h"
#include "Logger.h"

#include <cerrno>
#include <csignal>
#include <cstdlib>
#include <filesystem>
#include <fstream>
#include <iostream>
#include <iterator>
#include <string>
#include <sys/wait.h>
#include <thread>
#include <unistd.h>
#ifdef __APPLE__
#include <mach-o/dyld.h>
#endif

namespace fs = std::filesystem;

static fs::path selfExecutable()
{
#ifdef __APPLE__
	char buffer[4096];
	uint32_t size = sizeof(buffer);
	if (_NSGetExecutablePath(buffer, &size) != 0)
		throw std::runtime_error("executable path does not fit");
	return fs::canonical(buffer);
#else
	return fs::canonical("/proc/self/exe");
#endif
}
using Runner = puyasol::driver::PuyaRunner;
using Status = Runner::Result::Status;
using namespace std::chrono_literals;

int main(int argc, char** argv)
{
	// This executable doubles as a controlled backend; no shell/Python needed.
	if (argc > 1)
	{
		if (argc != 7 || std::string(argv[1]) != "--awst"
			|| std::string(argv[3]) != "--options" || std::string(argv[5]) != "--log-level")
			return 90;
		std::string mode = argv[2];
		if (mode == "exit") return 17;
		if (mode == "127") return 127;
		if (mode == "signal") { ::raise(SIGTERM); return 91; }
		if (mode == "wait") { for (;;) ::pause(); }
		if (mode == "environment") return ::getenv("PYTHONPATH") ? 93 : ::getenv("PUYA_RUNNER_TEST_KEPT") ? 0 : 94;
		if (mode == "output")
		{
			std::cout << "\033[32mout line\033[0m\n" << std::flush;
			std::cerr << "err line\n" << std::flush;
			return ::getenv("NO_COLOR") ? 0 : 95;
		}
		return mode == "awst path;literal.json"
			&& std::string(argv[4]) == "options path with spaces.json"
			&& std::string(argv[6]) == "debug with spaces" ? 0 : 92;
	}
	std::string pattern = (fs::temp_directory_path() / "puya runner.XXXXXX").string();
	if (!::mkdtemp(pattern.data())) return 1;
	fs::path directory(pattern);
	struct Cleanup { fs::path path; ~Cleanup() { fs::remove_all(path); } } cleanup{directory};
	auto backend = directory / "backend with spaces";
	fs::create_symlink(selfExecutable(), backend);
	Runner runner(backend.string());
	int failures = 0;
	auto check = [&](bool ok, char const* message) {
		if (!ok) { std::cerr << message << '\n'; ++failures; }
	};
	check(runner.run("awst path;literal.json", "options path with spaces.json",
		"debug with spaces").exitCode() == 0, "exact argv/spaced executable");
	// The caller's PYTHONPATH does not reach the backend; the rest of the environment does.
	::setenv("PYTHONPATH", "/another/puya/src", 1);
	::setenv("PUYA_RUNNER_TEST_KEPT", "1", 1);
	check(runner.run("environment", "unused").exitCode() == 0, "PYTHONPATH is not passed to the backend");
	// Both of the backend's streams reach the compilation log, without colour codes; off a terminal it is told so.
	auto const log = directory / "puya-sol.log";
	check(puyasol::Logger::instance().setOutputLogFile(log.string()), "compilation log opens");
	bool const terminal = ::isatty(STDERR_FILENO);
	check(runner.run("output", "unused").exitCode() == (terminal ? 95 : 0), "NO_COLOR is set off a terminal");
	std::ifstream logged(log);
	std::string const text((std::istreambuf_iterator<char>(logged)), std::istreambuf_iterator<char>());
	check(text.find("out line") != std::string::npos && text.find("err line") != std::string::npos
		&& text.find('\033') == std::string::npos, "the backend's output is in the log without colour codes");
	auto exited = runner.run("exit", "unused");
	check(exited.status == Status::Exited && exited.detail == 17, "nonzero backend exit");
	exited = runner.run("127", "unused");
	check(exited.status == Status::Exited && exited.detail == 127, "backend exit 127");
	auto signalled = runner.run("signal", "unused");
	check(signalled.status == Status::Signalled && signalled.exitCode() == 128 + SIGTERM,
		"signal propagation");
	auto missing = Runner((directory / "missing").string()).run("", "");
	check(missing.status == Status::LaunchFailed && missing.detail == ENOENT, "missing executable");
	auto nonexec = directory / "not executable";
	std::ofstream(nonexec) << "not an executable\n";
	auto denied = Runner(nonexec.string()).run("", "");
	check(denied.status == Status::LaunchFailed && denied.detail == EACCES, "execute permission");
	volatile std::sig_atomic_t pending = 0;
	std::jthread interrupt([&] { std::this_thread::sleep_for(50ms); pending = SIGINT; });
	auto interrupted = runner.run("wait", "unused", "info", &pending);
	check(interrupted.status == Status::Signalled && interrupted.exitCode() == 128 + SIGINT,
		"signal flag stops the backend");
	check(runner.run("wait", "unused", "info", &pending).status == Status::Signalled,
		"already signalled");
	int status;
	check(::waitpid(-1, &status, WNOHANG) == -1 && errno == ECHILD, "all owned children reaped");
	return failures ? 1 : 0;
}
