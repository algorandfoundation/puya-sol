/// @file MemoryHelpers.cpp
/// Word conversion and exact byte-range scratch-memory access.

#include "builder/yul/AssemblyBuilder.h"
#include "awst/NameGen.h"


namespace puyasol::builder
{

std::shared_ptr<awst::Expression> AssemblyBuilder::padTo32Bytes(
	std::shared_ptr<awst::Expression> _expr,
	awst::SourceLocation const& _loc
)
{
	if (_expr->wtype == awst::WType::uint64Type())
		_expr = awst::makeItob(std::move(_expr), _loc);
	else if (_expr->wtype == awst::WType::boolType()) // a comparison result is the word 0 or 1
		_expr = ensureBiguint(std::move(_expr), _loc);
	return awst::makeFittingWord32(std::move(_expr), _loc);
}

std::shared_ptr<awst::Expression> AssemblyBuilder::readMemRangeDyn(
	std::shared_ptr<awst::Expression> _offset,
	std::shared_ptr<awst::Expression> _length,
	awst::SourceLocation const& _loc,
	std::vector<std::shared_ptr<awst::Statement>>& _out)
{
	auto const range = awst::Local::fresh("__memrange_", "MemoryHelpers.range", awst::WType::bytesType());
	// A constant range inside one page (pages are whole 4 KiB values) is one
	// extract of that page; an empty range is the empty value. A tracked MSIZE
	// needs the checked path, which grows it.
	auto const scratch = m_typeMapper.scratchLayout();
	if (auto const off = awst::uint64Literal(_offset.get()), len = awst::uint64Literal(_length.get()); off && len && !scratch.tracksMemorySize())
	{
		uint64_t const page = *off / ScratchLayout::slotSize, at = *off % ScratchLayout::slotSize;
		if (*len == 0) return awst::makeBytesConstant({}, _loc);
		if (page < static_cast<uint64_t>(scratch.memoryCount()) && at + *len <= ScratchLayout::slotSize)
		{
			auto pageValue = awst::makeLoadSlot(scratch.memoryFirst() + static_cast<int>(page), _loc);
			auto value = at < 256 && *len < 256
				? std::shared_ptr<awst::Expression>(awst::makeExtract(std::move(pageValue), static_cast<int>(at), static_cast<int>(*len), _loc))
				: awst::makeExtract3(std::move(pageValue), awst::makeIntegerConstant(at, _loc), awst::makeIntegerConstant(*len, _loc), _loc);
			auto result = range.at(_loc);
			_out.push_back(awst::makeAssignmentStatement(result, std::move(value), _loc));
			return result;
		}
	}
	auto length = awst::makeEvalOnce(offsetToUint64(std::move(_length), _loc), _loc);
	// A subroutine evaluates all arguments. Preserve the EVM zero-length rule
	// by skipping even the checked narrowing of an unused, possibly huge offset.
	auto offset = rangeOffset(length, std::move(_offset), _loc);
	auto value = awst::makeSubroutineCall(awst::SubroutineID{EvmMemoryAccess::memoryBufferSubroutine(m_typeMapper, false, _loc, true)}, awst::WType::bytesType(), _loc, {
		{std::nullopt, std::move(offset)},
		{std::nullopt, std::move(length)}});
	auto result = range.at(_loc);
	_out.push_back(awst::makeAssignmentStatement(result, std::move(value), _loc));
	return result;
}

void AssemblyBuilder::writeMemRangeDyn(
	std::shared_ptr<awst::Expression> _offset,
	std::shared_ptr<awst::Expression> _value,
	awst::SourceLocation const& _loc,
	std::vector<std::shared_ptr<awst::Statement>>& _out)
{
	auto bytes = awst::Local::fresh("__memwrite_", "MemoryHelpers.writeRange", awst::WType::bytesType()).at(_loc);
	_out.push_back(awst::makeAssignmentStatement(bytes, std::move(_value), _loc));
	auto offset = rangeOffset(awst::makeLen(bytes, _loc), std::move(_offset), _loc);
	auto call = awst::makeSubroutineCall(awst::SubroutineID{EvmMemoryAccess::memoryBufferSubroutine(m_typeMapper, true, _loc, true)}, awst::WType::voidType(), _loc, {
		{std::nullopt, std::move(offset)},
		{std::nullopt, bytes}});
	_out.push_back(awst::makeExpressionStatement(std::move(call), _loc));
}


} // namespace puyasol::builder
