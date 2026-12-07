/// @file MemoryOps.cpp
/// Memory operations over the shared scratch arena, which models EVM memory.

#include "builder/yul/AssemblyBuilder.h"
#include "builder/avm/ExecutionContext.h"
#include "builder/avm/BuildArtifacts.h"
#include "builder/solc/SourceAnalysis.h"
#include "builder/abi/EvmAbiDecode.h"
#include "builder/abi/EvmValueCodec.h"
#include "builder/types/TypeCoercion.h"
#include "builder/calls/ApplicationCall.h"
#include "builder/router/RouterConditions.h"
#include "awst/NameGen.h"
#include "builder/types/Arc4Defaults.h"
#include "builder/solc/SolcTypes.h"
#include "Logger.h"

#include <libsolidity/ast/AST.h>

// yul nodes BY VALUE (the AST aliases are std::variant, which needs
// complete types). Kept out of AssemblyBuilder.h so only the TUs that
// actually instantiate them pay the ~223k lines.
#include <libyul/AST.h>
#include <libyul/Dialect.h>

namespace puyasol::builder
{

std::shared_ptr<awst::Expression> AssemblyBuilder::handleMload(
	std::vector<std::shared_ptr<awst::Expression>> const& _args,
	awst::SourceLocation const& _loc
)
{

	// The word last stored at this constant offset, while no write could reach it.
	if (auto offset = awst::uint64Literal(_args[0].get()))
		if (auto it = m_frame.memWords.find(*offset); it != m_frame.memWords.end())
			if (auto const* temp = std::get_if<std::string>(&it->second))
				return awst::makeAsBiguint(awst::makeVarExpression(*temp, awst::WType::bytesType(), _loc), _loc);
	// Memory and calldata are separate address spaces, even at equal offsets.
	return awst::makeAsBiguint(readMemWordDyn(_args[0], _loc), _loc);
}

// ── Multi-slot memory word access ───────────────────────────────────────────
// EVM memory spans the session-configured scratch slots, each
// SLOT_SIZE (4096) bytes. Offset → (page = off/SLOT_SIZE, sub = off%SLOT_SIZE).
// All pages read/write directly to scratch.
// A word at a multiple of 32 lies in one page (SLOT_SIZE % 32 == 0); any other word may straddle two and is
// stitched/split across them. Only a literal offset is accessed inline: nothing is inferred from how any other
// offset was computed, and it goes through the shared reader or writer, which handle both cases.

std::shared_ptr<awst::Expression> AssemblyBuilder::readMemWordDyn(
	std::shared_ptr<awst::Expression> _offset, awst::SourceLocation const& _loc)
{
	auto off = offsetToUint64(std::move(_offset), _loc);
	// Materialize once: offset appears in the bounds-assert + slot/sub (~3 refs);
	// a side-effecting mload(q) would otherwise re-run each time (makeEvalOnce =
	// OperandPlan primitive; a var/constant offset is duplicated as-is).
	off = awst::makeEvalOnce(std::move(off), _loc);
	// ONE path for every slot. Direct selects the inline access or shared
	// checked reader.
	return EvmMemoryAccess::readMemWordDirect(m_typeMapper, std::move(off), _loc, /*_unaligned=*/true);
}

void AssemblyBuilder::writeMemWordDyn(
	std::shared_ptr<awst::Expression> _offset, std::shared_ptr<awst::Expression> _value32,
	awst::SourceLocation const& _loc, std::vector<std::shared_ptr<awst::Statement>>& _out)
{
	// ONE path for every slot (see readMemWordDyn). writeMemWordDirect materialises slot+value and bounds-asserts; only the
	// offset needs pinning here so its side effects run once across the
	// assert + slot + sub references.
	auto const offset = awst::Local::fresh("__mem_dyn_off_", "MemoryOps.dynamicOffset", awst::WType::uint64Type());
	auto offVal = offsetToUint64(std::move(_offset), _loc);
	_out.push_back(awst::makeAssignmentStatement(offset.at(_loc), std::move(offVal), _loc));
	EvmMemoryAccess::writeMemWordDirect(m_typeMapper, offset.at(_loc), std::move(_value32), _loc, _out, /*_unaligned=*/true);
}

void AssemblyBuilder::handleMstore(
	std::vector<std::shared_ptr<awst::Expression>> const& _args,
	awst::SourceLocation const& _loc,
	std::vector<std::shared_ptr<awst::Statement>>& _out
)
{

	// A word store at a constant offset drops the tracked words it overlaps;
	// at an unknown offset, all of them (control flow already uses this barrier).
	auto constOffset = awst::uint64Literal(_args[0].get());
	auto storedVal = awst::uint64Literal(_args[1].get());
	if (!constOffset) m_frame.memWords.clear();
	else
	{
		auto overlaps = [&](uint64_t at) { return at + 32 > *constOffset && *constOffset + 32 > at; };
		std::erase_if(m_frame.memWords, [&](auto const& entry) { return overlaps(entry.first); });
	}
	if (constOffset && storedVal)
		m_frame.memWords[*constOffset] = *storedVal;

	auto padded = padTo32Bytes(ensureBiguint(_args[1], _loc), _loc);

	if (constOffset)
	{
		if (!storedVal)
		{
			auto name = awst::NameGen::local("__mem_word_", "MemoryOps.forwardedWord");
			_out.push_back(awst::makeAssignmentStatement(
				awst::makeVarExpression(name, awst::WType::bytesType(), _loc), std::move(padded), _loc));
			m_frame.memWords[*constOffset] = name;
			padded = awst::makeVarExpression(name, awst::WType::bytesType(), _loc);
		}
		EvmMemoryAccess::writeMemWordDirect(m_typeMapper, awst::makeIntegerConstant(*constOffset, _loc), std::move(padded), _loc, _out);
		return;
	}
	writeMemWordDyn(_args[0], std::move(padded), _loc, _out);
}

void AssemblyBuilder::handleMstore8(
	std::vector<std::shared_ptr<awst::Expression>> const& _args,
	awst::SourceLocation const& _loc,
	std::vector<std::shared_ptr<awst::Statement>>& _out
)
{
	auto padded = padTo32Bytes(ensureBiguint(_args[1], _loc), _loc);
	EvmMemoryAccess::writeMemByteDirect(m_typeMapper, offsetToUint64(_args[0], _loc),
		awst::makeExtract(std::move(padded), 31, 1, _loc), _loc, _out);
}

void AssemblyBuilder::handleReturn(
	std::vector<std::shared_ptr<awst::Expression>> const& _args,
	awst::SourceLocation const& _loc,
	std::vector<std::shared_ptr<awst::Statement>>& _out
)
{

	auto const size = awst::uint64Literal(_args[1].get());
	auto const* frameType = m_frame.returnType;
	if (m_frame.returnWirePlan)
	{
		std::vector<awst::WType const*> types;
		for (auto const& item: *m_frame.returnWirePlan) types.push_back(item.wireType);
		if (!types.empty()) frameType = types.size() == 1 ? types.front()
			: m_typeMapper.createType<awst::WTuple>(std::move(types));
	}
	auto rawReturn = [&](auto& out) {
		auto bytes = size && *size == 0 ? std::shared_ptr<awst::Expression>(awst::makeBytesConstant({}, _loc))
			: readMemRangeDyn(_args[0], _args[1], _loc, out);
		ApplicationCall::returnRaw(m_typeMapper, std::move(bytes), _loc, out);
		m_frame.haltEmitted = true;
	};
	// A public library call ends and its caller goes on: without results the subroutine
	// returns; with results the region is decoded below, and one too short fails as the
	// caller's decoding of the returned bytes does.
	bool const libraryCall = m_frame.frameIsLibraryCall;
	if (libraryCall && (!frameType || frameType == awst::WType::voidType()))
	{
		_out.push_back(awst::makeReturnStatement(nullptr, _loc));
		m_frame.haltEmitted = true;
		return;
	}
	if (!size && !libraryCall)
	{
		auto empty = awst::makeBlock(_loc);
		ApplicationCall::returnRaw(m_typeMapper, awst::makeBytesConstant({}, _loc), _loc, empty->body);
		// A comparison as the size (`return(p, lt(a, b))`) is a bool: no bytes when it is false.
		auto isEmpty = _args[1]->wtype == awst::WType::boolType()
			? std::shared_ptr<awst::Expression>(awst::makeNot(_args[1], _loc))
			: awst::makeNumericCompare(_args[1], awst::NumericComparison::Eq,
				awst::makeZero(_loc, _args[1]->wtype), _loc);
		_out.push_back(awst::makeIfElse(std::move(isEmpty), std::move(empty), nullptr, _loc));
	}
	// EVM return bytes bypass the declaration's ABI. The ARC4 facade answers
	// as the executing method; an empty exit is never a fabricated default value.
	if (m_frame.frameIsProgram)
	{
		if (m_typeMapper.profile().contractAbi == ContractAbi::Evm || (size && *size == 0)) rawReturn(_out);
		else emitEntryHalts(_args, _loc, _out);
		return;
	}
	if (!libraryCall && ((size && *size == 0) || !frameType || frameType == awst::WType::voidType()))
		return rawReturn(_out);

	// This frame only (its own route, or a public library function). A runtime
	// return region is standard EVM ABI. Decode it through the same
	// recursive type-directed codec used by abi.decode: solc supplies every
	// head stride/dynamic fact, so bytes32[], narrow arrays, nested arrays,
	// structs, and tuples do not need separate assembly-return branches.
	if (m_frame.returnSolTypes.empty() || !m_frame.returnType
		|| !canRoundTripEvmAbi(m_frame.returnSolTypes)
		|| (m_frame.returnSolTypes.size() == 1
			? m_frame.returnType->kind() == awst::WTypeKind::WTuple
			: (!wtypeAs<awst::WTuple>(m_frame.returnType)
				|| static_cast<awst::WTuple const*>(m_frame.returnType)->types().size()
					!= m_frame.returnSolTypes.size())))
	{
		if (!libraryCall) return rawReturn(_out);
		Logger::instance().error("Yul return in a public library function whose results cannot be decoded "
			"from the returned bytes (a storage reference has no ABI form)", _loc);
		m_frame.haltEmitted = true;
		return;
	}
	// Its own route with the body under a modifier (the halt plan keeps the route for it): a return from this
	// frame would go on in the modifier's link, so the call ends here, answering as the route.
	if (!m_frame.haltEntries.empty()) return emitEntryHalts(_args, _loc, _out);
	auto region = readMemRangeDyn(_args[0], _args[1], _loc, _out);
	auto returnValue = decodeEvmAbi(
		m_typeMapper, std::move(region), m_frame.returnSolTypes,
		m_frame.returnType, _loc, _out);
	if (m_frame.returnSolTypes.size() == 1
		&& returnValue && returnValue->wtype != m_frame.returnType)
	{
		auto const* solType = m_frame.returnSolTypes[0];
		auto kind = m_frame.returnType->kind();
		if (kind == awst::WTypeKind::ARC4Struct
			|| kind == awst::WTypeKind::ARC4StaticArray
			|| kind == awst::WTypeKind::ARC4DynamicArray)
			returnValue = valueToArc4(solType,
				std::move(returnValue), m_frame.returnType, _loc);
		else if (m_frame.returnType == awst::WType::biguintType())
			returnValue = awst::makeAsBiguint(valueToEvmWord(
				m_typeMapper, solType, std::move(returnValue), _loc), _loc);
		else
			returnValue = TypeCoercion::coerceForAssignment(
				std::move(returnValue), m_frame.returnType, _loc);
	}

	if (m_frame.returnWirePlan && returnValue)
	{
		std::vector<std::shared_ptr<awst::Statement>> prepend;
		returnValue = encodeReturnValue(
			m_typeMapper, std::move(returnValue), *m_frame.returnWirePlan, _loc, prepend, m_frame.returnAsmWrap);
		awst::appendAll(_out, prepend);
	}
	_out.push_back(awst::makeReturnStatement(std::move(returnValue), _loc));
	m_frame.haltEmitted = true; // frame ends here (see the void arm)
}

void AssemblyBuilder::emitEntryHalts(
	std::vector<std::shared_ptr<awst::Expression>> const& _args,
	awst::SourceLocation const& _loc,
	std::vector<std::shared_ptr<awst::Statement>>& _out)
{
	// EVM return() ends the transaction wherever the frame was reached from;
	// the bytes are the EXECUTING method's return data. Decode them as that
	// entry's returns and exit as its router would. An entry without results,
	// and another route (fallback, receive, EVM-calldata arm), gets the raw
	// bytes, as a return in the entry's own body does.
	auto region = awst::makePinned(_out, "__halt_region_", "MemoryOps.entryHalt",
		readMemRangeDyn(_args[0], _args[1], _loc, _out), _loc);
	auto raw = [&] {
		auto block = awst::makeBlock(_loc);
		ApplicationCall::returnRaw(m_typeMapper, region, _loc, block->body);
		return block;
	};
	std::shared_ptr<awst::Block> chain = raw();
	for (auto it = m_frame.haltEntries.rbegin(); it != m_frame.haltEntries.rend(); ++it)
	{
		auto const& [selector, entry] = *it;
		std::vector<solidity::frontend::Type const*> returns;
		for (auto const& parameter: entry->returnParameters()) returns.push_back(parameter->type());
		auto const& plan = m_typeMapper.functionReturnPlan(*entry);
		auto arm = awst::makeBlock(_loc);
		if (returns.empty()) arm = raw();
		else
		{
			auto value = decodeEvmAbi(m_typeMapper, region, returns, plan.nativeType, _loc, arm->body);
			value = encodeReturnValue(m_typeMapper, std::move(value), plan.elements, _loc, arm->body);
			if (!isArc4EncodedType(value->wtype))
			{
				auto* arc4Type = m_typeMapper.mapToARC4Type(value->wtype ? value->wtype : plan.wireType);
				if (arc4Type && value->wtype != arc4Type)
					value = awst::makeARC4Encode(std::move(value), arc4Type, _loc);
			}
			ApplicationCall::returnRaw(m_typeMapper, awst::makeAsBytes(std::move(value), _loc), _loc, arm->body);
		}
		auto next = awst::makeBlock(_loc);
		next->body.push_back(awst::makeIfElse(awst::makeBytesComparison(awst::makeAppArg(0, _loc),
			awst::EqualityComparison::Eq, selector, _loc), std::move(arm), std::move(chain), _loc));
		chain = std::move(next);
	}
	if (m_frame.haltBare && !m_frame.haltEntries.empty())
	{
		// receive/fallback may run without ApplicationArgs[0].
		auto guarded = awst::makeBlock(_loc);
		guarded->body.push_back(awst::makeIfElse(appArgCountIs(0, _loc), raw(), std::move(chain), _loc));
		chain = std::move(guarded);
	}
	for (auto& statement: chain->body) _out.push_back(std::move(statement));
	m_frame.haltEmitted = true;
}

} // namespace puyasol::builder
