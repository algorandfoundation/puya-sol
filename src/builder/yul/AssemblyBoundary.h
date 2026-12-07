#pragma once

#include "builder/context/TranslationContext.h"

namespace solidity::frontend { class Block; }

namespace puyasol::builder
{

/// A narrow declaration of ProgramPlan::assemblyWords keeps its whole Yul word for the lifetime of the
/// declaration. Cleanup belongs to a typed read, never to assembly-block exit. A value solc moves into it without
/// cleaning (ContractContext::assemblyWord) is its word, wrapped as an assemblyScalarCopy.
bool isAssemblyScalarCopy(awst::WType const* type);
std::shared_ptr<awst::Expression> asAssemblyScalarCopy(
	std::shared_ptr<awst::Expression> word, awst::SourceLocation const& loc);
std::shared_ptr<awst::Expression> assemblyScalarCopy(
	ContractContext& ctx, solidity::frontend::VariableDeclaration const& destination,
	solidity::frontend::Expression const& source, awst::SourceLocation const& loc);

/// The variable that holds `declaration`'s word in `scope` (a biguint), or "" when it has none.
std::string assemblyWordName(Context const& scope, solidity::frontend::VariableDeclaration const& declaration);

/// The results the body built in `function` returns as the whole word (FunctionReturnPlan, ReturnWireElem::word):
/// none unless the body is built as an internal subroutine, which returns the plan's caller carriers.
std::vector<bool> wordResultPositions(FunctionContext const& function);

std::shared_ptr<awst::Expression> readAssemblyScalar(
	Context const& scope, TypeMapper& mapper,
	solidity::frontend::VariableDeclaration const& declaration,
	awst::SourceLocation const& loc,
	std::vector<std::shared_ptr<awst::Statement>>& out);

std::shared_ptr<awst::Statement> writeAssemblyScalar(
	Context const& scope, TypeMapper& mapper,
	solidity::frontend::VariableDeclaration const& declaration,
	std::shared_ptr<awst::Expression> value, awst::SourceLocation const& loc);

/// Whether `function` has a calldata frame for `body`, and the declarations that live in it. These are facts of
/// the source, so a rule that runs before the body is lowered (the parameter shadows) can ask them; idempotent.
void declareCalldataFrame(FunctionContext& function, solidity::frontend::Block const& body);

/// The calldata of a constructor (empty), fallback or receive frame, which sets it itself, and the coordinates of a
/// fallback's parameter: the whole calldata. Returns the variables it sets.
std::vector<awst::SubroutineArgument> setOwnCalldata(FunctionContext& function, awst::SourceLocation const& loc,
	std::vector<std::shared_ptr<awst::Statement>>& out);

/// Register the declaration bindings before lowering any control-flow path.
/// Parameter/return word initialization dominates the entire emitted body.
void prepareAssemblyBoundary(FunctionContext& function,
	solidity::frontend::Block const& body,
	std::vector<std::shared_ptr<awst::Statement>>& prelude);

/// The calldata frame part of prepareAssemblyBoundary alone, for a frame that does not lower `body`: an ABI entry
/// that forwards to its private carrier builds the calldata the carrier takes. The carrier binds the words of its
/// parameters and named results, which the entry does not assign.
void prepareCalldataFrame(FunctionContext& function,
	solidity::frontend::Block const& body,
	std::vector<std::shared_ptr<awst::Statement>>& prelude);

/// Physical internal-call companions; ABI entry signatures remain unchanged.
void appendCalldataParameters(CallBoundaryPlan const& plan,
	std::vector<awst::SubroutineArgument>& args, awst::SourceLocation const& loc);

} // namespace puyasol::builder
