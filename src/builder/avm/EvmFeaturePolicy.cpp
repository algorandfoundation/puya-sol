#include "builder/avm/EvmFeaturePolicy.h"
#include "builder/solc/SolcFacts.h"
#include "builder/avm/ExecutionContext.h"
#include "awst/Node.h"
#include "builder/avm/BuildArtifacts.h"
#include "builder/types/TypeMapper.h"
#include "builder/avm/XchainAccounts.h"
#include "AvmLimits.h"

#include "Logger.h"

#include <algorithm>
#include <stdexcept>
#include <libsolutil/CommonData.h>
#include <array>
#include <string>

namespace puyasol::builder
{

std::shared_ptr<awst::Expression> buildMessageSender(TypeMapper& types, awst::SourceLocation const& loc)
{
	auto const* account = awst::WType::accountType();
	auto value = ExecutionContext::messageSender(types, loc);
	if (types.profile().addressWidth() != AddressWidth::Evm160) return value;
	// The caller's 160-bit identity, never a cut account: an owner claim (the note, XchainAccounts.h) names E; a
	// caller whose high 12 bytes are zero (an application's address, bzero24 ++ id) is one already; any other caller
	// is an Algorand account with no 160-bit form, and the read reverts. The program's first statement has verified a
	// present claim (claimCheck), so the read takes E from the note.
	// A root helper works in contract, library and Yul subroutines alike.
	auto id = outlinedHelper(types.artifacts(), "environment:msg.sender",
		[] { return std::string("__puyasol_evm_sender"); }, {}, account, false, loc, [&](awst::Block& body) {
			if (types.profile().xchainAccounts)
				body.body.push_back(awst::makeIfElse(claimPresent(loc), awst::makeBlock(loc, {awst::makeReturnStatement(
					awst::makeAsAccount(awst::makeLeftPad(claimedOwner(loc), 12, loc), loc), loc)}), nullptr, loc));
			auto caller = awst::makeVarExpression("caller", awst::WType::bytesType(), loc);
			body.body.push_back(awst::makeAssignmentStatement(caller, awst::makeAsBytes(std::move(value), loc), loc));
			body.body.push_back(awst::makeAssertStatement(awst::makeBytesComparison(awst::makeExtract(caller, 0, 12, loc),
				awst::EqualityComparison::Eq, awst::makeBzero(12, loc), loc), loc,
				"msg.sender: the caller is an Algorand account with no 160-bit identity; call through its xchain "
				"account with the owner claim in the note"));
			body.body.push_back(awst::makeReturnStatement(awst::makeAsAccount(caller, loc), loc));
		});
	return awst::makeSubroutineCall(awst::SubroutineID{id}, account, loc);
}

namespace
{

using F = EvmFeatureFidelity;
// A literal macro so block.difficulty's row can extend it and both rows stay constexpr literals.
#define PUYASOL_SEED_TEXT \
	"uses the Algorand seed of round FirstValid - 1; " \
	"known in advance and caller-selectable, not secure randomness or EVM prevrandao"
constexpr std::string_view kSeed = PUYASOL_SEED_TEXT;
constexpr std::string_view kBytecode =
	"EVM bytecode does not describe the deployed AVM application; its "
	"consumers (CREATE2 address derivation, code hashing) would compute "
	"values that correspond to nothing on chain";

/// One row per EvmFeature, in enum order. `allow` is the --allow-divergence
/// token (empty: not eligible).
struct FeatureRow
{
	EvmFeature feature;
	EvmFeatureFidelity fidelity;
	std::string_view name;
	std::string_view explanation;
	std::string_view allow;
};

constexpr FeatureRow kFeatures[] = {
	{EvmFeature::BlockChainId, F::AvmAdaptation, "block.chainid",
		"uses the Algorand GenesisHash interpreted as a uint256 network identity; "
		"set --evm-chain-id for an EVM-compatible numeric domain", "block-chainid"},
	{EvmFeature::BlockDifficulty, F::AvmAdaptation, "block.difficulty",
		"post-Paris EVM defines difficulty as prevrandao (same opcode); " PUYASOL_SEED_TEXT,
		"block-difficulty"},
	{EvmFeature::BlockBaseFee, F::AvmAdaptation, "block.basefee",
		"returns zero because AVM has no EIP-1559 base fee", "block-basefee"},
	{EvmFeature::BlockBlobBaseFee, F::AvmAdaptation, "block.blobbasefee",
		"returns zero because AVM has no blob fee market", "block-blobbasefee"},
	{EvmFeature::BlockGasLimit, F::AvmAdaptation, "block.gaslimit",
		"uses the group's total pooled app-call opcode budget "
		"(GroupSize x 700) — constant within an execution like EVM's "
		"block-level value; set --evm-block-gas-limit for an exact "
		"EVM number", "block-gaslimit"},
	{EvmFeature::BlockPrevrandao, F::AvmAdaptation, "block.prevrandao", kSeed, "block-prevrandao"},
	{EvmFeature::BlockCoinbase, F::AvmAdaptation, "block.coinbase",
		"returns the zero address because the AVM exposes no proposer for the "
		"current block (block BlkProposer reads only earlier ones); set --evm-coinbase "
		"for a fixed address", "block-coinbase"},
	{EvmFeature::TxOrigin, F::HardCompileError, "tx.origin",
		"AVM has no transaction-origin value distinct from msg.sender", {}},
	{EvmFeature::TxGasPrice, F::AvmAdaptation, "tx.gasprice",
		"uses txn Fee in microAlgos; AVM fees are not per-opcode gas prices", "tx-gasprice"},
	{EvmFeature::AddressBalance, F::AvmAdaptation, "address.balance",
		"returns microAlgos rather than wei; contract accounting must use AVM units",
		"address-balance-units"},
	{EvmFeature::MsgValue, F::AvmAdaptation, "msg.value",
		"is the grouped payment's microAlgos rather than wei; contract accounting must use AVM units",
		"msg-value-units"},
	{EvmFeature::GasLeft, F::AvmAdaptation, "gasleft()", "uses the current AVM OpcodeBudget", "gasleft"},
	{EvmFeature::BlobHash, F::HardCompileError, "blobhash()",
		"AVM has no blob transactions or versioned blob hashes", {}},
	{EvmFeature::BlockHash, F::HardCompileError, "blockhash()",
		"AVM exposes a recent block seed, not an EVM block hash", {}},
	{EvmFeature::BlockSlotNum, F::HardCompileError, "block.slotnum",
		"AVM has no beacon-chain slot number", {}},
	{EvmFeature::StaticCall, F::AvmAdaptation, "staticcall",
		"AVM does not enforce the EVM read-only guarantee; cross-contract "
		"static calls use ordinary inner application calls and may change state", "staticcall"},
	{EvmFeature::DelegateCall, F::HardRuntimeFailure, "address.delegatecall",
		"AVM has neither shared caller storage nor EVM delegate-call context (--delegate-calls emulates it, with the "
		"target built --delegatable)", "delegatecall"},
	{EvmFeature::LowLevelCallOutcome, F::AvmAdaptation, "low-level call result",
		"returns true only after a submitted AVM inner transaction succeeds; "
		"a rejected inner transaction aborts the outer call, so false is not catchable",
		"low-level-call-outcome"},
	{EvmFeature::TryCatch, F::AvmAdaptation, "try/catch",
		"drops catch clauses because a failed AVM inner transaction aborts the "
		"outer transaction and cannot be caught", "try-catch"},
	{EvmFeature::CallGas, F::AvmAdaptation, "call option gas",
		"the amount is evaluated and ignored: an inner call draws on the group's pooled opcode budget "
		"and cannot be limited, so a call the EVM would stop for lack of gas completes", "call-gas"},
	{EvmFeature::LibraryAddress, F::HardCompileError, "address(library)",
		"Solidity libraries are inlined as AVM subroutines and have no deployed "
		"application identity; fabricating address(0) would corrupt identity checks", {}},
	{EvmFeature::CreationCode, F::HardCompileError, "type(C).creationCode", kBytecode, {}},
	{EvmFeature::RuntimeCode, F::HardCompileError, "type(C).runtimeCode", kBytecode, {}},
	{EvmFeature::CreationHalt, F::HardCompileError, "Yul return/stop during contract creation",
		"this assembly can run while the contract is being created (in a constructor, a constructor "
		"modifier, a state-variable initializer or an internal function they call). On EVM, "
		"return(p, s) there ends creation and deploys memory [p, p+s) as the contract's code, and "
		"stop() deploys no code: the compiled contract is replaced. An AVM application's program is "
		"fixed by its create transaction and cannot come from the constructor", {}},
	{EvmFeature::LibraryFrameHalt, F::HardCompileError, "Yul return/stop inside a public library call",
		"a public library function runs in its own frame (a DELEGATECALL) on EVM, and return/stop end that "
		"frame: the caller goes on. Here the library function is a subroutine of its caller, which ends only "
		"for a halt in the function's own body; this one is in a function it calls internally, in a modifier, "
		"or in a public library function this program also runs by internal calls. --link-library runs the library "
		"in its own application, whose call the halt ends", {}},
	{EvmFeature::LibraryFrameMemory, F::HardCompileError, "Yul memory access inside a public library call",
		"a public library function runs by DELEGATECALL on EVM, in memory of its own: empty, with the free memory "
		"pointer at 0x80. Unlinked, it runs here as a subroutine in its caller's memory, where assembly that touches "
		"memory can give another result. So assembly in the function, in a function it calls or in a modifier is "
		"refused when it reads or writes memory (return and revert read what they return) or names a memory "
		"variable, whatever it does with the memory and whether or not it is marked memory-safe", {}},
};

constexpr bool rowsInEnumOrder()
{
	for (std::size_t i = 0; i < std::size(kFeatures); ++i)
		if (static_cast<std::size_t>(kFeatures[i].feature) != i) return false;
	return std::size(kFeatures) == static_cast<std::size_t>(EvmFeature::LibraryFrameMemory) + 1;
}
static_assert(rowsInEnumOrder(), "kFeatures must list every EvmFeature in enum order");

FeatureRow const& row(EvmFeature _feature) { return kFeatures[static_cast<std::size_t>(_feature)]; }

} // namespace

bool EvmFeaturePolicy::isAllowName(std::string_view _name)
{
	for (auto const& entry: kFeatures)
		if (!entry.allow.empty() && entry.allow == _name)
			return true;
	return false;
}

std::string EvmFeaturePolicy::allowedNames()
{
	std::string result;
	for (auto const& entry: kFeatures)
		if (!entry.allow.empty())
			result += (result.empty() ? "" : ", ") + std::string(entry.allow);
	return result;
}

void EvmFeaturePolicy::report(
	EvmFeature _feature,
	TargetProfile const& _profile,
	awst::SourceLocation const& _loc,
	std::string const& _remedy)
{
	auto const& entry = row(_feature);
	auto const allow = entry.allow;
	// Configured environment values override chainid, gaslimit and coinbase.
	auto fidelity = entry.fidelity;
	auto explanation = entry.explanation;
	auto configured = [&](bool _set, std::string_view _why) {
		if (_set) { fidelity = F::ConfiguredEnvironment; explanation = _why; }
	};
	configured(_feature == EvmFeature::BlockChainId && _profile.evmChainId, "uses the compile-time --evm-chain-id value");
	configured(_feature == EvmFeature::BlockGasLimit && _profile.evmBlockGasLimit, "uses the compile-time --evm-block-gas-limit value");
	configured(_feature == EvmFeature::BlockCoinbase && _profile.evmCoinbase, "uses the compile-time --evm-coinbase address");
	// Static-call write protection, msg.value units and the gas call option are accepted
	// divergences: warn without requiring an opt-in. StaticCall keeps its old CLI token valid.
	bool const needsOptIn = _feature != EvmFeature::StaticCall && _feature != EvmFeature::MsgValue
		&& _feature != EvmFeature::CallGas
		&& (fidelity == EvmFeatureFidelity::AvmAdaptation
			|| fidelity == EvmFeatureFidelity::HardRuntimeFailure);
	bool const explicitlyAllowed = needsOptIn && !allow.empty()
		&& _profile.allowedEvmDivergences.contains(std::string(allow));

	std::string message = "[";
	if (needsOptIn && !explicitlyAllowed)
		message += "unapproved EVM divergence";
	else switch (fidelity)
	{
	case EvmFeatureFidelity::AvmAdaptation: message += "allowed AVM adaptation"; break;
	case EvmFeatureFidelity::ConfiguredEnvironment: message += "configured EVM environment"; break;
	case EvmFeatureFidelity::HardCompileError: message += "unsupported EVM feature"; break;
	case EvmFeatureFidelity::HardRuntimeFailure: message += "allowed runtime-unsupported EVM feature"; break;
	}
	message += ": " + std::string(entry.name) + "] "
		+ std::string(explanation) + ".";
	if (!_remedy.empty()) message += " " + _remedy;
	// An accepted divergence warns until it is acknowledged; an acknowledged one goes to the compilation log only.
	bool const acknowledged = !allow.empty() && _profile.allowedEvmDivergences.contains(std::string(allow));
	if (needsOptIn && !explicitlyAllowed && !allow.empty())
		message += fidelity == EvmFeatureFidelity::HardRuntimeFailure
			? " Compilation is fail-closed; --allow-divergence " + std::string(allow)
				+ " compiles it anyway, and the program then fails when it reaches it."
			: " Compilation is fail-closed; pass --allow-divergence " + std::string(allow)
				+ " to acknowledge this behavior.";
	else if (explicitlyAllowed)
		message += " Explicitly enabled by --allow-divergence "
			+ std::string(allow) + ".";
	else if (!acknowledged && !allow.empty() && fidelity != EvmFeatureFidelity::HardCompileError)
		message += " --allow-divergence " + std::string(allow) + " acknowledges it.";

	if (fidelity == EvmFeatureFidelity::HardCompileError
		|| (needsOptIn && !explicitlyAllowed))
		Logger::instance().error(message, _loc);
	else if (acknowledged)
		Logger::instance().note(message, _loc);
	else
		Logger::instance().warning(message, _loc);
}

void EvmFeaturePolicy::warnOfEtherUnits(solidity::frontend::Expression const& _amount, awst::SourceLocation const& _loc)
{
	if (SolcFacts::hasEtherUnit(_amount))
		Logger::instance().warning("this amount is written in ether units, but a native amount on the AVM is in "
			"microAlgos: `1 ether` is 10^18 microAlgos", _loc);
}

std::shared_ptr<awst::Expression> buildBlockSeed(
	EvmFeature feature, TargetProfile const& profile, awst::SourceLocation const& loc)
{
	EvmFeaturePolicy::report(feature, profile, loc);
	// No guard. A transaction reads rounds up to FirstValid - 1 and never round 0, so one whose FirstValid is 0 or 1
	// has no round to read and fails here. Only a network's first thousand rounds accept such a transaction.
	return awst::makeAsBiguint(awst::makeBlock("BlkSeed",
		awst::makeUInt64BinOp(awst::makeTxn("FirstValid", awst::WType::uint64Type(), loc),
			awst::UInt64BinaryOperator::Sub, awst::makeOne(loc), loc),
		awst::WType::bytesType(), loc), loc);
}

std::shared_ptr<awst::Expression> buildChainId(TargetProfile const& profile, awst::SourceLocation const& loc)
{
	EvmFeaturePolicy::report(EvmFeature::BlockChainId, profile, loc);
	if (profile.evmChainId)
		return awst::makeIntegerConstant(*profile.evmChainId, loc, awst::WType::biguintType());
	return awst::makeAsBiguint(awst::makeGlobal("GenesisHash", awst::WType::bytesType(), loc), loc);
}

std::shared_ptr<awst::Expression> buildFeeZero(
	EvmFeature feature, TargetProfile const& profile, awst::SourceLocation const& loc)
{
	EvmFeaturePolicy::report(feature, profile, loc);
	return awst::makeZero(loc, awst::WType::biguintType());
}

std::shared_ptr<awst::Expression> buildGasLimit(TargetProfile const& profile, awst::SourceLocation const& loc)
{
	EvmFeaturePolicy::report(EvmFeature::BlockGasLimit, profile, loc);
	if (profile.evmBlockGasLimit)
		return awst::makeIntegerConstant(*profile.evmBlockGasLimit, loc, awst::WType::biguintType());
	return awst::makeUInt64BinOp(awst::makeGlobal("GroupSize", awst::WType::uint64Type(), loc),
		awst::UInt64BinaryOperator::Mult, awst::makeIntegerConstant(avm::maxAppProgramCost, loc), loc);
}

std::shared_ptr<awst::Expression> buildGasPrice(TargetProfile const& profile, awst::SourceLocation const& loc)
{
	EvmFeaturePolicy::report(EvmFeature::TxGasPrice, profile, loc);
	return awst::makeTxn("Fee", awst::WType::uint64Type(), loc);
}

std::shared_ptr<awst::Expression> buildCoinbase(TargetProfile const& profile, awst::SourceLocation const& loc)
{
	EvmFeaturePolicy::report(EvmFeature::BlockCoinbase, profile, loc);
	std::vector<uint8_t> value(32, 0);
	if (profile.evmCoinbase)
		std::copy(profile.evmCoinbase->begin(), profile.evmCoinbase->end(),
			value.end() - static_cast<std::ptrdiff_t>(profile.evmCoinbase->size()));
	warnKeylessAddress(profile, "block.coinbase (--evm-coinbase)", solidity::fromBigEndian<solidity::u256>(value), loc);
	return awst::makeAsAccount(awst::makeBytesConstant(std::move(value), loc), loc);
}

std::shared_ptr<awst::Expression> buildEnvironment(EvmEnvironment value, TypeMapper& types,
	awst::SourceLocation const& loc)
{
	auto const& profile = types.profile();
	auto const global = [&](char const* field) { return awst::makeGlobal(field, awst::WType::uint64Type(), loc); };
	switch (value)
	{
	case EvmEnvironment::Caller: return buildMessageSender(types, loc);
	// The preceding payment's amount when it pays this application.
	case EvmEnvironment::CallValue:
		EvmFeaturePolicy::report(EvmFeature::MsgValue, profile, loc);
		return ExecutionContext::callValue(types, loc);
	case EvmEnvironment::ChainId: return buildChainId(profile, loc);
	case EvmEnvironment::Number: return global("Round");
	case EvmEnvironment::Timestamp: return global("LatestTimestamp");
	case EvmEnvironment::BaseFee: return buildFeeZero(EvmFeature::BlockBaseFee, profile, loc);
	case EvmEnvironment::BlobBaseFee: return buildFeeZero(EvmFeature::BlockBlobBaseFee, profile, loc);
	case EvmEnvironment::GasLimit: return buildGasLimit(profile, loc);
	// EVM randomness is unavailable. The opted-in native seed is anchored to transaction validity, so
	// submission or simulation timing cannot invalidate it.
	case EvmEnvironment::Prevrandao: return buildBlockSeed(EvmFeature::BlockPrevrandao, profile, loc);
	case EvmEnvironment::Difficulty: return buildBlockSeed(EvmFeature::BlockDifficulty, profile, loc);
	case EvmEnvironment::Coinbase: return buildCoinbase(profile, loc);
	case EvmEnvironment::GasPrice: return buildGasPrice(profile, loc);
	// tx.origin and block.slotnum: compile errors; the values only keep the expression typed.
	case EvmEnvironment::Origin:
		EvmFeaturePolicy::report(EvmFeature::TxOrigin, profile, loc);
		return awst::makeTxn("Sender", awst::WType::accountType(), loc);
	case EvmEnvironment::SlotNum:
		EvmFeaturePolicy::report(EvmFeature::BlockSlotNum, profile, loc);
		return awst::makeZero(loc, awst::WType::biguintType());
	}
	throw std::logic_error("unknown EVM environment value");
}

void warnKeylessAddress(TargetProfile const& profile, std::string const& what,
	std::optional<solidity::u256> const& constant, awst::SourceLocation const& loc)
{
	if (profile.addressWidth() != AddressWidth::Account || (constant && *constant < (solidity::u256(1) << 64))) return;
	Logger::instance().warning(what + " names a keyless account under the ARC-4 profile (12 zero bytes ++ "
		"its 20 bytes), unless the value is an application's address (24 zero bytes ++ its id)", loc);
}

} // namespace puyasol::builder
