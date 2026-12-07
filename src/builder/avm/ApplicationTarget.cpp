#include "builder/types/ApplicationTarget.h"
#include "builder/avm/BuildArtifacts.h"
#include "builder/avm/ExecutionContext.h"
#include "builder/avm/XchainAccounts.h"
#include "builder/types/TargetProfile.h"
#include "builder/types/TypeMapper.h"
#include "builder/solc/SourceAnalysis.h"

namespace puyasol::builder
{

ApplicationTarget::Expr ApplicationTarget::canonicalId(Expr address, awst::SourceLocation const& loc)
{
	auto bytes = awst::makeEvalOnce(
		awst::makeFittingWord32(std::move(address), loc), loc);
	return awst::makeConditional(awst::makeWordFitsUInt64(bytes, loc), awst::makeWord32ToUInt64(bytes, loc),
		awst::makeZero(loc), awst::WType::uint64Type(), loc);
}

/// The 32-byte account an application id or address value names. Solidity's
/// EVM address namespace is 160 bits, including dirty Yul words; ARC4 accounts
/// keep the complete native 32-byte identity.
namespace
{
ApplicationTarget::Expr projected(
	TargetProfile const& profile, ApplicationTarget::Expr address, awst::SourceLocation const& loc)
{
	if (address->wtype == awst::WType::uint64Type()) address = awst::makeItob(std::move(address), loc);
	address = awst::makeFittingWord32(std::move(address), loc);
	if (profile.addressWidth() == AddressWidth::Evm160)
		address = awst::makeLeftPad(awst::makeExtractLastN(std::move(address), 20, loc), 12, loc);
	return address;
}
}

ApplicationTarget::Expr ApplicationTarget::resolve(
	TypeMapper& types, Expr address, awst::SourceLocation const& loc)
{
	auto const& profile = types.profile();
	if (address->wtype == awst::WType::applicationType())
		return awst::makeAsUInt64(std::move(address), loc);
	if (ExecutionContext::isAppAddress(address.get())) return ExecutionContext::appId(types.program(), loc);
	// One shared helper holds the projection and the canonical test for every external call site.
	auto const id = outlinedHelper(types.artifacts(), "application:app-of", [] { return std::string("__puyasol_app_of"); },
		{{"__a", awst::WType::bytesType(), loc}}, awst::WType::uint64Type(), true, loc, [&](awst::Block& body) {
			auto a = awst::makeVarExpression("__a", awst::WType::bytesType(), loc);
			Expr id;
			if (profile.addressWidth() == AddressWidth::Evm160)
			{
				// canonicalId of the 160-bit projection, without building it
				auto word = awst::makeEvalOnce(awst::makeFittingWord32(std::move(a), loc), loc);
				id = awst::makeConditional(awst::makeWordFitsUInt64(awst::makeExtract(word, 12, 20, loc), loc),
					awst::makeWord32ToUInt64(word, loc), awst::makeZero(loc), awst::WType::uint64Type(), loc);
			}
			else
				id = canonicalId(projected(profile, std::move(a), loc), loc);
			body.body.push_back(awst::makeReturnStatement(std::move(id), loc));
		}, /*_outline=*/false);
	if (address->wtype == awst::WType::uint64Type()) address = awst::makeItob(std::move(address), loc);
	else address = awst::makeAsBytesIfNeeded(std::move(address), loc);
	return awst::makeSubroutineCall(awst::SubroutineID{id}, awst::WType::uint64Type(), loc, {{std::nullopt, std::move(address)}});
}

ApplicationTarget::Expr ApplicationTarget::pointerId(
	TargetProfile const& profile, Expr address, awst::SourceLocation const& loc)
{
	if (address->wtype == awst::WType::applicationType())
		return awst::makeAsUInt64(std::move(address), loc);
	address = awst::makeEvalOnce(projected(profile, std::move(address), loc), loc);
	auto id = awst::makeEvalOnce(canonicalId(address, loc), loc);
	auto valid = awst::makeBoolBinOp(
		awst::makeNumericCompare(id, awst::NumericComparison::Ne, awst::makeZero(loc), loc),
		awst::BinaryBooleanOperator::Or,
		awst::makeBytesComparison(address, awst::EqualityComparison::Eq, awst::makeBzero(32, loc), loc), loc);
	return awst::makeCheckedMaybe(awst::makeTupleExpression(awst::withFlag(awst::WType::uint64Type()), loc,
		{id, std::move(valid)}), awst::WType::uint64Type(), "function pointer target is not an application address", loc);
}

ApplicationTarget::Expr ApplicationTarget::pointerAddress(Expr id, awst::SourceLocation const& loc)
{
	return awst::makeAsAccount(awst::makeUInt64Word(std::move(id), loc), loc);
}

ApplicationTarget::Expr ApplicationTarget::account(
	TypeMapper const& types, Expr address, std::string comment, awst::SourceLocation const& loc, bool anyApp)
{
	if (ExecutionContext::isAppAddress(address.get()))
		return ExecutionContext::appAddress(types.program(), awst::WType::accountType(), loc);
	address = awst::makeAsBytesIfNeeded(std::move(address), loc);
	auto bytes = awst::makeEvalOnce(std::move(address), loc);
	auto id = awst::makeEvalOnce(canonicalId(bytes, loc), loc);
	return awst::makeConditional(
		awst::makeNumericCompare(id, awst::NumericComparison::Ne, awst::makeZero(loc), loc),
		anyApp ? derivedAccount(id, loc) : escrow(id, std::move(comment), loc),
		identityAccount(types.profile(), awst::makeAsAccount(bytes, loc), loc), awst::WType::accountType(), loc);
}

ApplicationTarget::Expr ApplicationTarget::requireApplication(Expr id, awst::SourceLocation const& loc)
{
	static constexpr char notAnApplication[] = "call target is not an application address";
	// An application this check already validated needs no second check.
	if (auto const* cast = dynamic_cast<awst::ReinterpretCast const*>(id.get());
		cast && cast->wtype == awst::WType::applicationType())
		if (auto const* checked = dynamic_cast<awst::CheckedMaybe const*>(cast->expr.get());
			checked && checked->comment == notAnApplication)
			return id;
	id = awst::makeEvalOnce(awst::makeAsUInt64(std::move(id), loc), loc);
	auto pair = awst::makeTupleExpression(awst::withFlag(awst::WType::uint64Type()), loc,
		{id, awst::makeNumericCompare(id, awst::NumericComparison::Ne, awst::makeZero(loc), loc)});
	return awst::makeAsApplication(awst::makeCheckedMaybe(std::move(pair), awst::WType::uint64Type(),
		notAnApplication, loc), loc);
}

ApplicationTarget::Expr ApplicationTarget::escrow(
	Expr id, std::string comment, awst::SourceLocation const& loc)
{
	auto params = awst::makeAppParamsGet("AppAddress", awst::makeAsUInt64(std::move(id), loc),
		awst::withFlag(awst::WType::bytesType()), loc);
	return awst::makeAsAccount(
		awst::makeCheckedMaybe(std::move(params), awst::WType::bytesType(), std::move(comment), loc), loc);
}

ApplicationTarget::Expr ApplicationTarget::existingEscrow(Expr id, awst::SourceLocation const& loc)
{
	return awst::makeAsAccount(awst::makeTupleItem(awst::makeAppParamsGet("AppAddress", awst::makeAsUInt64(std::move(id), loc),
		awst::withFlag(awst::WType::bytesType()), loc), 0, awst::WType::bytesType(), loc), loc);
}

ApplicationTarget::Expr ApplicationTarget::exists(Expr id, awst::SourceLocation const& loc)
{
	return awst::makeBoolBinOp(awst::makeNumericCompare(id, awst::NumericComparison::Ne, awst::makeZero(loc), loc),
		awst::BinaryBooleanOperator::And, awst::makeTupleItem(awst::makeAppParamsGet("AppAddress",
			awst::makeAsUInt64(id, loc), awst::withFlag(awst::WType::bytesType()), loc), 1, awst::WType::boolType(), loc), loc);
}

ApplicationTarget::Expr ApplicationTarget::derivedAccount(Expr id, awst::SourceLocation const& loc)
{
	return awst::makeAsAccount(awst::makeIntrinsicCall("sha512_256", awst::WType::bytesType(), loc, {awst::makeConcat(
		awst::makeUtf8BytesConstant("appID", loc), awst::makeItob(awst::makeAsUInt64(std::move(id), loc), loc), loc)}), loc);
}

std::shared_ptr<awst::Statement> ApplicationTarget::requireCreator(
	std::string message, awst::SourceLocation const& loc)
{
	auto sender = awst::makeAsBytes(awst::makeTxn("Sender", awst::WType::accountType(), loc), loc);
	auto creator = awst::makeAsBytes(awst::makeGlobal(std::string("CreatorAddress"), awst::WType::accountType(), loc), loc);
	return awst::makeAssertStatement(awst::makeBytesComparison(
		std::move(sender), awst::EqualityComparison::Eq, std::move(creator), loc), loc, std::move(message));
}

} // namespace puyasol::builder
