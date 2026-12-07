#pragma once

#include <cstddef>
#include <memory>
#include <string>
#include <vector>
#include "builder/types/CallBoundaryPlan.h"

namespace solidity::frontend { class FunctionDefinition; }
namespace puyasol::awst { class WType; struct Expression; struct Statement; struct SourceLocation; }

namespace puyasol::builder
{
class TypeMapper;

/// A constructor always defers to __postInit: the parent's encoder and the
/// child's ARC4 router share this plan's parameter types, names and codecs.
class ConstructorWirePlan
{
public:
	using Expr = std::shared_ptr<awst::Expression>;
	using Statements = std::vector<std::shared_ptr<awst::Statement>>;
	ConstructorWirePlan(TypeMapper& types,
		solidity::frontend::FunctionDefinition const* constructor);
	std::vector<CallParameterPlan> parameters;
	std::string postInitSignature() const;
	Expr encode(size_t index, Expr value, awst::SourceLocation const& loc) const;
	/// The ARC4 type `encode(index, …)` produces (bytes of it).
	awst::WType const* arc4Type(size_t index) const;
	Expr decodeParameter(size_t index, Expr wire, awst::SourceLocation const& loc, Statements& out) const;

private:
	TypeMapper& m_types;
};

} // namespace puyasol::builder
