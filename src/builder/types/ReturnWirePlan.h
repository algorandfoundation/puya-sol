#pragma once

/// @file ReturnWirePlan.h
/// Return representations derived from solc declarations. TypeMapper owns one
/// immutable signature plan per function; body builders and call sites share it.
/// Element planning is also shared with generated getters and ABI decoding.

#include <memory>
#include <vector>

namespace solidity::frontend { class Type; }
namespace puyasol::awst { class WType; struct Expression; struct Statement; struct SourceLocation; }

namespace puyasol::builder
{

class TypeMapper;

/// Internal calldata references retain coordinates and their immutable byte view.
/// Coordinates are uint64 in a narrow-calldata program (ProgramPlan::narrowCalldata).
awst::WType const* calldataReferenceType(bool narrow);
bool isCalldataReferenceType(awst::WType const* type);

struct ReturnWireElem
{
	awst::WType const* nativeType = nullptr;   // element type in method.returnType (post promotion)
	awst::WType const* wireType = nullptr;     // ABI wire type
	bool isSigned = false;                     // sign-extend to 256 bits before encode
	unsigned bits = 0;                         // declared width (wire width + asm mod-wrap + mask)
	bool encoded = false;                      // biguint/array element → needs ARC4Encode
	bool masked = false;                       // unsigned sub-word (uint64 native) → mask to `bits`
	bool word = false;                         // the whole Yul word, a biguint (ProgramPlan::wordBoundaries)
};

struct FunctionReturnPlan
{
	awst::WType const* nativeType = nullptr;   // body / modifier-chain representation
	awst::WType const* internalType = nullptr; // nativeType, arena returns as offsets (needsPrivateCarrier)
	awst::WType const* wireType = nullptr;     // outer ABI method representation
	std::vector<ReturnWireElem> elements;
	std::vector<ReturnWireElem> internalElements;
	/// Every internal callable of the function (the method of a free or library
	/// function, private carrier, super/base copy) and every internal
	/// call agree on this: internalType with each signed integer of 64 bits or
	/// less at its solc carrier (uint64). abiReturnNativeType's 256-bit
	/// two's-complement biguint exists only at the ABI entry (nativeType).
	awst::WType const* callerType = nullptr;
	std::vector<ReturnWireElem> callerElements;
};

ReturnWireElem planReturnElement(
	TypeMapper& _types,
	solidity::frontend::Type const* _solType,
	awst::WType const* _nativeType);

/// ABI return integers use canonical 256-bit two's complement when signed.
awst::WType const* abiReturnNativeType(
	TypeMapper& _types, solidity::frontend::Type const* _solType);

/// Transform ONE return value per its ReturnWireElem plan. By default this
/// produces the ABI wire form. With `_wire=false`, it performs only the
/// native normalization needed before a modifier chain (signed extension,
/// sub-word masking, numeric promotion, and assembly wrapping).
/// (build-time return encoding). masked → bitAnd to width;
/// signed → signExtendToUint256 then ARC4Encode(arc4.uint256); unsigned biguint →
/// ARC4Encode(arc4.uintN) (with `% 2^N` first when `_asmWrap`, since Yul is
/// unchecked); array → ARC4Encode(arc4 array); everything else passes through.
/// Shared by direct return construction and modifier-chain normalization.
std::shared_ptr<awst::Expression> encodeReturnElement(
	std::shared_ptr<awst::Expression> _value,
	ReturnWireElem const& _plan,
	awst::SourceLocation const& _loc,
	bool _asmWrap = false,
	bool _wire = true
);

/// Transform a whole return VALUE (scalar or tuple) per the per-element plan.
/// Handles a scalar or a tuple (literal, conditional or opaque), snapshotting
/// a tuple before component adaptation into a temp appended to `_prepend`. Returns
/// the (possibly new) value; the caller inserts `_prepend` before the return.
std::shared_ptr<awst::Expression> encodeReturnValue(
	TypeMapper& _typeMapper,
	std::shared_ptr<awst::Expression> _value,
	std::vector<ReturnWireElem> const& _plan,
	awst::SourceLocation const& _loc,
	std::vector<std::shared_ptr<awst::Statement>>& _prepend,
	bool _asmWrap = false,
	bool _wire = true
);

} // namespace puyasol::builder
