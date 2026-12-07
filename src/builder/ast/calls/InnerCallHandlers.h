#pragma once

#include "builder/context/ContractContext.h"

#include <libsolidity/ast/AST.h>
#include <libsolidity/ast/Types.h>

#include <cstdint>
#include <functional>
#include <memory>
#include <optional>
#include <string>
#include <vector>

namespace puyasol::builder
{

/// An address member call of solc's kind `_kind`: address.call/staticcall/delegatecall/transfer/send
/// (BareCall, BareStaticCall, BareDelegateCall, Transfer, Send); nullptr for any other kind.
std::shared_ptr<awst::Expression> tryHandleAddressCall(
	ContractContext& _ctx,
	std::shared_ptr<awst::Expression> _receiver,
	solidity::frontend::FunctionType::Kind _kind,
	solidity::frontend::FunctionCall const& _callNode,
	std::shared_ptr<awst::Expression> _callValue,
	solidity::frontend::Expression const& _baseExpr,
	awst::SourceLocation const& _loc);

/// Recognize a precompile using conservative, solc-validated constant-address
/// facts; `_throughContracts` also sees through contract-typed conversions
/// (`I(address(4))`) and constants holding them.
std::optional<uint64_t> detectPrecompileAddress(
	solidity::frontend::Expression const& _baseExpr, bool _throughContracts = false);

} // namespace puyasol::builder
