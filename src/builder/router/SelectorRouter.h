#pragma once

/// @file SelectorRouter.h
/// Emit the approval-program tail: `return ARC4Router()` (no fallback/receive;
/// can_exit_early=True) or bare-call + router + fallback chain (can_exit_early=False).

#include "awst/Node.h"

#include <libsolidity/ast/ASTForward.h>

#include <functional>

namespace puyasol::builder
{

class TypeMapper;

/// EVM-profile call data: the carrier is [selector, body], including empty/short selectors.
/// `_nonEmpty`: the call is known to carry application arguments.
std::shared_ptr<awst::Expression> reconstructCalldata(awst::SourceLocation const& loc, bool _nonEmpty = false);
/// Native ARC4 `msg.data`: `selector` (evaluated only when there are
/// arguments) ++ the other application arguments in their wire format, not
/// EVM ABI, appended by one shared loop.
std::shared_ptr<awst::Expression> arc4MessageData(TypeMapper& types, awst::SourceLocation const& loc,
	std::shared_ptr<awst::Expression> selector);
/// EVM profile `msg.data` (selector ++ body): one outlined `__evm_msgdata()` per
/// program instead of the conditional concat at every read.
std::shared_ptr<awst::Expression> evmMessageData(TypeMapper& types, awst::SourceLocation const& loc);
/// One of solc's default routes (empty calldata runs receive, else fallback;
/// calldata no selector matched runs fallback): `if (condition) { guard;
/// handler(calldata) and its return record; handled }`.
void emitDefaultRoute(TypeMapper& types, solidity::frontend::FunctionDefinition const& handler,
	std::shared_ptr<awst::Expression> condition, std::shared_ptr<awst::Expression> calldata,
	std::vector<std::shared_ptr<awst::Statement>> guard, std::shared_ptr<awst::Statement> handled,
	awst::SourceLocation const& loc, std::vector<std::shared_ptr<awst::Statement>>& out);

/// `_hoistedGuard`: the non-payable guard runs once before the router instead
/// of in every method body (ContractBuilder::hoistableNonPayable).
/// `_afterGuard` appends what that one guard also covers, right after it.
void emitSelectorDispatch(
	TypeMapper& types,
	awst::Block& _body,
	solidity::frontend::FunctionDefinition const* _fallbackFunc,
	solidity::frontend::FunctionDefinition const* _receiveFunc,
	bool _hoistedGuard,
	awst::SourceLocation const& _loc,
	std::function<void()> const& _afterGuard = {});

} // namespace puyasol::builder
