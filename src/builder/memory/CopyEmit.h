#pragma once

/// @file CopyEmit.h
/// The statement builders the two storage copy emitters share (EvmSlotCopy.cpp, StorageMemoryCopy.cpp).

#include "awst/Node.h"
#include "builder/storage/StorageLayout.h"

#include <cstdint>
#include <memory>
#include <string>
#include <vector>

namespace puyasol::builder
{

class TypeMapper;

struct CopyEmit
{
	using Expr = std::shared_ptr<awst::Expression>;

	TypeMapper& types;
	awst::SourceLocation loc;

	Expr u64(uint64_t _value) const { return awst::makeIntegerConstant(_value, loc); }
	Expr var(std::string const& _name) const { return awst::makeVarExpression(_name, awst::WType::uint64Type(), loc); }
	Expr bytes(std::string const& _name) const { return awst::makeVarExpression(_name, awst::WType::bytesType(), loc); }
	Expr big(std::string const& _name) const { return awst::makeVarExpression(_name, awst::WType::biguintType(), loc); }
	Expr op(Expr _a, awst::UInt64BinaryOperator _op, Expr _b) const
	{
		return awst::makeUInt64BinOp(std::move(_a), _op, std::move(_b), loc);
	}
	Expr cmp(Expr _a, awst::NumericComparison _cmp, Expr _b) const
	{
		return awst::makeNumericCompare(std::move(_a), _cmp, std::move(_b), loc);
	}
	std::shared_ptr<awst::Statement> set(Expr _target, Expr _value) const
	{
		return awst::makeAssignmentStatement(std::move(_target), std::move(_value), loc);
	}
	/// `if (value < target) target = value`.
	std::shared_ptr<awst::Statement> clamp(std::string const& _target, Expr _value) const
	{
		return awst::makeIfElse(cmp(_value, awst::NumericComparison::Lt, var(_target)),
			awst::makeBlock(loc, {set(var(_target), _value)}), nullptr, loc);
	}
	/// Slot `<_prefix>slot`'s word index within its storage page.
	Expr residue(std::string const& _prefix) const
	{
		return awst::makeBiguintToUInt64(awst::makeBigUIntBinOp(big(_prefix + "slot"), awst::BigUIntBinaryOperator::Mod,
			awst::makeIntegerConstant(std::to_string(kEvmSlotsPerPage), loc, awst::WType::biguintType()), loc), loc);
	}
	/// `run` = the words left on slot `<_prefix>slot`'s page, at most `_left`.
	void bindRun(std::string const& _prefix, Expr _left, std::vector<std::shared_ptr<awst::Statement>>& _out) const
	{
		_out.push_back(set(var("run"), op(u64(kEvmSlotsPerPage), awst::UInt64BinaryOperator::Sub, residue(_prefix))));
		_out.push_back(clamp("run", std::move(_left)));
	}
	/// Move slot `<_prefix>slot` on by `_words` words.
	std::shared_ptr<awst::Statement> step(std::string const& _prefix, Expr _words) const
	{
		return set(big(_prefix + "slot"), awst::makeBigUIntBinOp(big(_prefix + "slot"), awst::BigUIntBinaryOperator::Add,
			awst::makeUInt64ToBiguint(std::move(_words), loc), loc));
	}
};

} // namespace puyasol::builder
