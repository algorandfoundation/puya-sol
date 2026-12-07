#pragma once

#include <cctype>
#include <cstdint>
#include <memory>
#include <stdexcept>
#include <string>
#include <vector>

#include "SourceLocation.h"
#include "builder/types/TargetProfile.h"

#include <libsolutil/Numeric.h>

#include <optional>
#include <string_view>

namespace puyasol::awst { struct Expression; }

namespace solidity::frontend
{
class Expression;
}

namespace puyasol::builder
{
class TypeMapper;

/// Solidity and Yul share the selected address namespace and verified claim.
std::shared_ptr<awst::Expression> buildMessageSender(TypeMapper&, awst::SourceLocation const&);

/// Observable EVM semantics that need an explicit fidelity decision when
/// targeting AVM, so that lowering sites do not quietly invent plausible
/// constants or successful results. The list is not the whole policy:
/// `block.number`, `block.timestamp`, code size and hash, `selfdestruct` and
/// salted creation are decided where they are lowered.
enum class EvmFeature
{
	BlockChainId,
	BlockDifficulty,
	BlockBaseFee,
	BlockBlobBaseFee,
	BlockGasLimit,
	BlockPrevrandao,
	BlockCoinbase,
	TxOrigin,
	TxGasPrice,
	AddressBalance,
	MsgValue,
	GasLeft,
	BlobHash,
	BlockHash,
	BlockSlotNum,
	StaticCall,
	DelegateCall,
	LowLevelCallOutcome,
	TryCatch,
	CallGas,
	LibraryAddress,
	CreationCode,
	RuntimeCode,
	CreationHalt,
	LibraryFrameHalt,
	LibraryFrameMemory,
};

enum class EvmFeatureFidelity
{
	AvmAdaptation,
	ConfiguredEnvironment,
	HardCompileError,
	HardRuntimeFailure,
};

class EvmFeaturePolicy
{
public:
	/// Stable CLI tokens for adaptations that can be explicitly acknowledged.
	static bool isAllowName(std::string_view _name);
	static std::string allowedNames();

	/// Emit the centrally-owned diagnostic for a decision (every policed feature
	/// diverges from EVM); opt-in-eligible behavior is an error unless its
	/// allow token is present in TargetProfile::allowedEvmDivergences. StaticCall,
	/// MsgValue and CallGas are accepted divergences and only warn.
	/// `_remedy`: what to pass or change for this site, a sentence appended to the diagnostic.
	static void report(
		EvmFeature _feature,
		TargetProfile const& _profile,
		awst::SourceLocation const& _loc,
		std::string const& _remedy = {});
	/// A warning for a native amount written in ether units (`1 ether`): on the AVM it is microAlgos.
	static void warnOfEtherUnits(solidity::frontend::Expression const& _amount, awst::SourceLocation const& _loc);
};

/// One opted-in seed mapping for Solidity and Yul: the seed of round FirstValid - 1.
/// Predictable/caller-selectable, not secure randomness.
std::shared_ptr<awst::Expression> buildBlockSeed(
	EvmFeature, TargetProfile const&, awst::SourceLocation const&);

/// The EVM environment values that a Solidity member (`msg.x`, `block.x`, `tx.x`) and the Yul builtin of the
/// same opcode both read.
enum class EvmEnvironment
{
	Caller, CallValue, ChainId, Number, Timestamp, BaseFee, BlobBaseFee, GasLimit, Prevrandao, Difficulty, Coinbase,
	GasPrice, Origin, SlotNum
};
/// The one construction of an environment value: a uint64, a 256-bit number (biguint) or an account. It reports
/// the value's feature. The Solidity member widens a uint64 to its 256 bits at once; the Yul builtin takes an
/// account as a word, and leaves a uint64 to the consumer that needs a word.
std::shared_ptr<awst::Expression> buildEnvironment(EvmEnvironment, TypeMapper&, awst::SourceLocation const&);

/// The builders of the environment values. Each reports its feature.
/// block.chainid: the configured EVM chain id, else the genesis hash (the
/// AVM-native network identity, not a plausible integer every network shares).
std::shared_ptr<awst::Expression> buildChainId(TargetProfile const&, awst::SourceLocation const&);
/// block.basefee / block.blobbasefee: zero; AVM fees are flat, with no
/// EIP-1559 or blob pricing.
std::shared_ptr<awst::Expression> buildFeeZero(EvmFeature, TargetProfile const&, awst::SourceLocation const&);
/// block.gaslimit: the configured value, else GroupSize x 700 (uint64; the
/// group's pooled app-call budget when every transaction in it is an app call) — constant within an execution
/// like EVM's block-level value, unlike the shrinking OpcodeBudget remainder.
std::shared_ptr<awst::Expression> buildGasLimit(TargetProfile const&, awst::SourceLocation const&);
/// tx.gasprice: the transaction fee in microAlgos (uint64).
std::shared_ptr<awst::Expression> buildGasPrice(TargetProfile const&, awst::SourceLocation const&);
/// block.coinbase: the address of --evm-coinbase, else the zero address (the AVM gives no proposer for the block
/// a transaction is in: `block BlkProposer` reads only earlier blocks). An account: 12 zero bytes, then the 20 bytes.
std::shared_ptr<awst::Expression> buildCoinbase(TargetProfile const&, awst::SourceLocation const&);

/// Under the ARC-4 profile an address is the 32-byte account, so a value that becomes an address from 160
/// bits (an address literal, `address(x)` of an integer, a number or a bytes20, ecrecover's result, a configured
/// block.coinbase) is 12 zero bytes ++ its 20 bytes, an account no one holds a key for. Warns, naming the value as
/// `_what`, unless its compile-time value `_constant` names an account exactly: zero (the zero address) or below
/// 2^64 (an application's address, 24 zero bytes ++ its id).
void warnKeylessAddress(TargetProfile const&, std::string const& _what, std::optional<solidity::u256> const& _constant,
	awst::SourceLocation const&);

} // namespace puyasol::builder
