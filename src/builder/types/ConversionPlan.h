#pragma once

#include "awst/Node.h"

#include "builder/solc/SolcFwd.h"

#include <memory>

namespace puyasol::builder
{

enum class ConversionContext { Assignment, Initialization, Argument, Return, AbiArgument, ExplicitInteger };

/// Semantic conversion selected from solc types, emitted with the AWST
/// representation operations.
std::shared_ptr<awst::Expression> convertValue(
	solidity::frontend::Type const* _source,
	solidity::frontend::Type const* _target,
	awst::WType const* _targetRepresentation,
	ConversionContext _context,
	std::shared_ptr<awst::Expression> _value,
	awst::SourceLocation const& _loc,
	std::vector<std::shared_ptr<awst::Statement>>* _pre = nullptr);

} // namespace puyasol::builder
