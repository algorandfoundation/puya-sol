#pragma once

#include "builder/context/ContractContext.h"
#include "awst/Node.h"

#include <libsolidity/ast/ASTForward.h>
#include "builder/solc/SolcFwd.h"

#include <memory>
#include <initializer_list>
#include <optional>
#include <string>
#include <variant>

namespace puyasol::builder
{

struct SourceAnalysis;

/// Result of resolving a function call target.
struct ResolvedCall
{
	awst::SubroutineTarget target; ///< Same variant as SubroutineCallExpression::target.
	solidity::frontend::FunctionDefinition const* funcDef = nullptr;
};

/// Resolves function call targets (library, free function, super, base
/// internal, external, or regular instance method) from Solidity AST.
class CallResolver
{
public:

	/// Solc-resolved user operators are ordinary calls of a free or library
	/// function. Both solc pipelines evaluate their operands left-first.
	/// `_resultWord`: a result the function returns as the whole Yul word
	/// (ReturnWireElem::word) stays that word; otherwise it is cleaned.
	static std::shared_ptr<awst::Expression> buildOperatorCall(
		ContractContext& _ctx,
		solidity::frontend::FunctionDefinition const& _function,
		std::initializer_list<solidity::frontend::Expression const*> _operands,
		awst::SourceLocation const& _loc, bool _resultWord = false);

	/// An ARC-4 facade function and an AVM intrinsic have no subroutine: each is lowered where it is called.
	static bool loweredAtCall(
		SourceAnalysis const& _analysis, solidity::frontend::FunctionDefinition const& _function);

	/// Resolve a function expression once: exact solc body plus its AWST target.
	/// Null for data/function-pointer expressions without a concrete declaration.
	static std::optional<ResolvedCall> resolveFunction(
		ContractContext& _ctx,
		solidity::frontend::Expression const& _expression);

	/// A library or free function's target: the contract method that holds its body.
	static std::optional<awst::InstanceMethodTarget> libraryOrFreeTarget(
		ContractContext& _ctx,
		solidity::frontend::FunctionDefinition const& _funcDef);

	/// Name of an already-resolved method; does not repeat virtual lookup.
	static std::string resolveMethodName(
		ContractContext& _ctx,
		solidity::frontend::FunctionDefinition const& _func);

	/// A public function whose body is a private implementation carrier: its
	/// direct Solidity calls pass calldata or memory coordinates, or return an
	/// internal representation, or (ARC4) it is non-payable, whose guard only
	/// the ABI entry has. The ABI entry decodes, checks and forwards to it.
	static bool needsPrivateCarrier(
		ContractContext& _ctx,
		solidity::frontend::FunctionDefinition const& _func);

	/// Register an exact base implementation for shared internal-body emission.
	static std::string baseImplementationName(
		ContractContext& _ctx,
		solidity::frontend::FunctionDefinition const& _func);

};

} // namespace puyasol::builder
