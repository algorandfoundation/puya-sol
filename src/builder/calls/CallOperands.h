#pragma once

#include "awst/Node.h"
#include <libsolidity/ast/AST.h>
#include <functional>

namespace puyasol::builder { class ContractContext; }

namespace puyasol::builder
{
struct Context;

/// Evaluate operands in solc-codegen order, then arrange values in formal
/// parameter order. Encoding and physical reference binding remain the caller's.
class CallOperands
{
public:
	using Expr = std::shared_ptr<awst::Expression>;
	using LowerArgument = std::function<Expr(solidity::frontend::Expression const&, size_t)>;

	static std::vector<size_t> argumentOrder(
		solidity::frontend::FunctionCall const& call, bool viaIR);
	/// The arguments of an `emit` that legacy code generation runs ahead of the others, by parameter
	/// position: its ExpressionCompiler evaluates the indexed arguments first, from the last to the first,
	/// and hashes or converts each one there, before any other argument runs. Empty under via-IR, which
	/// hashes after every argument ran, and for any other call.
	static std::vector<bool> evaluatedEarly(
		solidity::frontend::FunctionCall const& call, bool viaIR);
	static std::vector<Expr> build(ContractContext& ctx,
		solidity::frontend::FunctionCall const& call, awst::SourceLocation const& loc,
		LowerArgument const& lower = {});
	/// Internal-call parameters, including the bound receiver in solc-codegen order.
	static std::vector<Expr> buildParameters(ContractContext& ctx,
		solidity::frontend::FunctionCall const& call, awst::SourceLocation const& loc,
		LowerArgument const& lower = {});
	/// Arguments of an ABI-encoded call, lowered by `lower` from a built value. solc
	/// encodes after every argument ran, so beside an argument that runs code a
	/// `bytes`/`string memory` value, any other memory reference that is not a
	/// variable (a call's result, a conditional, an assignment) and a storage
	/// aggregate are captured as their reference (a memory offset, a storage
	/// handle) and read then: `lower` receives the handle and materialises it. An argument that is
	/// evaluatedEarly is lowered and held where it runs.
	using LowerValue = std::function<Expr(Expr, solidity::frontend::Expression const&, size_t)>;
	/// `snapshot`: the consumer copies the argument into memory of its own (a callee that holds the parameter
	/// by pointer), so a variable is captured too: the copy is made when the arguments are encoded.
	static bool capturesReference(solidity::frontend::FunctionCall const& call,
		solidity::frontend::Expression const& argument, bool snapshot = false);
	static std::vector<Expr> buildAbiArguments(ContractContext& ctx, Context& scope,
		solidity::frontend::FunctionCall const& call, awst::SourceLocation const& loc,
		LowerValue const& lower);
	/// One argument, taken where it is evaluated (ContractContext::takeOperand); an lvalue held as a mutable
	/// value stays as lowered and is read when the call consumes it.
	static Expr evaluate(ContractContext& ctx,
		solidity::frontend::Expression const& source, awst::SourceLocation const& loc,
		std::function<Expr()> const& lower = {});
};

} // namespace puyasol::builder
