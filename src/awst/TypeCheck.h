#pragma once

/// @file TypeCheck.h
/// Type agreement the backend does not check.
///
/// Puya pairs a call's arguments with the callee's parameters by name or position and never compares their types,
/// nor the call's type with the callee's result. It also derives the type of some nodes from their children (a
/// tuple item, a field, an assignment, a submitted group), so the type the builder stated on such a node is read
/// by builder passes only. It compares a conditional's branches only when the conditional's type is not given (the
/// serializer gives it), a return's value with its function's result by stack type only, and it keeps one variable
/// per name in a function, read at each reader's type. All of these are checked on the finished roots; a mismatch
/// is a builder bug.

#include "awst/Node.h"

#include <memory>
#include <string>
#include <vector>

namespace puyasol::awst
{

struct TypeMismatch
{
	std::string message;
	SourceLocation location;
};

/// Every call whose arguments or result disagree with its callee's declaration, every node whose stated type is
/// not the one the backend derives for it, every return whose value is not of its function's result type, and
/// every variable used at two types in one function, in root order.
std::vector<TypeMismatch> typeMismatches(std::vector<std::shared_ptr<RootNode>> const& _roots);

} // namespace puyasol::awst
