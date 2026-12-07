#pragma once

#include "builder/ast/SolFunctionCall.h"

namespace puyasol::builder
{

/// abi.encode(), abi.encodePacked(), abi.encodeCall(),
/// abi.encodeWithSelector(), abi.encodeWithSignature().
/// Also bytes.concat/string.concat, using the same packed encoder.
/// Retains evaluated operands and encodes their live contents into the arena.
class SolAbiEncode: public SolFunctionCall
{
public:
	using SolFunctionCall::SolFunctionCall;
	std::shared_ptr<awst::Expression> toAwst();
	std::shared_ptr<awst::Expression> toReferenceAwst();
	/// Calldata of a call through the encoded function's native route: also
	/// each operand as `_parameters` take it, into `_values`, when all of them
	/// decode to their own value (else none: the route decodes the encoding).
	std::shared_ptr<awst::Expression> toRouteAwst(
		std::vector<solidity::frontend::Type const*> const& _parameters,
		std::vector<std::shared_ptr<awst::Expression>>& _values);

private:
	/// One encoding as it is built: the call's kind, the operands as evaluated,
	/// and the selector or signature that leads them.
	struct Encoding;
	std::shared_ptr<awst::Expression> build(bool reference,
		std::vector<solidity::frontend::Type const*> const* _parameters = nullptr,
		std::vector<std::shared_ptr<awst::Expression>>* _values = nullptr);
	/// The call's kind and what it implies: packed, led by a selector, of a size the types bound.
	Encoding planEncoding(bool _reference);
	/// The selector (`abi.encodeCall`, `abi.encodeWithSelector`) or the signature to hash
	/// (`abi.encodeWithSignature`), then the operands' sources and encoding types.
	void evaluateSelector(Encoding& _encoding);
	/// Evaluate every operand in order, retaining memory pointers and captured storage handles;
	/// with `_parameters`, also each operand as the native route takes it, into `_values`.
	void captureOperands(Encoding& _encoding,
		std::vector<solidity::frontend::Type const*> const* _parameters,
		std::vector<std::shared_ptr<awst::Expression>>* _values);
	/// `keccak256(signature)[0:4]` once every argument ran; `_temporary` is the legacy
	/// pipeline's scratch copy above the result.
	void hashSignature(Encoding& _encoding, std::shared_ptr<awst::Expression> _temporary);
	/// A bounded encoding whose memory addresses are unobservable: the bytes, or their spill.
	std::shared_ptr<awst::Expression> encodeValue(Encoding& _encoding);
	/// The encoding written into the memory arena: its pointer, bytes or forwarded payload.
	std::shared_ptr<awst::Expression> encodeArena(Encoding& _encoding);
};

} // namespace puyasol::builder
