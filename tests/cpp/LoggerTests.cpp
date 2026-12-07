/// Logger error accounting. The expression dispatch (buildExpression) compares
/// Logger::errorCalls() around a build to tell whether that build reported an
/// error; a repeat of an already reported error (code shared by several
/// deployable roots fails once per root) must count there, though it prints once.
#include "Logger.h"

#include <iostream>

namespace
{

bool require(bool _condition, char const* _message)
{
	if (_condition)
		return true;
	std::cerr << "FAIL: " << _message << '\n';
	return false;
}

} // namespace

int main()
{
	auto& logger = puyasol::Logger::instance();
	logger.setMinLevel(puyasol::LogLevel::Error);
	bool ok = true;

	ok &= require(!logger.hasErrors() && logger.errorCalls() == 0, "a fresh logger has no errors");
	logger.warning("a warning is not an error");
	ok &= require(logger.errorCalls() == 0, "warnings do not count as error calls");

	logger.error("first failure");
	ok &= require(logger.hasErrors() && logger.errorCalls() == 1, "an error counts once");
	logger.error("first failure");
	ok &= require(logger.errorCalls() == 2, "a repeated error still counts as a call");
	logger.error("second failure");
	ok &= require(logger.errorCalls() == 3, "a new error counts");

	bool caught = false;
	try
	{
		throw puyasol::ReportedError("an expression could not be built after a reported error");
	}
	catch (std::runtime_error const& error)
	{
		caught = dynamic_cast<puyasol::ReportedError const*>(&error) != nullptr;
	}
	ok &= require(caught, "ReportedError is a runtime_error the driver can tell apart");
	return ok ? 0 : 1;
}
