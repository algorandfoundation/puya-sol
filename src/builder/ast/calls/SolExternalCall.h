#pragma once

#include "builder/ast/SolFunctionCall.h"
#include "builder/types/TargetProfile.h"

namespace puyasol::builder
{

/// External interface/contract calls via inner app transactions.
/// Builds method selector, encodes arguments, submits inner appl transaction.
class SolExternalCall: public SolFunctionCall
{
public:
	using SolFunctionCall::SolFunctionCall;
	std::shared_ptr<awst::Expression> toAwst();
	/// --link-library: the library function a call DELEGATECALLs to its
	/// deployed app (external or public, any mutability), else null.
	static solidity::frontend::FunctionDefinition const* linkedLibrary(
		TargetProfile const&, solidity::frontend::FunctionCall const&);

private:
	std::shared_ptr<awst::Expression> linkedLibraryCall(solidity::frontend::FunctionDefinition const&);
};

} // namespace puyasol::builder
