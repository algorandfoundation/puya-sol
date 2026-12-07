#pragma once

#include "awst/Node.h"
#include "builder/types/TargetProfile.h"

namespace puyasol::builder
{
class TypeMapper;

/// A payment this program sends: `_amount` (uint64) to the `_receiver` account.
std::shared_ptr<awst::CreateInnerTransaction> paymentFields(
	TypeMapper& _types,
	std::shared_ptr<awst::Expression> _receiver,
	std::shared_ptr<awst::Expression> _amount,
	awst::SourceLocation const& _loc);

/// Shared native-payment boundary: resolve the receiver, enforce the EVM
/// identity policy, and check the amount before narrowing to AVM uint64.
/// An application-typed receiver is a known app identity; account/numeric
/// receivers use the address convention and, when configured, xchain mapping.
std::shared_ptr<awst::CreateInnerTransaction> buildNativePayment(
	TypeMapper& _types,
	std::vector<std::shared_ptr<awst::Statement>>& _preEffects,
	std::shared_ptr<awst::Expression> _receiver,
	std::shared_ptr<awst::Expression> _amount,
	awst::SourceLocation const& _loc);

/// solc: a CALL to an address without code moves the value and succeeds with
/// empty return data. `appId` is the address's application id (0: an ordinary
/// account); an application that does not exist is paid at its derived account.
/// `amount` is uint64, narrowed by the caller.
std::shared_ptr<awst::Statement> buildNoCodeTransfer(
	TypeMapper& _types,
	std::shared_ptr<awst::Expression> _receiver,
	std::shared_ptr<awst::Expression> _appId,
	std::shared_ptr<awst::Expression> _amount,
	awst::SourceLocation const& _loc);

/// selfdestruct's payout: the app account's balance above its minimum, with
/// the same receiver/policy boundary as a payment. The account stays open.
/// An application id with no application is paid at its derived account.
std::shared_ptr<awst::CreateInnerTransaction> buildNativeSweep(
	TypeMapper& _types,
	std::vector<std::shared_ptr<awst::Statement>>& _preEffects,
	std::shared_ptr<awst::Expression> _beneficiary,
	awst::SourceLocation const& _loc);

} // namespace puyasol::builder
