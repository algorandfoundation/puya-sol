#pragma once

#include "awst/Node.h"
#include "builder/types/ReturnWirePlan.h"

#include <libsolidity/ast/ASTForward.h>

#include <string>
#include <vector>

namespace solidity::frontend
{
class FunctionType;
class FunctionDefinition;
class Declaration;
class EventDefinition;
}

namespace puyasol::builder
{
class TypeMapper;
class ContractContext;
/// One explicit transport-boundary mapping. `arc4Signature` is the identity
/// consumed by the AVM router; `soliditySelector` is the keccak-derived value
/// observable through Solidity expressions.
struct SelectorRoute
{
	std::string arc4Signature;
	std::vector<uint8_t> soliditySelector;
};

/// Central policy for the opt-in `--evm-selectors` mode.
///
/// ARC-4 routing remains unchanged. Only Solidity-visible selector values use
/// solc/EVM identities, and transaction selectors are translated explicitly
/// when they cross back into Solidity as msg.sig or synthetic calldata.
class SelectorSemantics
{
public:
	static bool enabled(TypeMapper const& _typeMapper);

	/// Canonical ARC4 selector string from a FunctionDefinition
	/// (routers always dispatch on this; compatibility-mode selector expressions
	/// and the routing field of external function pointers also expose it).
	static std::string buildMethodSelector(
		ContractContext& _ctx,
		solidity::frontend::FunctionDefinition const* _func);

	/// Overload for public-state-var getters (no FunctionDefinition).
	static std::string buildMethodSelector(
		ContractContext& _ctx,
		std::string const& _name,
		solidity::frontend::FunctionType const& _funcType);

	/// A function's or public getter's ARC-4 selector, by its declaration.
	static std::string buildMethodSelector(
		ContractContext& _ctx,
		solidity::frontend::Declaration const& _declaration,
		solidity::frontend::FunctionType const& _funcType);

	/// The routing selector the contract profile dispatches on: solc's 4 bytes
	/// under the EVM ABI, the ARC-4 method selector otherwise.
	static std::shared_ptr<awst::Expression> routeSelector(
		ContractContext& _ctx,
		solidity::frontend::Declaration const& _declaration,
		solidity::frontend::FunctionType const& _funcType,
		awst::SourceLocation const& _loc);

	/// Function/error selector. In compatibility mode this is the ARC-4 method
	/// constant for `_arc4Signature`; in EVM-selector mode solc's external
	/// identifier is used.
	static std::shared_ptr<awst::Expression> functionSelector(
		ContractContext& _ctx,
		solidity::frontend::FunctionType const& _function,
		std::string const& _arc4Signature,
		awst::SourceLocation const& _loc);

	/// Full bytes32 event selector. Event emission continues using ARC-28; this
	/// helper is only for Solidity's observable `Event.selector` value.
	static std::shared_ptr<awst::Expression> eventSelector(
		ContractContext& _ctx,
		std::string const& _signature,
		awst::WType const* _targetType,
		awst::SourceLocation const& _loc);

	/// ARC-28 signature emitted by puya for an event in compatibility mode, with
	/// the event's exact Solidity name (`$` included; SolEmitStatement logs such
	/// an event itself, since puya's emit cuts a name at a non-word character).
	static std::string eventSignature(
		ContractContext& _ctx,
		solidity::frontend::EventDefinition const& _event);
	static awst::ARC4Struct const* eventType(
		TypeMapper& _types, solidity::frontend::EventDefinition const& _event);
	/// An event field's wire plan: the return rule (signed integers as
	/// 256-bit two's complement, unsigned integers at their declared width).
	static ReturnWireElem eventField(TypeMapper& _types, solidity::frontend::Type const* _type);

	/// All public function/getter selector mappings for the current contract.
	static std::vector<SelectorRoute> routes(ContractContext& _ctx);

	/// Translate an ARC-4 ApplicationArgs[0] value to its Solidity selector.
	/// Unknown values pass through unchanged so fallback calldata retains its
	/// original first four bytes.
	static std::shared_ptr<awst::Expression> runtimeSelector(
		ContractContext& _ctx,
		std::shared_ptr<awst::Expression> _routingSelector,
		awst::SourceLocation const& _loc);

	/// Context-free form used by AssemblyBuilder, which is given the current
	/// contract's precomputed route map at the assembly boundary.
	static std::shared_ptr<awst::Expression> translateRuntimeSelector(
		std::shared_ptr<awst::Expression> _routingSelector,
		std::vector<SelectorRoute> const& _routes,
		awst::SourceLocation const& _loc);
};

/// Alias-aware name of an emitted wire type, matching Puya's router.
/// Solidity parameter/return conventions belong in their boundary plans,
/// not in a second traversal of the source type.
std::string wtypeToABIName(awst::WType const* _type);

/// Assemble an ARC4 method selector from a name and the wire types of params
/// and returns: `name(p0,p1,...)` followed by the return suffix — `(r0,r1,...)`
/// for >1 return, the single name for exactly 1, or `void` for none. Callers
/// supply wire types from their emitted wire plans.
std::string buildArc4Selector(
	std::string const& _name,
	std::vector<awst::WType const*> const& _params,
	std::vector<awst::WType const*> const& _rets);

inline void appendRevertWord(std::vector<uint8_t>& _out, uint64_t _v)
{
	for (int i = 31; i >= 0; --i)
		_out.push_back(i < 8 ? static_cast<uint8_t>(_v >> (8 * i)) : 0);
}

/// Panic(uint256) blob — the code is always compile-time.
inline std::vector<uint8_t> panicRevertBlobBytes(uint64_t _code)
{
	std::vector<uint8_t> b = {0x4e, 0x48, 0x7b, 0x71};
	appendRevertWord(b, _code);
	return b;
}

} // namespace puyasol::builder
