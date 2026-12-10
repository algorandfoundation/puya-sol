#pragma once

#include <stdexcept>

#include "SourceLocation.h"

#include <fstream>
#include <set>
#include <optional>
#include <exception>
#include <string>
#include <vector>

namespace puyasol
{

enum class LogLevel { Debug, Info, Warning, Error };

class Logger
{
public:
	static Logger& instance();

	void setMinLevel(LogLevel _level);
	bool setOutputLogFile(std::string const& _path);
	/// A line another program wrote (the backend's), into the compilation log only, as it is.
	void appendToLogFile(std::string const& _line);
	/// Indexed by LogLevel; also the --log-level choices.
	static constexpr char const* levelNames[] = {"debug", "info", "warning", "error"};
	/// The default `_loc` is no location (distinct from a default SourceLocation).
	void debug(std::string const& _msg, awst::SourceLocation const& _loc = s_noLocation);
	void info(std::string const& _msg, awst::SourceLocation const& _loc = s_noLocation);
	void warning(std::string const& _msg, awst::SourceLocation const& _loc = s_noLocation);
	/// Something the user acknowledged (an allowed divergence): always in the compilation log, on stderr only at
	/// the debug level, so that it does not repeat on every compile.
	void note(std::string const& _msg, awst::SourceLocation const& _loc = s_noLocation);
	void error(std::string const& _msg, awst::SourceLocation const& _loc = s_noLocation);
	/// A check of the compiler's own failed: the error "internal compiler error: <_msg>". After a reported error
	/// the lowering goes on from placeholders, to report what else it finds, and a check that fails there follows
	/// from that error: it is said at the debug level only.
	void internalError(std::string const& _msg, awst::SourceLocation const& _loc = s_noLocation);

	/// Hold the warnings and errors logged from now on (they are still counted and deduplicated as they come)
	/// until releaseDiagnostics(), which prints them in source order: by file, line and column, those without a
	/// location first, the order they came in kept where these are equal. The lowering visits functions in its own
	/// order, not the source's. Holds nest: the outermost release prints.
	void holdDiagnostics();
	void releaseDiagnostics();

	int warningCount() const;
	bool hasErrors() const;
	/// Every error() call, a repeat of an already reported one included (code shared
	/// by several deployable roots reports once but fails each time): a builder
	/// compares it around a build to tell whether that build reported an error.
	int errorCalls() const;
private:
	Logger();
	/// False when the same warning/error was already reported at the same location
	/// (code shared by several deployable roots is translated once per root).
	bool log(LogLevel _level, std::string const& _msg, awst::SourceLocation const* _loc);
	/// To stderr and the compilation log.
	void print(LogLevel _level, std::string const& _msg, awst::SourceLocation const* _loc);
	static std::string formatLocation(awst::SourceLocation const& _loc);
	static char const* levelString(LogLevel _level) { return levelNames[static_cast<int>(_level)]; }
	static awst::SourceLocation const* located(awst::SourceLocation const& _loc)
	{
		return &_loc == &s_noLocation ? nullptr : &_loc;
	}
	static inline awst::SourceLocation const s_noLocation{};
	char const* levelColor(LogLevel _level) const;
	char const* resetColor() const;
	static bool detectColorSupport();

	LogLevel m_minLevel = LogLevel::Info;
	bool m_colorEnabled = false;
	int m_warningCount = 0;
	int m_errorCount = 0;
	int m_errorCalls = 0;
	/// The errors among m_errorCount that internalError printed.
	int m_internalErrorCount = 0;
	std::ofstream m_logFile;
	std::set<std::string> m_reported;
	struct HeldDiagnostic
	{
		LogLevel level;
		std::string message;
		std::optional<awst::SourceLocation> location;
	};
	int m_holds = 0;
	std::vector<HeldDiagnostic> m_held;
};

/// Holds the warnings and errors logged in its scope and prints them in source order when it ends, an exception
/// unwinding through it included.
class DiagnosticsInSourceOrder
{
public:
	DiagnosticsInSourceOrder() { Logger::instance().holdDiagnostics(); }
	~DiagnosticsInSourceOrder() { Logger::instance().releaseDiagnostics(); }
	DiagnosticsInSourceOrder(DiagnosticsInSourceOrder const&) = delete;
	DiagnosticsInSourceOrder& operator=(DiagnosticsInSourceOrder const&) = delete;
};

/// A construct could not be built because of an error already reported: unwinds to
/// the compile, which fails with the reported errors (no internal-error message).
struct ReportedError: std::runtime_error
{
	using std::runtime_error::runtime_error;
};

/// The source being lowered, for an error that carries no location of its own: one logged without a location
/// takes the innermost active site (Logger), and for an exception (an internal error, a SizeError) a site it unwinds
/// records itself, the innermost first. A site that starts clears that record, as the lowering went on past any
/// exception caught on the way.
class LoweringSite
{
public:
	explicit LoweringSite(awst::SourceLocation _loc): m_loc(std::move(_loc)), m_exceptions(std::uncaught_exceptions())
	{
		failed().reset();
		active().push_back(&m_loc);
	}
	~LoweringSite()
	{
		active().pop_back();
		if (std::uncaught_exceptions() > m_exceptions && !failed()) failed() = m_loc;
	}
	/// The innermost active site; null when none is.
	static awst::SourceLocation const* current() { return active().empty() ? nullptr : active().back(); }
	LoweringSite(LoweringSite const&) = delete;
	LoweringSite& operator=(LoweringSite const&) = delete;
	/// Where the lowering was when the exception being handled left it.
	static std::optional<awst::SourceLocation>& failed()
	{
		thread_local std::optional<awst::SourceLocation> site;
		return site;
	}
private:
	static std::vector<awst::SourceLocation const*>& active()
	{
		thread_local std::vector<awst::SourceLocation const*> sites;
		return sites;
	}
	awst::SourceLocation m_loc;
	int m_exceptions;
};

} // namespace puyasol
