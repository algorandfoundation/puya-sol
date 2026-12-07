/// @file SyntheticCalldataOps.cpp
/// Synthetic EVM-ABI calldata blob: when Yul reads calldata, stand up
/// `__cd_blob` at function entry so every calldataload, at a constant offset
/// too, reads its 32 bytes from the blob.
///
/// Layout + value widening are driven by the DECLARED solc types when available.
/// Head sizes come from `Type::calldataHeadSize()` (statics
/// inline their full encoded size in the head), signed sub-word params
/// sign-extend to the 32-byte word, static aggregates emit one word per leaf,
/// and sub-word-element dynamic arrays re-encode per element at runtime.
/// The blob is deliberately EVM-32-byte-word-shaped — ARC4 packing is the VALUE
/// transport; this is the offset-faithful view Yul arithmetic needs.

#include "builder/yul/AssemblyBuilder.h"
#include "builder/solc/SourceAnalysis.h"
#include "builder/storage/slot/SlotHandleAccess.h"
#include "builder/types/CalldataLocals.h"
#include "awst/NameGen.h"
#include "builder/abi/EvmAbiEncode.h"
#include "builder/abi/EvmValueCodec.h"
#include "builder/types/Arc4Defaults.h"
#include "builder/router/RouterConditions.h"
#include "builder/router/SelectorRouter.h"
#include "builder/solc/SolcTypes.h"
#include "Logger.h"
#include "builder/solc/SolcFacts.h"

#include <libsolidity/ast/AST.h>
#include <libsolidity/ast/Types.h>
#include <libsolidity/ast/TypeProvider.h>

namespace puyasol::builder
{

namespace
{
using CalldataSolTypes = std::map<std::string, solidity::frontend::Type const*>;

/// Low 8 bytes of the 32-byte calldata head word at `_headPos` (a tail pointer).
std::shared_ptr<awst::Expression> headLow64(uint64_t _headPos, awst::SourceLocation const& _loc)
{
	return awst::makeBtoi(awst::makeExtract3(CalldataLocals::blob(_loc),
		awst::makeIntegerConstant(_headPos + 24, _loc), awst::makeIntegerConstant(uint64_t{8}, _loc), _loc), _loc);
}

solidity::frontend::Type const* calldataSolType(CalldataSolTypes const& _solTypes, std::string const& _name)
{
	auto it = _solTypes.find(_name);
	return it == _solTypes.end() ? nullptr : it->second;
}

// True when the declared solc type is trustworthy for EVM-ABI layout math:
// value types, and memory/calldata reference values with an ABI form.
// Storage-ref params travel as slot handles, and a struct holding an
// internal function pointer has no ABI layout: their solc types would hit
// calldataEncodedSize / isDynamicallyEncoded solAsserts.
bool solTypeUsable(solidity::frontend::Type const* _t)
{
	using namespace solidity::frontend;
	if (!_t) return false;
	if (_t->isValueType()) return true;
	if (auto const* rt = dynamic_cast<ReferenceType const*>(_t))
		return (rt->location() == DataLocation::CallData || rt->location() == DataLocation::Memory)
			&& SolcFacts::hasAbiForm(_t);
	return false;
}

/// Runtime .offset of a dynamically-encoded calldata param. solc's
/// outer type determines whether its tail begins with a length word (T[]) or
/// directly with tuple/fixed-array heads (struct / T[][N]).
std::shared_ptr<awst::Expression> calldataDynOffset(
	uint64_t _headPos, solidity::frontend::Type const* _solType, bool _narrow,
	awst::SourceLocation const& _loc)
{
	using namespace solidity::frontend;
	auto u64 = [&](uint64_t v) -> std::shared_ptr<awst::Expression> { return awst::makeIntegerConstant(v, _loc); };
	auto headWord = headLow64(_headPos, _loc);
	// Dynamic arrays/bytes expose their first element/data byte after the count.
	// Fixed arrays and structs can be dynamically encoded because a nested member
	// is dynamic, but their tail has no outer count word.
	auto const* array = typeAs<ArrayType>(_solType);
	uint64_t const prefix = array && array->isDynamicallySized() ? 32 : 0;
	auto offU64 = awst::makeUInt64BinOp(
		std::move(headWord), awst::UInt64BinaryOperator::Add,
		u64(4 + prefix), _loc);
	if (_narrow) return offU64;
	return awst::makeUInt64ToBiguint(std::move(offU64), _loc);
}

/// Runtime .length of a dynamic calldata array: its tail's length word.
std::shared_ptr<awst::Expression> calldataDynLength(uint64_t _headPos, bool _narrow, awst::SourceLocation const& _loc)
{
	auto u64 = [&](uint64_t v) -> std::shared_ptr<awst::Expression> { return awst::makeIntegerConstant(v, _loc); };
	auto const* word = CalldataLocals::coordinateType(_narrow);
	auto headWord = headLow64(_headPos, _loc);
	// length word sits at byte (4 + headWord); its low 8 bytes at (4 + headWord + 24) = headWord + 28.
	auto lenPos = awst::makeUInt64BinOp(std::move(headWord), awst::UInt64BinaryOperator::Add, u64(28), _loc);
	auto lenU64 = awst::makeBtoi(awst::makeExtract3(
		CalldataLocals::blob(_loc),
		std::move(lenPos), u64(8), _loc), _loc);
	if (word == awst::WType::uint64Type()) return lenU64;
	return awst::makeUInt64ToBiguint(std::move(lenU64), _loc);
}

/// Emit `__cd_blob = selector ++ head ++ tail` from param locals; returns the head size.
uint64_t buildSyntheticCalldataBlob(TypeMapper& _types,
	std::vector<std::pair<std::string, awst::WType const*>> const& _params, CalldataSolTypes const& _solTypes,
	std::vector<SelectorRoute> const& _routes, std::vector<std::shared_ptr<awst::Statement>>& _out,
	awst::SourceLocation const& _loc)
{
	using namespace solidity::frontend;
	std::vector<Type const*> types;
	std::vector<std::shared_ptr<awst::Expression>> values;
	for (auto const& [name, type]: _params)
	{
		auto value = awst::makeVarExpression(name, type, _loc);
		if (auto const* source = calldataSolType(_solTypes, name); solTypeUsable(source))
		{
			types.push_back(source);
			values.push_back(std::move(value));
			continue;
		}
		// Not a calldata declaration (a storage reference): one word, as the head layout counted it.
		// An ARC4 encoding with a dynamic component (fixed arrays/structs with dynamic members too) has no word.
		if (type && (type == awst::WType::bytesType() || type == awst::WType::stringType() || arc4IsDynamic(type)))
		{
			Logger::instance().error("cannot derive EVM calldata layout for a synthetic dynamic parameter", _loc);
			return 0;
		}
		types.push_back(TypeProvider::uint256());
		values.push_back(AssemblyBuilder::ensureBiguint(std::move(value), _loc));
	}
	if (!canRoundTripEvmAbi(types))
	{
		Logger::instance().error("unsupported Solidity calldata encoding", _loc);
		return 0;
	}
	uint64_t head = 0;
	for (auto const* type: types) head += type->calldataHeadSize();
	auto body = encodeEvmAbi(_types, types, std::move(values), _loc, _out);
	std::shared_ptr<awst::Expression> selector = awst::makeConditional(
		hasAppArgs(_loc), awst::makeAppArg(0, _loc), awst::makeBzero(4, _loc),
		awst::WType::bytesType(), _loc);
	if (_types.profile().evmSelectors)
		selector = SelectorSemantics::translateRuntimeSelector(
			std::move(selector), _routes, _loc);
	_out.push_back(awst::makeAssignmentStatement(
		CalldataLocals::blob(_loc),
		awst::makeConcat(std::move(selector), std::move(body), _loc), _loc));
	return head;
}
} // namespace

uint64_t AssemblyBuilder::prepareCalldata(TypeMapper& _types,
	std::vector<std::pair<std::string, awst::WType const*>> const& _params, CalldataSolTypes const& _solTypes,
	std::vector<SelectorRoute> const& _routes, std::vector<std::shared_ptr<awst::Statement>>& _out,
	awst::SourceLocation const& _loc, bool _transactionInput)
{
	// EVM-ABI head byte-offset of each calldata param, the selector included. A head is solc's
	// calldataHeadSize when the declared type is usable (statics inline their FULL encoded size in
	// the head — `f(uint8[3] a, uint b)` puts b at 0x64, not 0x24), else one word.
	std::map<std::string, uint64_t> headOffsets;
	uint64_t offset = 4; // skip 4-byte selector
	for (auto const& [name, type]: _params)
	{
		headOffsets[name] = offset;
		if (auto const* solT = calldataSolType(_solTypes, name); solTypeUsable(solT))
			offset += solT->calldataHeadSize();
		else
		{
			// Only a storage reference has no usable declared type: it is one word, its slot handle.
			solAssert(!wtypeAs<awst::ARC4StaticArray>(type) && !wtypeAs<awst::ARC4Struct>(type),
				"aggregate calldata parameter without a usable declared type: " + name);
			offset += 32;
		}
	}
	uint64_t least = 0;
	if (_transactionInput && _types.profile().contractAbi == ContractAbi::Evm)
		_out.push_back(awst::makeAssignmentStatement(CalldataLocals::blob(_loc), evmMessageData(_types, _loc), _loc));
	else
	{
		// An ARC-4 route matched the 4-byte selector; an internal frame's may be any length.
		least = buildSyntheticCalldataBlob(_types, _params, _solTypes, _routes, _out, _loc);
		if (least && _transactionInput) least += 4;
	}
	bool const narrow = _types.program().narrowCalldata;
	for (auto const& [name, type]: _params)
	{
		auto const* solType = calldataSolType(_solTypes, name);
		if (!solType || !solType->dataStoredIn(solidity::frontend::DataLocation::CallData)) continue;
		uint64_t const headPos = headOffsets.at(name);
		_out.push_back(awst::makeAssignmentStatement(
			CalldataLocals::offset(name, _loc, narrow),
			solType->isDynamicallyEncoded() ? calldataDynOffset(headPos, solType, narrow, _loc)
				: awst::makeIntegerConstant(std::to_string(headPos), _loc, CalldataLocals::coordinateType(narrow)), _loc));
		// Only a dynamic calldata array has a length stack item.
		for (auto const& [part, partType]: solType->stackItems())
			if (part == "length")
				_out.push_back(awst::makeAssignmentStatement(
					CalldataLocals::length(name, _loc, narrow),
					calldataDynLength(headPos, narrow, _loc), _loc));
		_out.push_back(awst::makeAssignmentStatement(
			CalldataLocals::data(name, _loc),
			CalldataLocals::blob(_loc), _loc));
	}
	return least;
}

} // namespace puyasol::builder
