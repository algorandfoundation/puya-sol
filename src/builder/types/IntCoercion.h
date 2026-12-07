#pragma once

/// @file IntCoercion.h
/// Solidity integer carriers: sign extension, width masks, canonical
/// constants, solc integer conversions and checked narrowing to uint64.

#include "awst/Node.h"

#include <libsolutil/Numeric.h>

#include <memory>
#include <string>
#include <utility>
#include <vector>

namespace solidity::frontend
{
class Expression;
class Type;
}

namespace puyasol::builder
{
class TypeMapper;

/// 2^256 as a decimal string — used across the compiler for modular wrapping,
/// sign extension, and overflow detection.
inline constexpr char const* kPow2_256 =
	"115792089237316195423570985008687907853269984665640564039457584007913129639936";

/// 2^255 as a decimal string — the signed 256-bit boundary (|type(int256).min| and the
/// sign-bit threshold).
inline constexpr char const* kHalfMax_256 =
	"57896044618658097711785492504343953926634992332820282019728792003956564819968";

/// 2^256 as a biguint IntegerConstant, the modulus of 256-bit wrapping.
inline std::shared_ptr<awst::IntegerConstant> makePow256(
	awst::SourceLocation const& _loc)
{
	return awst::makeIntegerConstant(kPow2_256, _loc, awst::WType::biguintType());
}

class IntCoercion
{
public:
	/// Sign-extend an N-bit signed integer to 256-bit two's complement through
	/// signExtendBytes (N = 256: unchanged); a width that is not whole bytes throws.
	static std::shared_ptr<awst::Expression> signExtendToUint256(
		std::shared_ptr<awst::Expression> _value,
		unsigned _bits,
		awst::SourceLocation const& _loc
	);

	/// The low `_n` bytes of a value below 2^256 under their top bit repeated:
	/// its sign extension from `8 * _n` bits, 32 bytes when negative, else the `_n` bytes.
	static std::shared_ptr<awst::Expression> signExtendBytes(
		std::shared_ptr<awst::Expression> _value, int _n, awst::SourceLocation const& _loc);

	/// The low 64 bits of a value below 2^256 (a Solidity integer): the
	/// 32-byte word's last 8 bytes when its width is not known.
	static std::shared_ptr<awst::Expression> wordToUInt64(
		std::shared_ptr<awst::Expression> _value, awst::SourceLocation const& _loc);

	/// Sign-extend an N-bit (N<64) signed value held in a uint64 to the 64-bit
	/// two's-complement form. Input must be in [0, 2^N-1] (e.g. the raw result
	/// of decoding a packed arc4.intN field). If the N-bit sign bit is set, adds
	/// (2^64 − 2^N) to set the high bits; the sum stays < 2^64 for all inputs.
	static std::shared_ptr<awst::Expression> signExtendToUint64(
		std::shared_ptr<awst::Expression> _value,
		unsigned _bits,
		awst::SourceLocation const& _loc
	);

	/// Canonicalise an UNSIGNED sub-256 biguint to its type width: `value mod 2^bits`. The dual of
	/// signExtendToUint256 for the unsigned side — every width-GROWING op (shift-left, `~`, unchecked
	/// wrap, signed→unsigned cast) must apply it so the value stays in [0, 2^bits-1] and a downstream
	/// CHECKED consumer / `<= type(uintN).max` compare doesn't see a non-canonical value. Callers guard
	/// `bits < 256` (2^256 is a no-op / overflows u256).
	static std::shared_ptr<awst::Expression> maskUnsignedToWidth(
		std::shared_ptr<awst::Expression> _value,
		unsigned _bits,
		awst::SourceLocation const& _loc
	);

	/// Return {2^bits, 2^(bits-1)} as decimal strings for an N-bit integer type — the
	/// modulus (two's-complement wrap) and the INT_MIN / sign-bit boundary that the signed
	/// arith / negate / inc-dec / div-mod / exp paths all need. Centralises the bits==256
	/// special case (u256(1)<<256 overflows u256, so kPow2_256 / kHalfMax_256 are used).
	static std::pair<std::string, std::string> pow2NAndHalf(unsigned _bits);

	/// Bool expression "is this signed value negative?" — `value >= 2^(bits-1)`, for a value
	/// already in canonical two's-complement biguint form. The single source for the sign-bit
	/// test of the signed arith / div-mod / shift / assembly-Yul paths. `value` is compared once (callers pass a var/temp if they reference it
	/// again). bits==256 uses kHalfMax_256 (2^256 overflows u256).
	static std::shared_ptr<awst::Expression> isNegativeSigned(
		std::shared_ptr<awst::Expression> _value,
		unsigned _bits,
		awst::SourceLocation const& _loc
	);

	/// The operand of an unsigned comparison that orders two's-complement values as signed ones: `_value` with
	/// its sign bit flipped. `_value` is a canonical 256-bit word as biguint (`_biguint`) or a 64-bit one as uint64.
	static std::shared_ptr<awst::Expression> signedOrderOperand(
		std::shared_ptr<awst::Expression> _value,
		bool _biguint,
		awst::SourceLocation const& _loc
	);

	/// Coerce a binary-op integer operand (built from `_srcSol`) to the operation's
	/// `commonType` (`_commonW` = its mapped wtype), producing a CANONICAL value at the
	/// common width: the explicit convertInteger from `_srcSol` to itself, carried as
	/// `_commonW`. For a literal operand (RationalNumberType, `_srcSol` not an
	/// IntegerType) the wtype conversion alone yields the canonical form (a negative
	/// biguint constant narrows to its low 64-bit two's complement). Lets the binary-op
	/// dispatch hand `compare()`/`binary_op` uniform same-width canonical operands —
	/// the single solc-`commonType`-driven point.
	static std::shared_ptr<awst::Expression> coerceToCommonInt(
		std::shared_ptr<awst::Expression> _value,
		solidity::frontend::Type const* _srcSol,
		awst::WType const* _commonW,
		awst::SourceLocation const& _loc
	);

	/// Emit a canonical AWST integer constant from a 256-bit two's-complement value
	/// for an N-bit Solidity integer type. Centralises the "solc value -> canonical
	/// constant" rule shared by SolExpression::lowerLiteral, foldTyped and
	/// type(T).min/max: N<=64 -> low 64-bit TC
	/// (uint64 wtype, e.g. int8 -1 -> 0xff..ff), N>64 -> 256-bit TC (biguint wtype).
	/// `_tcValue` is the value already in 256-bit two's complement (as solc's
	/// literalValue() / IntegerType::min() return it for negatives).
	static std::shared_ptr<awst::Expression> canonicalIntConstant(
		solidity::u256 const& _tcValue,
		unsigned _bits,
		awst::SourceLocation const& _loc
	);

	/// Emit an integer constant from a non-fractional rational constant's value
	/// (`RationalNumberType::literalValue()`, a 256-bit two's complement u256),
	/// promoting `_mappedType` from uint64 to biguint when the magnitude overflows
	/// uint64. Shared by SolExpression::lowerLiteral (number literals) and foldAnnotated (folded
	/// constant binary ops) — both width-less rationals, distinct from the
	/// fixed-width `canonicalIntConstant` above.
	static std::shared_ptr<awst::Expression> rationalIntConstant(
		solidity::u256 const& _value,
		awst::WType const* _mappedType,
		awst::SourceLocation const& _loc
	);

	/// If solc folded `_expr` to a NON-FRACTIONAL rational (the expression's
	/// annotation type is RationalNumberType), emit its value as a typed AWST
	/// IntegerConstant (uint64/biguint per the mapped type, negative values in
	/// 256-bit two's complement per RationalNumberType::literalValue). Returns
	/// nullptr when the expression is not a solc-folded integer constant —
	/// callers then lower the expression normally.
	static std::shared_ptr<awst::Expression> foldAnnotated(
		solidity::frontend::Expression const& _expr,
		TypeMapper& _typeMapper,
		awst::SourceLocation const& _loc);

	/// Fold a declared integer expression using solc's checked ConstantEvaluator.
	/// Solc rejects overflowing intermediates and unsupported expressions; normal
	/// lowering then preserves checked reverts or unchecked wrapping. The final
	/// value must also fit the expression's annotated integer type.
	static std::shared_ptr<awst::Expression> foldTyped(
		solidity::frontend::Expression const& _expr,
		awst::SourceLocation const& _loc);

	/// Sign-extend a decoded signed sub-256 *array element* from its raw N-bit
	/// two's complement to the canonical 256-bit biguint, matching how scalar
	/// signed params are decoded — so `a[i]` compares/arithmetics equal to a
	/// scalar of the same type. No-op (returns `_value` unchanged) for unsigned,
	/// `int256` (already canonical), `<=64`-bit (uint64-backed, which carry their
	/// own sign handling) and non-integer element types. `_solElemType` is the
	/// Solidity element type; UDVTs are unwrapped to their underlying type.
	static std::shared_ptr<awst::Expression> signExtendSignedElement(
		std::shared_ptr<awst::Expression> _value,
		solidity::frontend::Type const* _solElemType,
		awst::SourceLocation const& _loc
	);

	/// Defense-in-depth tripwire: at sites lowering a
	/// SOLIDITY implicit conversion, hard-error when solc's own
	/// `isImplicitlyConvertibleTo` disagrees the pair is legal. The source
	/// program type-checked, so a trip means OUR plumbing picked the wrong
	/// src/target types (the annotation-mixup class behind past sign-extend /
	/// widening bugs) — fail at compile time, not as a runtime divergence.
	/// No-op when either type is null. `_site` tags the caller for the message.
	static void assertImplicitlyConvertible(
		solidity::frontend::Type const* _srcSolType,
		solidity::frontend::Type const* _tgtSolType,
		awst::SourceLocation const& _loc,
		char const* _site
	);

	/// solc's integer conversion from `_source` to `_target`, carried as `_targetW` (uint64 or
	/// biguint). A signed source that widens is sign-extended from its own width; that is all
	/// an implicit conversion (widening or same type) needs, and nothing else is emitted for
	/// one. An explicit conversion also canonicalises a signed target from its width and masks
	/// an unsigned target unless the source is an unsigned integer no wider than it. A
	/// non-integer source (bytes, address, literal) counts as sign-changing and narrowing.
	static std::shared_ptr<awst::Expression> convertInteger(
		std::shared_ptr<awst::Expression> _value,
		solidity::frontend::Type const* _source,
		solidity::frontend::Type const* _target,
		awst::WType const* _targetW,
		awst::SourceLocation const& _loc,
		bool _explicit
	);

	/// Truncate an array index to uint64 with an out-of-bounds PRE-check: a wide (biguint) index
	/// >= 2^64 reverts (it can't be a valid index) rather than silently truncating its high bits.
	/// Asserts (pushed to `_preStmts`) before truncating. Use at every array index-access site.
	/// When supplied, the logical length is checked even if the element value is discarded.
	static std::shared_ptr<awst::Expression> checkedIndexToUint64(
		std::vector<std::shared_ptr<awst::Statement>>& _preStmts,
		std::shared_ptr<awst::Expression> _idx,
		awst::SourceLocation const& _loc,
		std::shared_ptr<awst::Expression> _length = nullptr
	);

	/// Check solc's 64-bit allocation-length ceiling before narrowing. The
	/// allocation emitter additionally checks its AVM representation capacity.
	static std::shared_ptr<awst::Expression> checkedAllocationSizeToUint64(
		std::vector<std::shared_ptr<awst::Statement>>& pre,
		std::shared_ptr<awst::Expression> size, awst::SourceLocation const& loc);

	/// Truncate a MONETARY amount (`.transfer`/`.send`/`{value:}`/ASA amount) to
	/// uint64 with an overflow PRE-check: a biguint amount >= 2^64 reverts rather
	/// than silently sending `amount mod 2^64` microAlgos/units — the AVM amount
	/// field is uint64, so a >2^64 value can't be represented and truncating it
	/// is a real money bug (`transfer(100 ether)` would send 1e20 mod 2^64). Asserts
	/// (pushed to `_preStmts`) before truncating; uint64 amounts pass through.
	static std::shared_ptr<awst::Expression> checkedAmountToUint64(
		std::vector<std::shared_ptr<awst::Statement>>& _preStmts,
		std::shared_ptr<awst::Expression> _amount,
		awst::SourceLocation const& _loc
	);
};

} // namespace puyasol::builder
