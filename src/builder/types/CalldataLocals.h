#pragma once

/// @file CalldataLocals.h
/// Names of the locals that carry a calldata reference's coordinates
/// (offset, length, bytes) for a parameter or local `base`, and of the
/// EVM-calldata view they index.

#include "awst/Node.h"

#include <string>

namespace puyasol::builder
{

struct CalldataLocals
{
	static std::string offsetName(std::string const& _base) { return awst::generatedName("cd_off_") + _base; }
	static std::string lengthName(std::string const& _base) { return awst::generatedName("cd_len_") + _base; }
	static std::string dataName(std::string const& _base) { return awst::generatedName("cd_data_") + _base; }
	/// The EVM-ABI calldata bytes (selector ++ encoded arguments).
	static std::string blobName() { return awst::generatedName("cd_blob"); }

	/// uint64 in a narrow-calldata program (ProgramPlan::narrowCalldata), else a 256-bit word.
	static awst::WType const* coordinateType(bool _narrow)
	{
		return _narrow ? awst::WType::uint64Type() : awst::WType::biguintType();
	}
	static std::shared_ptr<awst::VarExpression> offset(std::string const& _base, awst::SourceLocation _loc, bool _narrow)
	{
		return awst::makeVarExpression(offsetName(_base), coordinateType(_narrow), std::move(_loc));
	}
	static std::shared_ptr<awst::VarExpression> length(std::string const& _base, awst::SourceLocation _loc, bool _narrow)
	{
		return awst::makeVarExpression(lengthName(_base), coordinateType(_narrow), std::move(_loc));
	}
	static std::shared_ptr<awst::VarExpression> data(std::string const& _base, awst::SourceLocation _loc)
	{
		return awst::makeVarExpression(dataName(_base), awst::WType::bytesType(), std::move(_loc));
	}
	static std::shared_ptr<awst::VarExpression> blob(awst::SourceLocation _loc)
	{
		return awst::makeVarExpression(blobName(), awst::WType::bytesType(), std::move(_loc));
	}
};

} // namespace puyasol::builder
