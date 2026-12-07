#pragma once
/// @file FunctionPointerBuilder.h
/// Handles Solidity function pointer types — both internal and external.
///
/// Internal function pointers are stored as uint64 IDs. Calling one dispatches
/// through a generated __funcptr_dispatch subroutine with a switch table.
///
/// External function pointers are stored as bytes (address + public selector,
/// plus a distinct ARC-4 routing selector under --evm-selectors).
/// Calling one dispatches through an inner application call.

#include "awst/Node.h"

#include <libsolidity/ast/ASTForward.h>
#include "builder/solc/SolcFwd.h"

#include <map>
#include <set>
#include <string>
#include <unordered_map>
#include <vector>

namespace puyasol::builder
{
class ContractContext;

/// One internal function pointer target; the registry's entries generate the dispatch tables.
struct FuncPtrEntry
{
	std::string name;         // Function name (for dispatch subroutine)
	unsigned id;              // Unique integer ID for this target
	solidity::frontend::FunctionType const* funcType; // Signature
	solidity::frontend::FunctionDefinition const* funcDef; // never null
};

/// Per-compilation function-pointer dispatch state.
struct FunctionPointerRegistry
{
	/// One pointer identity per concrete solc implementation, not per caller.
	std::map<int64_t, FuncPtrEntry> targets{};
	unsigned nextId = 1;
	std::map<std::string, solidity::frontend::FunctionType const*> neededDispatches{};
	/// The last built program's pointer ids (kept by reset()): its runtime-only
	/// program reuses them, since storage holds the deployed program's ids.
	std::map<int64_t, FuncPtrEntry> builtTargets;
	unsigned builtNextId = 1;

	/// Everything but the last built program's ids starts over.
	void reset()
	{
		*this = FunctionPointerRegistry{.builtTargets = std::move(builtTargets), .builtNextId = builtNextId};
	}
	/// The runtime-only program takes the ids its full program was built with.
	void startFromBuilt()
	{
		targets = builtTargets;
		nextId = builtNextId;
	}
};

class FunctionPointerBuilder
{
public:
	/// Build a function reference expression (internal: IntegerConstant id;
	/// external: appId ++ Solidity selector (--evm-selectors only) ++ ARC-4 selector).
	/// @param _callerFuncType  The reference's type: Internal or External when both exist
	///                         (e.g. `this.g` is External).
	/// _funcDef must already be resolved.
	static std::shared_ptr<awst::Expression> buildFunctionReference(
		ContractContext& _ctx,
		solidity::frontend::FunctionDefinition const* _funcDef,
		awst::SourceLocation const& _loc,
		solidity::frontend::FunctionType const* _callerFuncType,
		std::shared_ptr<awst::Expression> _receiverAddress = nullptr);

	/// A public state variable's getter as an external function value (`this.x`,
	/// `c.x`): the same layout as a function reference.
	static std::shared_ptr<awst::Expression> buildGetterReference(
		ContractContext& _ctx,
		solidity::frontend::VariableDeclaration const& _var,
		solidity::frontend::FunctionType const& _getterType,
		awst::SourceLocation const& _loc,
		std::shared_ptr<awst::Expression> _receiverAddress = nullptr);

	/// The receiver of an external member used as a function value: nullptr
	/// for `this`, the address inside `C(addr)`, otherwise the built base.
	static std::shared_ptr<awst::Expression> receiverAddress(
		ContractContext& _ctx, solidity::frontend::MemberAccess const& _member);

	/// Call through a function pointer (internal: dispatch table; external: inner app call).
	/// The type of an internal pointer call's result, as its dispatch method returns it.
	static awst::WType const* callReturnType(ContractContext& _ctx, solidity::frontend::FunctionType const* _funcType);
	static std::shared_ptr<awst::Expression> buildFunctionPointerCall(
		ContractContext& _ctx,
		std::shared_ptr<awst::Expression> _ptrExpr,
		solidity::frontend::FunctionType const* _funcType,
		std::vector<std::shared_ptr<awst::Expression>> _args,
		awst::SourceLocation const& _loc,
		std::shared_ptr<awst::Expression> _callValue = nullptr);

	/// Generate the __funcptr_dispatch methods (one per signature group).
	/// Called after all methods are translated.
	/// _existingMethods: the contract's already-translated methods — the
	/// GROUND-TRUTH return types for public multi-return targets (their
	/// returns are wire-encoded; the dispatch adapts back to native).
	static std::vector<awst::ContractMethod> generateDispatchMethods(
		ContractContext& _ctx,
		std::string const& _cref,
		awst::SourceLocation const& _loc,
		std::vector<awst::ContractMethod> const& _existingMethods);

	/// Request the base implementation of every target a dispatch of this program reaches whose function
	/// the contract overrides. A reference requests it where it is lowered; a runtime-only program has no
	/// reference to a target that only the constructor names.
	static void requestOverriddenTargets(ContractContext& _ctx);

	/// Name each registered target's contract method.
	static void nameTargets(ContractContext& _ctx);
};

} // namespace puyasol::builder
