#include "builder/calls/NativePayment.h"
#include "builder/avm/ExecutionContext.h"
#include "builder/calls/ApplicationCall.h"
#include "builder/types/TypeMapper.h"
#include "builder/solc/SourceAnalysis.h"
#include "builder/types/ApplicationTarget.h"
#include "builder/avm/XchainAccounts.h"
#include "builder/types/TypeCoercion.h"

namespace puyasol::builder
{
namespace
{

/// `_anyApp`: an application id names its account whether or not the
/// application exists (selfdestruct pays without running code); otherwise the
/// application must exist.
std::shared_ptr<awst::Expression> paymentReceiver(
	TypeMapper const& _types, std::shared_ptr<awst::Expression> _receiver,
	awst::SourceLocation const& _loc, bool _anyApp = false)
{
	auto appAccount = [&](std::shared_ptr<awst::Expression> const& _id) {
		return _anyApp ? ApplicationTarget::derivedAccount(_id, _loc)
			: ApplicationTarget::escrow(_id, "payment target application does not exist", _loc);
	};
	// Preserve the app identity established by typed call/new lowering. Its
	// escrow is a native account, not a projected EVM identity requiring opt-in.
	if (_receiver->wtype == awst::WType::applicationType())
		return appAccount(awst::makeEvalOnce(awst::makeAsUInt64(std::move(_receiver), _loc), _loc));

	// The account the address names, as an account read resolves it: a contract value (bzero24 ++ appId) is the
	// application's escrow, never the keyless encoding; zero is still the zero address.
	return ApplicationTarget::account(_types,
		TypeCoercion::coerceForAssignment(std::move(_receiver), awst::WType::accountType(), _loc),
		"payment target application does not exist", _loc, _anyApp);
}

} // namespace

std::shared_ptr<awst::CreateInnerTransaction> paymentFields(
	TypeMapper& _types,
	std::shared_ptr<awst::Expression> _receiver,
	std::shared_ptr<awst::Expression> _amount,
	awst::SourceLocation const& _loc)
{
	auto create = awst::makeInnerTxnFields(1, _loc);
	ExecutionContext::setSender(_types, *create, _loc);
	create->fields["Receiver"] = std::move(_receiver);
	create->fields["Amount"] = std::move(_amount);
	return create;
}

std::shared_ptr<awst::CreateInnerTransaction> buildNativePayment(
	TypeMapper& _types,
	std::vector<std::shared_ptr<awst::Statement>>& _preEffects,
	std::shared_ptr<awst::Expression> _receiver,
	std::shared_ptr<awst::Expression> _amount,
	awst::SourceLocation const& _loc)
{
	auto receiver = paymentReceiver(_types, std::move(_receiver), _loc);
	auto amount = IntCoercion::checkedAmountToUint64(_preEffects, std::move(_amount), _loc);
	return paymentFields(_types, std::move(receiver), std::move(amount), _loc);
}

std::shared_ptr<awst::Statement> buildNoCodeTransfer(
	TypeMapper& _types,
	std::shared_ptr<awst::Expression> _receiver,
	std::shared_ptr<awst::Expression> _appId,
	std::shared_ptr<awst::Expression> _amount,
	awst::SourceLocation const& _loc)
{
	auto block = awst::makeBlock(_loc);
	if (_amount)
	{
		auto const& profile = _types.profile();
		std::shared_ptr<awst::Expression> account = ApplicationTarget::derivedAccount(_appId, _loc);
		if (_receiver->wtype != awst::WType::applicationType())
		{
			account = awst::makeConditional(
				awst::makeNumericCompare(_appId, awst::NumericComparison::Ne, awst::makeZero(_loc), _loc),
				std::move(account), identityAccount(profile,
					TypeCoercion::coerceForAssignment(std::move(_receiver), awst::WType::accountType(), _loc), _loc),
				awst::WType::accountType(), _loc);
		}
		block->body.push_back(awst::makeSubmitStatement({paymentFields(_types, std::move(account), std::move(_amount), _loc)}, _loc));
	}
	ApplicationCall::setReturnData(_types, awst::makeBytesConstant({}, _loc), _loc, block->body);
	return block;
}

std::shared_ptr<awst::CreateInnerTransaction> buildNativeSweep(
	TypeMapper& _types,
	std::vector<std::shared_ptr<awst::Statement>>& _preEffects,
	std::shared_ptr<awst::Expression> _beneficiary,
	awst::SourceLocation const& _loc)
{
	// Close the app account to the beneficiary when nothing holds it open;
	// otherwise (storage boxes, created apps) pay out everything above its
	// minimum balance, since a close would be refused. An application id
	// without an application is paid at its derived account (solc:
	// selfdestruct to an address without code moves the balance).
	auto self = [&] {
		return ExecutionContext::appAddress(_types.program(), awst::WType::accountType(), _loc);
	};
	auto account = [&](char const* op) { return awst::makeIntrinsicCall(op, awst::WType::uint64Type(), _loc, {self()}); };
	auto bare = awst::makeEvalOnce(awst::makeNumericCompare(account("min_balance"),
		awst::NumericComparison::Lte, awst::makeGlobal(std::string("MinBalance"), awst::WType::uint64Type(), _loc), _loc), _loc);
	// Bound before the transaction: fields are evaluated in key order, so a
	// shared node first reached inside CloseRemainderTo's untaken branch would
	// leave Receiver reading it unassigned.
	auto beneficiary = awst::makePinned(_preEffects, "__sweep_to_", "NativePayment.sweep",
		paymentReceiver(_types, std::move(_beneficiary), _loc, true), _loc);
	// Within a transaction the minimum can exceed the balance (it is enforced
	// at the end), so the payout clamps at zero.
	auto spendable = awst::makeConditional(
		awst::makeNumericCompare(account("balance"), awst::NumericComparison::Gt, account("min_balance"), _loc),
		awst::makeUInt64BinOp(account("balance"), awst::UInt64BinaryOperator::Sub, account("min_balance"), _loc),
		awst::makeZero(_loc), awst::WType::uint64Type(), _loc);
	auto create = paymentFields(_types, beneficiary,
		awst::makeConditional(bare, awst::makeZero(_loc), std::move(spendable), awst::WType::uint64Type(), _loc), _loc);
	create->fields["CloseRemainderTo"] = awst::makeConditional(bare, beneficiary,
		awst::makeGlobal(std::string("ZeroAddress"), awst::WType::accountType(), _loc), awst::WType::accountType(), _loc);
	return create;
}

} // namespace puyasol::builder
