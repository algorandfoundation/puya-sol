/// @file SolIntrinsicAccess.cpp
/// msg.sender, block.timestamp, block.prevrandao, block.difficulty, etc.
/// Resolved solc MagicType/member pairs select the environment lowering.

#include "builder/ast/SolMemberAccess.h"
#include "builder/types/CalldataLocals.h"
#include "builder/avm/ExecutionContext.h"
#include "builder/solc/SourceAnalysis.h"
#include "builder/router/RouterConditions.h"
#include "builder/avm/EvmFeaturePolicy.h"
#include "builder/abi/SelectorSemantics.h"
#include "builder/abi/ByteSlice.h"
#include "builder/router/SelectorRouter.h"
#include <libsolutil/CommonData.h>
#include <stdexcept>
#include "builder/types/TypeMapper.h"
#include "builder/solc/SolcTypes.h"
#include <algorithm>
#include <cctype>
#include <vector>

namespace puyasol::builder
{

namespace
{

std::shared_ptr<awst::Expression> buildMsgData(
	ContractContext& ctx, Context& scope, awst::SourceLocation const& loc)
{
	if (scope.isInConstructor()) return awst::makeBytesConstant({}, loc);
	auto data = [&]() -> std::shared_ptr<awst::Expression> {
		if (ctx.typeMapper.profile().contractAbi == builder::ContractAbi::Evm)
		{
			if (scope.function && scope.function->hasCalldataFrame)
				return CalldataLocals::blob(loc);
			return builder::evmMessageData(ctx.typeMapper, loc);
		}
		return builder::arc4MessageData(ctx.typeMapper, loc,
			builder::SelectorSemantics::runtimeSelector(ctx, awst::makeAppArg(0, loc), loc));
	};
	// Code the constructor reaches: no calldata while it runs (not __postInit's).
	if (!ctx.typeMapper.analysis().constructorReadsMessageData(ctx.currentContract.id()))
		return data();
	return awst::makeConditional(builder::ExecutionContext::underConstruction(ctx.typeMapper, loc),
		awst::makeBytesConstant({}, loc), data(), awst::WType::bytesType(), loc);
}

std::shared_ptr<awst::Expression> buildMsgSig(
	ContractContext& ctx, Context& scope, awst::SourceLocation const& loc)
{
	// solc: the first four calldata bytes, right-zero-padded. Constructors
	// have no calldata; empty/short fallback inputs are valid.
	auto data = buildMsgData(ctx, scope, loc);
	return awst::makeReinterpretCast(builder::readPaddedBytes(ctx.typeMapper, std::move(data),
		awst::makeZero(loc), awst::makeIntegerConstant(4, loc), loc),
		ctx.typeMapper.createType<awst::BytesWType>(4), loc);
}

struct MemberEntry
{
	solidity::frontend::MagicType::Kind kind;
	char const* member;
	std::shared_ptr<awst::Expression> (*fn)(ContractContext&, Context&, awst::SourceLocation const&);
};

using MagicKind = solidity::frontend::MagicType::Kind;
using C = ContractContext&;
using S = Context&;
using L = awst::SourceLocation const&;
using E = std::shared_ptr<awst::Expression>;
/// The members that read an environment value the Yul builtin of the same opcode reads too (buildEnvironment).
struct EnvironmentMember
{
	solidity::frontend::MagicType::Kind kind;
	char const* member;
	EvmEnvironment value;
};
constexpr EnvironmentMember kEnvironmentMembers[] = {
	{MagicKind::Message, "sender", EvmEnvironment::Caller},
	{MagicKind::Message, "value", EvmEnvironment::CallValue},
	{MagicKind::Block, "chainid", EvmEnvironment::ChainId},
	{MagicKind::Block, "number", EvmEnvironment::Number},
	{MagicKind::Block, "timestamp", EvmEnvironment::Timestamp},
	{MagicKind::Block, "basefee", EvmEnvironment::BaseFee},
	{MagicKind::Block, "blobbasefee", EvmEnvironment::BlobBaseFee},
	{MagicKind::Block, "gaslimit", EvmEnvironment::GasLimit},
	{MagicKind::Block, "prevrandao", EvmEnvironment::Prevrandao},
	{MagicKind::Block, "difficulty", EvmEnvironment::Difficulty},
	{MagicKind::Block, "coinbase", EvmEnvironment::Coinbase},
	{MagicKind::Transaction, "gasprice", EvmEnvironment::GasPrice},
	{MagicKind::Transaction, "origin", EvmEnvironment::Origin},
	{MagicKind::Block, "slotnum", EvmEnvironment::SlotNum},
};

constexpr MemberEntry kIntrinsicMembers[] = {
	{MagicKind::Message, "sig", buildMsgSig},
	{MagicKind::Message, "data", buildMsgData},
};

} // anonymous namespace

std::shared_ptr<awst::Expression> SolMemberAccess::lowerIntrinsic()
{
	auto const* magic = typeAs<solidity::frontend::MagicType>(baseExpression().annotation().type);
	if (!magic) throw std::logic_error("Intrinsic receiver has no solc MagicType");
	for (auto const& entry: kEnvironmentMembers)
		if (magic->kind() == entry.kind && memberName() == entry.member)
		{
			// A uint64 is widened to the member's 256 bits.
			auto value = buildEnvironment(entry.value, m_ctx.typeMapper, m_loc);
			return value->wtype == awst::WType::uint64Type() ? awst::makeUInt64ToBiguint(std::move(value), m_loc) : value;
		}
	for (auto const& entry: kIntrinsicMembers)
		if (magic->kind() == entry.kind && memberName() == entry.member)
			return entry.fn(m_ctx, m_scope, m_loc);
	throw std::logic_error("Unsupported solc intrinsic member");
}

} // namespace puyasol::builder
