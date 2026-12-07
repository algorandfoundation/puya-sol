#pragma once

/// @file SolcConstFold.h
/// Constant facts from solc's evaluator:
/// builders never fold constants themselves — they ask solc, and lower only
/// the non-constant residue.
///
/// solc hands us compile-time constants two ways:
///  (a) the ANNOTATION — the TypeChecker folds constant expressions and types
///      them RationalNumberType; the annotation IS the fold. Expression
///      builders call IntCoercion::foldAnnotated() FIRST (before lowering operands).
///  (b) the EVALUATOR — a constant VariableDeclaration is typed at its
///      DECLARED type (not rational), so its value needs
///      ConstantEvaluator::tryEvaluate plus the literal edge cases the
///      evaluator won't fold (bool, hex address/bytesN literals, string
///      packing): constantVarEvmWord().
///
/// RULE (never violate): a fold happens only when solc evaluated the WHOLE
/// expression — never fold "around" a runtime operand. A fold that swallows a
/// runtime-reverting subexpression is a soundness bug; see the
/// `-type(intN).min` fast-path bug (guard test_const_negate_typemin) and the
/// missing-revert-under-fold class (test_dce_reverting_subexpr*).

#include "awst/Node.h"

#include <libsolutil/Numeric.h>

#include <memory>
#include <optional>

namespace solidity::frontend
{
class Expression;
class VariableDeclaration;
}

namespace puyasol::builder
{

class SolcConstFold
{
public:
	/// Checked integer facts for analyses that do not emit AWST.
	static std::optional<solidity::bigint> integerValue(solidity::frontend::Expression const& _expr);

	/// A constant VariableDeclaration's value as the 32-byte EVM word inline
	/// assembly observes: bytesN values left-aligned per the DECLARED type,
	/// string literals packed left-aligned, bool as 0/1. Backed by solc's
	/// ConstantEvaluator (which itself recurses through chained constants and
	/// constant arithmetic); the literal fast-paths cover what it won't fold.
	/// nullopt = not a compile-time-resolvable constant.
	static std::optional<solidity::u256> constantVarEvmWord(
		solidity::frontend::VariableDeclaration const& _varDecl);

	/// Constant address through parentheses, constant declarations and lossless
	/// address/integer conversions. Unsupported or potentially trapping expressions
	/// return nullopt; never infer a value from source spelling. With
	/// `_throughContracts` a contract-typed expression (`I(address(4))`, a
	/// constant holding one) yields the address it converts.
	static std::optional<solidity::u256> constantAddress(
		solidity::frontend::Expression const& _expression, bool _throughContracts = false);
};

} // namespace puyasol::builder
