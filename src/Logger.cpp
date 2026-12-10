#include "Logger.h"

#include <algorithm>
#include <cstdlib>
#include <iostream>
#include <tuple>
#include <unistd.h>

namespace puyasol
{

Logger& Logger::instance()
{
	static Logger logger;
	return logger;
}

Logger::Logger()
	: m_colorEnabled(detectColorSupport())
{
}

void Logger::setMinLevel(LogLevel _level)
{
	m_minLevel = _level;
}

void Logger::debug(std::string const& _msg, awst::SourceLocation const& _loc)
{
	log(LogLevel::Debug, _msg, located(_loc));
}

void Logger::info(std::string const& _msg, awst::SourceLocation const& _loc)
{
	log(LogLevel::Info, _msg, located(_loc));
}

void Logger::warning(std::string const& _msg, awst::SourceLocation const& _loc)
{
	if (log(LogLevel::Warning, _msg, located(_loc)))
		++m_warningCount;
}

void Logger::error(std::string const& _msg, awst::SourceLocation const& _loc)
{
	++m_errorCalls;
	if (log(LogLevel::Error, _msg, located(_loc)))
		++m_errorCount;
}

void Logger::internalError(std::string const& _msg, awst::SourceLocation const& _loc)
{
	// An earlier internal error is no reported error: every failed check of a build without one is printed.
	if (m_errorCount > m_internalErrorCount)
	{
		debug("after a reported error: " + _msg, _loc);
		return;
	}
	int const before = m_errorCount;
	error("internal compiler error: " + _msg, _loc);
	m_internalErrorCount += m_errorCount - before;
}

int Logger::errorCalls() const
{
	return m_errorCalls;
}

int Logger::warningCount() const
{
	return m_warningCount;
}

bool Logger::hasErrors() const
{
	return m_errorCount > 0;
}

bool Logger::setOutputLogFile(std::string const& _path)
{
	if (m_logFile.is_open()) m_logFile.close();
	m_logFile.clear();
	m_logFile.open(_path, std::ios::out | std::ios::trunc);
	return static_cast<bool>(m_logFile);
}

void Logger::note(std::string const& _msg, awst::SourceLocation const& _loc)
{
	std::string const where = _loc.file.empty() ? std::string() : formatLocation(_loc) + " ";
	if (!m_reported.insert("note\n" + where + "\n" + _msg).second) return;
	if (m_minLevel <= LogLevel::Debug) std::cerr << where << "note: " << _msg << std::endl;
	appendToLogFile(where + "note: " + _msg);
}

void Logger::appendToLogFile(std::string const& _line)
{
	if (m_logFile.is_open()) m_logFile << _line << std::endl;
}

bool Logger::log(LogLevel _level, std::string const& _msg, awst::SourceLocation const* _loc)
{
	// a warning or an error without a location of its own: where the lowering is
	if (!_loc && _level >= LogLevel::Warning) _loc = LoweringSite::current();
	if (_level >= LogLevel::Warning
		&& !m_reported.insert(std::string(levelString(_level)) + "\n"
			+ (_loc ? formatLocation(*_loc) : std::string()) + "\n" + _msg).second)
		return false;
	if (_level < m_minLevel)
		return true;
	if (m_holds > 0 && _level >= LogLevel::Warning)
	{
		m_held.push_back({_level, _msg, _loc ? std::optional<awst::SourceLocation>(*_loc) : std::nullopt});
		return true;
	}
	print(_level, _msg, _loc);
	return true;
}

void Logger::holdDiagnostics()
{
	++m_holds;
}

void Logger::releaseDiagnostics()
{
	if (m_holds == 0 || --m_holds > 0) return;
	// A location without a file prints none, as no location does.
	auto key = [](HeldDiagnostic const& _d) {
		bool const located = _d.location && !_d.location->file.empty();
		return std::make_tuple(located, located ? _d.location->file : std::string(), located ? _d.location->line : 0,
			located ? _d.location->column.value_or(0) : 0);
	};
	std::stable_sort(m_held.begin(), m_held.end(),
		[&](HeldDiagnostic const& _a, HeldDiagnostic const& _b) { return key(_a) < key(_b); });
	auto held = std::move(m_held);
	m_held.clear();
	for (auto const& d: held)
		print(d.level, d.message, d.location ? &*d.location : nullptr);
}

void Logger::print(LogLevel _level, std::string const& _msg, awst::SourceLocation const* _loc)
{
	std::cerr << levelColor(_level);
	if (_loc && !_loc->file.empty())
		std::cerr << formatLocation(*_loc) << " ";
	std::cerr << levelString(_level) << ": " << resetColor() << _msg << std::endl;

	if (m_logFile.is_open())
	{
		if (_loc && !_loc->file.empty())
			m_logFile << formatLocation(*_loc) << " ";
		m_logFile << levelString(_level) << ": " << _msg << std::endl;
	}
}

std::string Logger::formatLocation(awst::SourceLocation const& _loc)
{
	std::string result = _loc.file;
	if (_loc.line > 0)
		result += ":" + std::to_string(_loc.line);
	return result;
}

char const* Logger::levelColor(LogLevel _level) const
{
	if (!m_colorEnabled)
		return "";
	switch (_level)
	{
	case LogLevel::Debug:   return "\033[36m";      // cyan
	case LogLevel::Info:    return "\033[32m";       // green
	case LogLevel::Warning: return "\033[33m";       // yellow
	case LogLevel::Error:   return "\033[1;31m";     // bold red
	}
	return "";
}

char const* Logger::resetColor() const
{
	if (!m_colorEnabled)
		return "";
	return "\033[0m";
}

bool Logger::detectColorSupport()
{
	if (std::getenv("NO_COLOR"))
		return false;
	return isatty(fileno(stderr)) != 0;
}

} // namespace puyasol
