#pragma once

#include <map>

#include "builder/ast/SolFunctionCall.h"

#include <optional>
#include <set>
#include <vector>

namespace puyasol::builder
{
class TypeMapper;
struct ResolvedCall;

/// Internal function calls: direct calls, library calls, free functions,
/// super calls, base internal calls, using-for directive calls.
/// Builds a SubroutineCallExpression targeting the resolved function.
class SolInternalCall: public SolFunctionCall
{
public:
	using SolFunctionCall::SolFunctionCall;
	std::shared_ptr<awst::Expression> toAwst();
	std::shared_ptr<awst::Expression> toReferenceAwst();
	/// Whether the call's memory results come back as references (memory offsets), not values: every memory result
	/// of an internal call (Solidity passes memory by reference), and a memory result that may not fit one value
	/// (memoryObjectMayExceedOneValue) of a public library function this program runs in place.
	static bool hasReferenceReturns(solidity::frontend::FunctionCall const& call, TypeMapper& types);
	/// The type toReferenceAwst's result has, found without lowering anything: the offset type (uint64) for a
	/// memory result the function holds by reference. nullptr for a call no subroutine of this program
	/// answers (an intrinsic, an external function pointer): its result is a value.
	awst::WType const* resultCarrier();
	/// A public library function this program runs in place (a DELEGATECALL on EVM, not --link-library).
	static bool runsLibraryInPlace(solidity::frontend::FunctionCall const& call, TypeMapper& types);
	/// toAwst (`references`: toReferenceAwst) with each result the callee returns as the whole Yul word
	/// (ReturnWireElem::word) left that word, a biguint. The other two give the value solc's use of it cleans to.
	std::shared_ptr<awst::Expression> toWordsAwst(bool references = false);
	/// The results of `call` the callee returns as the whole word.
	static std::vector<bool> wordResults(ContractContext& ctx, solidity::frontend::FunctionCall const& call);

private:
	/// What answers the call.
	struct Callee;
	/// Found without lowering anything: lowerCall and what is asked about the call's results follow it.
	Callee callee();
	/// The results the callee returns as the whole word.
	std::vector<bool> resultWords();
	/// `result` with those results cleaned.
	std::shared_ptr<awst::Expression> cleanWords(std::shared_ptr<awst::Expression> result);
	/// lowerCall's `result` as toAwst gives it (`references`: as toReferenceAwst does).
	std::shared_ptr<awst::Expression> finishResult(std::shared_ptr<awst::Expression> result, bool references);
	/// The call, its memory results as the callee returns them.
	std::shared_ptr<awst::Expression> lowerCall();
	/// An in-place library call's memory result offsets replaced by deep copies; any other result unchanged.
	std::shared_ptr<awst::Expression> ownLibraryResults(std::shared_ptr<awst::Expression> result);
	/// An in-place library call in a program whose assembly reads return data: the return data cleared before the
	/// call and set after it to the ABI encoding of its results, as the DELEGATECALL leaves it.
	std::shared_ptr<awst::Expression> libraryReturnData(std::shared_ptr<awst::Expression> result);
	/// The function a pointer call reaches when the pointer is a local assigned once, from a function: the call
	/// is then that function's, with the conventions of a direct call. A mutable local must read its runtime
	/// pointer, even before the first syntactically encountered write or through a branch or loop.
	std::optional<ResolvedCall> stablePointerCall(
		solidity::frontend::Expression const& _callee, solidity::frontend::FunctionType const& _type);
	/// A call through a pointer read at run time: every function-valued expression but a stable pointer
	/// (stablePointerCall) takes this argument lowering and dispatch.
	std::shared_ptr<awst::Expression> buildFunctionPointerCall(
		solidity::frontend::Expression const& _callee,
		solidity::frontend::FunctionType const& _type);

	/// Build the SubroutineCallExpression with arguments and type coercion; the
	/// result type is `_funcDef`'s internal return type.
	std::shared_ptr<awst::Expression> buildSubroutineCall(
		awst::SubroutineTarget _target, solidity::frontend::FunctionDefinition const* _funcDef);

	// ── buildSubroutineCall phases ──────────────────────────────────────
	/// Bind source operands in the selected solc codegen's evaluation order.
	void buildSequencedArgs(
		std::vector<awst::CallArg>& args,
		solidity::frontend::FunctionDefinition const* _funcDef,
		awst::SubroutineTarget const* target = nullptr);

};

} // namespace puyasol::builder
