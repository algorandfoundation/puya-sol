#pragma once

/// @file XchainAccounts.h
/// The xchain account model (github.com/algorandfoundation/xchain-accounts):
/// a 20-byte EVM identity E owns the LogicSig account whose program is the
/// deployment-pinned template with E spliced at the owner placeholder. The address is
/// on-chain computable — A(E) = sha512_256("Program" || prefix || E || suffix)
/// — which makes the EVM profile's 160-bit identities SPENDABLE: payments
/// route to A(E) instead of the keyless padded pseudo-account, and a caller
/// that IS A(E) can claim E as msg.sender (the program's entry verifies the hash).

#include "awst/Node.h"
#include "builder/types/TargetProfile.h"

#include <memory>
#include <vector>

namespace puyasol::builder
{

/// A(E) for a 20-byte owner expression: the derived LogicSig account.
inline std::shared_ptr<awst::Expression> derivedAccount(
	TargetProfile::XchainAccounts const& _x,
	std::shared_ptr<awst::Expression> _owner20,
	awst::SourceLocation const& _loc)
{
	// The lsig address domain tag, then the template bytes before the owner splice.
	std::vector<uint8_t> prefix{'P', 'r', 'o', 'g', 'r', 'a', 'm'};
	prefix.insert(prefix.end(), _x.programPrefix.begin(), _x.programPrefix.end());
	auto program = awst::makeConcat(
		awst::makeConcat(
			awst::makeBytesConstant(std::move(prefix), _loc), std::move(_owner20), _loc),
		awst::makeBytesConstant(
			std::vector<uint8_t>(_x.programSuffix), _loc),
		_loc);
	auto hash = awst::makeIntrinsicCall("sha512_256", awst::WType::bytesType(), _loc, {std::move(program)});
	return awst::makeAsAccount(std::move(hash), _loc);
}

/// The owner claim of a call sent by A(E): a note that starts with "xchain:b" (ARC-2: dapp `xchain`, format `b`,
/// arbitrary bytes) followed by the 20 owner bytes; anything after them is free (clients keep notes unique). The
/// claim is in the note, not the application arguments, so the arguments stay the EVM call ([selector, body]) and a
/// bare call (receive/fallback, no arguments) can carry one. Who sends it is checked separately: the claim's A(E)
/// must be the sender.
inline std::vector<uint8_t> const& claimPrefix()
{
	static std::vector<uint8_t> const prefix{'x', 'c', 'h', 'a', 'i', 'n', ':', 'b'};
	return prefix;
}

/// True when the call's note carries an owner claim.
inline std::shared_ptr<awst::Expression> claimPresent(awst::SourceLocation const& _loc)
{
	auto const width = static_cast<uint64_t>(claimPrefix().size() + 20);
	auto note = [&] { return awst::makeTxn("Note", awst::WType::bytesType(), _loc); };
	// The length test runs first (`and` short-circuits): extract traps on a shorter note.
	return awst::makeBoolBinOp(
		awst::makeNumericCompare(awst::makeLen(note(), _loc), awst::NumericComparison::Gte,
			awst::makeIntegerConstant(width, _loc), _loc),
		awst::BinaryBooleanOperator::And,
		awst::makeBytesComparison(awst::makeExtract(note(), 0, static_cast<int>(claimPrefix().size()), _loc),
			awst::EqualityComparison::Eq, awst::makeBytesConstant(std::vector<uint8_t>(claimPrefix()), _loc), _loc),
		_loc);
}

/// The 20 owner bytes of a present claim.
inline std::shared_ptr<awst::Expression> claimedOwner(awst::SourceLocation const& _loc)
{
	return awst::makeExtract(awst::makeTxn("Note", awst::WType::bytesType(), _loc),
		static_cast<int>(claimPrefix().size()), 20, _loc);
}

/// The first statement of every program with a template, ahead of creation, the bare route and dispatch: a present
/// claim must name the owner of `_sender`, sha512_256("Program" || template with the owner) == sender, or the call
/// fails. Every msg.sender read relies on it and takes E from the note without hashing again.
inline std::shared_ptr<awst::Statement> claimCheck(
	TargetProfile::XchainAccounts const& _x,
	std::shared_ptr<awst::Expression> _sender,
	awst::SourceLocation const& _loc)
{
	auto verify = awst::makeBlock(_loc);
	verify->body.push_back(awst::makeAssertStatement(awst::makeBytesComparison(
		awst::makeAsBytes(derivedAccount(_x, claimedOwner(_loc), _loc), _loc),
		awst::EqualityComparison::Eq, awst::makeAsBytes(std::move(_sender), _loc), _loc),
		_loc, "xchain owner claim does not match sender"));
	return awst::makeIfElse(claimPresent(_loc), std::move(verify), nullptr, _loc);
}

/// The account an address that is not an application's names: with a template, a 160-bit identity (high 12 bytes
/// zero, and not the bzero24 ++ appId contract convention) is its owner's derived LogicSig account; every other
/// address is its own account. Payments and account reads both resolve through it, after resolving nonzero
/// contract-convention values to application escrows (ApplicationTarget::account). Runtime conditional: the
/// address's shape is a value property.
inline std::shared_ptr<awst::Expression> identityAccount(
	TargetProfile const& _profile,
	std::shared_ptr<awst::Expression> _receiver,
	awst::SourceLocation const& _loc)
{
	if (!_profile.xchainAccounts)
		return _receiver;
	auto const& x = *_profile.xchainAccounts;
	auto r = awst::makeEvalOnce(
		awst::makeAsBytes(std::move(_receiver), _loc), _loc);
	// 64 < bitlen <= 160: 12 leading zero bytes, and not bzero24 ++ appId (the
	// contract-value convention keeps its meaning: EVM identities with 12 more
	// leading zero bytes are reserved for it).
	auto bits = awst::makeEvalOnce(awst::makeIntrinsicCall("bitlen", awst::WType::uint64Type(), _loc, {}, {r}), _loc);
	auto isEvmIdentity = awst::makeBoolBinOp(
		awst::makeNumericCompare(bits, awst::NumericComparison::Gt, awst::makeIntegerConstant(uint64_t{64}, _loc), _loc),
		awst::BinaryBooleanOperator::And,
		awst::makeNumericCompare(bits, awst::NumericComparison::Lte, awst::makeIntegerConstant(uint64_t{160}, _loc), _loc), _loc);
	return awst::makeConditional(
		std::move(isEvmIdentity),
		derivedAccount(x, awst::makeExtract(r, 12, 20, _loc), _loc),
		awst::makeAsAccount(r, _loc),
		awst::WType::accountType(), _loc);
}

} // namespace puyasol::builder
