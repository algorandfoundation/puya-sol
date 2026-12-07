/// @file DataOps.cpp
/// Data operations: calldataload, constant word resolution, keccak256, log,
/// returndatacopy and revert.

#include "builder/yul/AssemblyBuilder.h"
#include "builder/types/CalldataLocals.h"
#include "builder/abi/ByteSlice.h"
#include "builder/calls/ApplicationCall.h"
#include "builder/solc/SolcFacts.h"
#include "builder/solc/PreparedAssembly.h"
#include "awst/NameGen.h"
#include "AvmLimits.h"
#include "Logger.h"
#include <libsolutil/Keccak256.h>

#include <limits>
// yul nodes BY VALUE (the AST aliases are std::variant, which needs
// complete types). Kept out of AssemblyBuilder.h so only the TUs that
// actually instantiate them pay the ~223k lines.
#include <libyul/AST.h>
#include <libyul/Dialect.h>
// solc AST nodes used completely (dynamic_cast / member access); the hub
// headers only forward-declare them.
#include <libsolidity/ast/AST.h>

namespace puyasol::builder
{

std::shared_ptr<awst::Expression> AssemblyBuilder::handleCalldataload(
	std::vector<std::shared_ptr<awst::Expression>> const& _args,
	awst::SourceLocation const& _loc
)
{
	// A block that reads calldata runs in a calldata frame, and every load reads
	// the synthetic EVM-calldata view. That includes constant offsets: a constant
	// can point into a dynamic tail, and the head word of a dynamically encoded
	// parameter is its offset rather than its decoded value.
	solAssert(m_frame.useSyntheticCalldata, "calldataload outside a calldata frame");
	// A word inside the blob's least length needs no bounds or padding.
	if (auto offset = awst::uint64Literal(_args[0].get());
		offset && m_frame.calldataMinBytes >= 32 && *offset <= m_frame.calldataMinBytes - 32)
		return awst::makeAsBiguint(
			awst::makeExtract(CalldataLocals::blob(_loc), static_cast<int>(*offset), 32, _loc), _loc);
	return calldataWord(m_typeMapper, CalldataLocals::blob(_loc), ensureBiguint(_args[0], _loc), _loc);
}

std::optional<std::string> AssemblyBuilder::resolveConstantYulWord(
	solidity::yul::Expression const& _expr)
{
	auto const* dialect = m_context->assembly->dialect;
	if (!dialect) return std::nullopt;
	return SolcFacts::yulConstantValue(_expr, *dialect,
		[this](solidity::yul::Identifier const& id) -> std::optional<std::string> {
			auto name = resolveVarRef(id);
			if (auto it = m_context->bindings.constants.find(name); it != m_context->bindings.constants.end())
				return it->second;
			if (auto it = m_frame.localConstants.find(name); it != m_frame.localConstants.end())
				return it->second;
			return std::nullopt;
		});
}

std::shared_ptr<awst::Expression> AssemblyBuilder::handleKeccak256(
	std::vector<std::shared_ptr<awst::Expression>> const& _args,
	awst::SourceLocation const& _loc
)
{

	auto length = awst::uint64Literal(_args[1].get());

	auto offset = awst::uint64Literal(_args[0].get());

	// COMPILE-TIME keccak over known memory content: `mstore(0, <const>);
	// keccak256(0, 0x20)` is solc's slot-derivation idiom (array data slots).
	// handleMstore records constant stores in m_frame.memWords;
	// hash the known 32-byte word HERE (zero opcodes), preserving the full
	// derived slot without paying for a runtime hash.
	if (offset && length && *length == 32)
	{
		auto memIt = m_frame.memWords.find(*offset);
		if (auto const* known = memIt != m_frame.memWords.end() ? std::get_if<uint64_t>(&memIt->second) : nullptr)
		{
			solidity::bytes word(32, 0);
			uint64_t v = *known;
			for (int i = 0; i < 8; ++i)
				word[31 - i] = static_cast<uint8_t>(v >> (8 * i));
			auto k = solidity::u256(solidity::util::keccak256(word));
			return awst::makeIntegerConstant(k.str(), _loc, awst::WType::biguintType());
		}
	}

	// Memory and calldata offsets have no shared provenance. Hash the actual
	// bounded range, preserving the full word until checked narrowing.
	return awst::makeAsBiguint(awst::makeKeccak256(
		readMemRangeDyn(_args[0], _args[1], _loc, m_frame.pendingStatements), _loc), _loc);
}

void AssemblyBuilder::handleLog(
	std::vector<std::shared_ptr<awst::Expression>> const& _args,
	int _numTopics,
	awst::SourceLocation const& _loc,
	std::vector<std::shared_ptr<awst::Statement>>& _out
)
{
	// AVM logs flatten the EVM topics (32 bytes each), then the memory data.
	// Reuse the checked range reader, including zero-length/large-offset rules.
	auto lenConst = awst::uint64Literal(_args[1].get());
	if (lenConst && *lenConst > static_cast<uint64_t>(avm::maxLogSize - 32 * _numTopics))
	{
		Logger::instance().error("log" + std::to_string(_numTopics)
			+ " topics and data exceed the AVM " + std::to_string(avm::maxLogSize) + "-byte log limit", _loc);
		return;
	}
	// Topics first (EVM order), each 32 bytes.
	std::shared_ptr<awst::Expression> logBytes;
	for (int i = 0; i < _numTopics; ++i)
	{
		auto topic = padTo32Bytes(ensureBiguint(_args[2 + i], _loc), _loc);
		logBytes = logBytes ? awst::makeConcat(std::move(logBytes), std::move(topic), _loc)
			: std::move(topic);
	}

	// Then the data slice memory[offset : offset+length].
	if (!lenConst || *lenConst > 0)
	{
		auto data = lenConst
			? EvmMemoryAccess::readMemRangeDirect(m_typeMapper, offsetToUint64(_args[0], _loc), static_cast<int>(*lenConst), _loc)
			: readMemRangeDyn(_args[0], _args[1], _loc, _out);
		logBytes = logBytes ? awst::makeConcat(std::move(logBytes), std::move(data), _loc)
			: std::move(data);
	}

	if (!logBytes) // log0(_, 0): empty log
		logBytes = awst::makeBytesConstant({}, _loc);

	drainPendingStatements(_out);
	_out.push_back(awst::makeLogStatement(std::move(logBytes), _loc));
}

void AssemblyBuilder::emitReturndatacopy(
	std::vector<std::shared_ptr<awst::Expression>> const& _args,
	awst::SourceLocation const& _loc,
	std::vector<std::shared_ptr<awst::Statement>>& _out
)
{
	// Copy size bytes of returndata[offset..] into memory at destOffset.
	// extract3 reverts on OOB, matching EVM returndatacopy semantics.
	// ApplicationCall::returnData strips the ARC4 return prefix so offsets index the
	// EVM-shaped payload, consistent with returndatasize().
	auto destOff = _args[0];
	auto srcOff = offsetToUint64(_args[1], _loc);
	auto size = offsetToUint64(_args[2], _loc);

	auto slice = awst::makeExtract3(ApplicationCall::returnData(m_typeMapper, _loc), std::move(srcOff), std::move(size), _loc);
	// writeMemRangeDyn is length-driven (writes len(slice) bytes), so it
	// handles page crossings and the bounds assert for the full slice.
	writeMemRangeDyn(std::move(destOff), std::move(slice), _loc, _out);
}

void AssemblyBuilder::handleRevert(
	std::vector<std::shared_ptr<awst::Expression>> const& _args,
	awst::SourceLocation const& _loc,
	std::vector<std::shared_ptr<awst::Statement>>& _out
)
{
	// revert(off, len): EVM returns memory[off..off+len) as the revert data.
	// Lower as log(payload) + assert(false) — the project's revert-data
	// convention (the harness reads the failing txn's last log via simulate).
	// `revert(0, 0)` keeps the bare assert (empty revert data).
	auto const* lenC = dynamic_cast<awst::IntegerConstant const*>(_args[1].get());
	bool constZeroLen = lenC && lenC->value == "0";
	// AVM caps logs at 1024 bytes: an oversize constant payload can't be
	// delivered, so it is a compile error.
	auto const lenValue = awst::uint64Literal(lenC);
	bool constOversize = lenC && !constZeroLen && (!lenValue || *lenValue > avm::maxLogSize);
	if (constOversize)
		Logger::instance().error("revert data longer than 1024 bytes cannot be delivered: AVM caps a log at 1024 bytes", _loc);
	if (!constZeroLen && !constOversize)
	{

		auto payload = readMemRangeDyn(_args[0], _args[1], _loc, _out);
		_out.push_back(awst::makeLogStatement(std::move(payload), _loc));
	}
	// Non-explicit: the LOG carries the user-visible contract; the assert is
	// plumbing puya's TEAL passes may strip when unreachable (removing an
	// explicit one is a puya error).
	auto failAssert = awst::makeAssert(awst::makeFalse(_loc), _loc, "revert");
	failAssert->isExplicit = false;
	_out.push_back(awst::makeExpressionStatement(std::move(failAssert), _loc));
	// Mark halted: assert(false) is unconditional; a statement appended after it
	// would be unreachable — puya's IR validator rejects it.
	m_frame.haltEmitted = true;
}

} // namespace puyasol::builder
