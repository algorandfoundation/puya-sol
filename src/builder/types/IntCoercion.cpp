/// @file IntCoercion.cpp
/// Solidity integer carrier conversions.

#include "builder/types/IntCoercion.h"
#include "builder/types/TypeCoercion.h"
#include "builder/types/SolIntType.h"
#include "builder/solc/SolcConstFold.h"
#include "builder/solc/SolcTypes.h"
#include "builder/types/TypeMapper.h"

#include <boost/multiprecision/cpp_int.hpp>
#include <libsolidity/ast/AST.h>
#include <libsolidity/ast/TypeProvider.h>
#include <libsolidity/ast/Types.h>
#include <libsolutil/Numeric.h>

#include <liblangutil/Exceptions.h>

namespace puyasol::builder
{

std::shared_ptr<awst::Expression> IntCoercion::signExtendToUint256(
	std::shared_ptr<awst::Expression> _value,
	unsigned _bits,
	awst::SourceLocation const& _loc
)
{
	_value = TypeCoercion::coerceScalar(std::move(_value), awst::WType::biguintType(), _loc);
	if (_bits == 256) return _value;
	solAssert(_bits > 0 && _bits < 256, "sign extension from a width outside 1..255 bits");
	if (_bits % 8 != 0) throw std::logic_error("sign extension from a width that is not a whole number of bytes");
	return signExtendBytes(std::move(_value), static_cast<int>(_bits / 8), _loc);
}

std::shared_ptr<awst::Expression> IntCoercion::signExtendBytes(
	std::shared_ptr<awst::Expression> _value, int _n, awst::SourceLocation const& _loc)
{
	auto bytes = awst::makeAsBytes(std::move(_value), _loc);
	auto const max = awst::maxByteWidth(*bytes);
	auto low = awst::makeEvalOnce(awst::staticByteWidth(*bytes) || (max && *max <= _n)
		? awst::makeLowBytes(std::move(bytes), _n, _loc)
		: awst::makeExtract(awst::makeFittingWord32(std::move(bytes), _loc), 32 - _n, _n, _loc), _loc);
	auto negative = awst::makeNumericCompare(awst::makeGetbit(low, awst::makeZero(_loc), _loc),
		awst::NumericComparison::Ne, awst::makeZero(_loc), _loc);
	// Negative: the fill in front of the low bytes (the same constant as the other sign fills). Otherwise the low
	// bytes are the number already. One arm, so the code after it stays one block that Puya can share between methods.
	auto extended = awst::makeConcat(awst::makeBytesConstant(std::vector<uint8_t>(static_cast<size_t>(32 - _n),
		uint8_t{0xff}), _loc), low, _loc);
	return awst::makeAsBiguint(awst::makeConditional(std::move(negative), std::move(extended), low,
		awst::WType::bytesType(), _loc), _loc);
}

std::shared_ptr<awst::Expression> IntCoercion::wordToUInt64(
	std::shared_ptr<awst::Expression> _value, awst::SourceLocation const& _loc)
{
	auto const max = awst::maxByteWidth(*awst::makeAsBytes(_value, _loc));
	if (awst::staticByteWidth(*awst::makeAsBytes(_value, _loc)) || (max && *max <= 8))
		return awst::makeBiguintToUInt64(std::move(_value), _loc);
	return awst::makeWord32ToUInt64(awst::makeFittingWord32(std::move(_value), _loc), _loc);
}

std::shared_ptr<awst::Expression> IntCoercion::signExtendToUint64(
	std::shared_ptr<awst::Expression> _value,
	unsigned _bits,
	awst::SourceLocation const& _loc
)
{
	if (_bits == 0 || _bits >= 64) return _value;
	// masked | (sign bit * upper ones), branch-free; the source is evaluated once.
	uint64_t const mask = (uint64_t{1} << _bits) - 1;
	auto masked = awst::makeEvalOnce(awst::makeMaskToBits(std::move(_value), static_cast<int>(_bits), _loc), _loc);
	auto sign = awst::makeUInt64BinOp(masked, awst::UInt64BinaryOperator::RShift,
		awst::makeIntegerConstant(uint64_t{_bits - 1}, _loc), _loc);
	return awst::makeUInt64BinOp(masked, awst::UInt64BinaryOperator::BitOr,
		awst::makeUInt64BinOp(std::move(sign), awst::UInt64BinaryOperator::Mult,
			awst::makeIntegerConstant(~mask, _loc), _loc), _loc);
}

std::shared_ptr<awst::Expression> IntCoercion::maskUnsignedToWidth(
	std::shared_ptr<awst::Expression> _value,
	unsigned _bits,
	awst::SourceLocation const& _loc
)
{
	// Canonicalise an unsigned sub-256 biguint to its width: `value mod 2^bits`. Callers guard
	// `bits < 256` (the 256-bit case is a no-op and `u256(1) << 256` overflows). The dual of
	// signExtendToUint256 for the unsigned side.
	return awst::makeBigUIntBinOp(
		std::move(_value), awst::BigUIntBinaryOperator::Mod,
		awst::makeIntegerConstant((solidity::u256(1) << _bits).str(), _loc, awst::WType::biguintType()),
		_loc);
}

std::pair<std::string, std::string> IntCoercion::pow2NAndHalf(unsigned _bits)
{
	// 2^N (wrap modulus) and 2^(N-1) (signed sign-bit / INT_MIN boundary). u256(1) << 256
	// overflows, so the full-width case uses the centralised literals.
	if (_bits == 256)
		return {kPow2_256, kHalfMax_256};
	return {(solidity::u256(1) << _bits).str(), (solidity::u256(1) << (_bits - 1)).str()};
}

std::shared_ptr<awst::Expression> IntCoercion::isNegativeSigned(
	std::shared_ptr<awst::Expression> _value,
	unsigned _bits,
	awst::SourceLocation const& _loc
)
{
	// Negative iff the sign bit is set: value >= 2^(bits-1), for a canonical two's-complement
	// biguint value. pow2NAndHalf handles the bits==256 overflow case.
	auto threshold = awst::makeIntegerConstant(
		pow2NAndHalf(_bits).second, _loc, awst::WType::biguintType());
	return awst::makeNumericCompare(
		std::move(_value), awst::NumericComparison::Gte, std::move(threshold), _loc);
}

std::shared_ptr<awst::Expression> IntCoercion::signedOrderOperand(
	std::shared_ptr<awst::Expression> _value,
	bool _biguint,
	awst::SourceLocation const& _loc
)
{
	if (_biguint)
		return awst::makeBigUIntBinOp(std::move(_value), awst::BigUIntBinaryOperator::BitXor,
			awst::makeIntegerConstant(kHalfMax_256, _loc, awst::WType::biguintType()), _loc);
	return awst::makeUInt64BinOp(std::move(_value), awst::UInt64BinaryOperator::BitXor,
		awst::makeIntegerConstant("9223372036854775808", _loc), _loc); // 2^63
}

std::shared_ptr<awst::Expression> IntCoercion::coerceToCommonInt(
	std::shared_ptr<awst::Expression> _value,
	solidity::frontend::Type const* _srcSol,
	awst::WType const* _commonW,
	awst::SourceLocation const& _loc
)
{
	// A literal (RationalNumberType, not an IntegerType) is canonical once re-carried.
	if (!SolIntType::fromSol(_srcSol))
		return TypeCoercion::coerceScalar(std::move(_value), _commonW, _loc);
	return convertInteger(std::move(_value), _srcSol, _srcSol, _commonW, _loc, /*explicit*/ true);
}

std::shared_ptr<awst::Expression> IntCoercion::convertInteger(
	std::shared_ptr<awst::Expression> _value,
	solidity::frontend::Type const* _source,
	solidity::frontend::Type const* _target,
	awst::WType const* _targetW,
	awst::SourceLocation const& _loc,
	bool _explicit
)
{
	auto const target = SolIntType::fromSol(_target);
	bool const wide = _targetW == awst::WType::biguintType();
	if (!_value || !target || (!wide && _targetW != awst::WType::uint64Type())) return _value;
	auto const source = SolIntType::fromSolOrEnum(_source);
	bool const widensSigned = source && source->isSigned && source->bits < target->bits;
	// A negative literal (`int8 x; x += -3`) arrives as a 256-bit constant: it takes the 64-bit carrier here.
	if (!_explicit)
		assertImplicitlyConvertible(_source, _target, _loc, "convertInteger");
	if (!_explicit && !widensSigned)
		return !wide && _value->wtype == awst::WType::biguintType()
			? TypeCoercion::coerceScalar(std::move(_value), _targetW, _loc) : _value;
	_value = TypeCoercion::coerceScalar(std::move(_value), _targetW, _loc);
	auto extend = [&](unsigned bits) {
		return wide ? signExtendToUint256(std::move(_value), bits, _loc)
			: signExtendToUint64(std::move(_value), bits, _loc);
	};
	// A canonical carrier already holds the wider value; only a carrier change extends.
	if (widensSigned) return (source->bits > 64) == wide ? _value : extend(source->bits);
	if (target->isSigned) return extend(target->bits);
	if (source && !source->isSigned && source->bits <= target->bits) return _value;
	if (wide && target->bits < 256)
		return maskUnsignedToWidth(std::move(_value), target->bits, _loc);
	if (!wide && target->bits < 64)
		return awst::makeMaskToBits(std::move(_value), static_cast<int>(target->bits), _loc);
	return _value;
}

std::shared_ptr<awst::Expression> IntCoercion::canonicalIntConstant(
	solidity::u256 const& _tcValue,
	unsigned _bits,
	awst::SourceLocation const& _loc
)
{
	if (_bits <= 64)
	{
		// Low 64-bit two's complement: 0xff..ff for int8 -1, value as-is for unsigned.
		static solidity::u256 const twoPow64 = solidity::u256(1) << 64;
		solidity::u256 v = _tcValue % twoPow64;
		return awst::makeIntegerConstant(v.str(), _loc, awst::WType::uint64Type());
	}
	// >64 bits: the value is already the canonical 256-bit two's complement.
	return awst::makeIntegerConstant(_tcValue.str(), _loc, awst::WType::biguintType());
}

std::shared_ptr<awst::Expression> IntCoercion::rationalIntConstant(
	solidity::u256 const& _value,
	awst::WType const* _mappedType,
	awst::SourceLocation const& _loc
)
{
	static solidity::u256 const uint64Max("18446744073709551615");
	awst::WType const* wtype =
		(_mappedType == awst::WType::uint64Type() && _value > uint64Max)
			? awst::WType::biguintType()
			: _mappedType;
	return awst::makeIntegerConstant(_value.str(), _loc, wtype);
}

std::shared_ptr<awst::Expression> IntCoercion::signExtendSignedElement(
	std::shared_ptr<awst::Expression> _value,
	solidity::frontend::Type const* _solElemType,
	awst::SourceLocation const& _loc
)
{
	using namespace solidity::frontend;
	// A decoded signed element becomes its carrier's canonical two's
	// complement: 64-bit for N <= 64 (the uint64 tier assumes it), 256-bit for
	// 64 < N < 256; int64 and int256 words already are.
	auto const it = SolIntType::fromSol(_solElemType);
	if (!it || !it->isSigned) return _value;
	if (it->bits < 64) return signExtendToUint64(std::move(_value), it->bits, _loc);
	if (it->bits > 64) return signExtendToUint256(std::move(_value), it->bits, _loc);
	return _value;
}

std::shared_ptr<awst::Expression> IntCoercion::foldAnnotated(
	solidity::frontend::Expression const& _expr,
	TypeMapper& _typeMapper,
	awst::SourceLocation const& _loc)
{
	auto const* ratType = typeAs<solidity::frontend::RationalNumberType>(_expr.annotation().type);
	if (!ratType || ratType->isFractional())
		return nullptr;
	// Solc folded the whole expression to a non-fractional rational; emit its
	// value via the shared helper (promotes uint64→biguint when the magnitude
	// overflows uint64; negatives arrive as 256-bit two's complement).
	return rationalIntConstant(
		ratType->literalValue(nullptr), _typeMapper.map(_expr.annotation().type), _loc);
}

std::shared_ptr<awst::Expression> IntCoercion::foldTyped(
	solidity::frontend::Expression const& _expr,
	awst::SourceLocation const& _loc)
{
	auto const* intType = typeAs<solidity::frontend::IntegerType>(_expr.annotation().type);
	if (!intType)
		return nullptr;
	auto value = SolcConstFold::integerValue(_expr);
	if (!value)
		return nullptr;

	// 256-bit two's complement, the form canonicalIntConstant expects.
	solidity::bigint num = *value;
	if (num < 0)
		num += solidity::bigint(1) << 256;
	return canonicalIntConstant(
		solidity::u256(num), intType->numBits(), _loc);
}

namespace
{

/// Shared body of checkedIndexToUint64 / checkedAmountToUint64: a biguint
/// value is pinned to a `<_tmpPrefix><n>` temp (n drawn from the
/// `_counterKey` NameGen sequence), asserted `< 2^64` with `_message`, and the
/// temp (or a uint64 value, untouched) narrows through coerceScalar.
/// The two public wrappers differ ONLY in those three strings.
std::shared_ptr<awst::Expression> checkedNarrowToUint64(
	std::vector<std::shared_ptr<awst::Statement>>& _preStmts,
	std::shared_ptr<awst::Expression> _value,
	awst::SourceLocation const& _loc,
	char const* _tmpPrefix,
	char const* _counterKey,
	char const* _message
)
{
	if (_value && _value->wtype == awst::WType::biguintType())
	{
		_value = awst::makePinned(_preStmts, _tmpPrefix, _counterKey, std::move(_value), _loc);
		auto fits = awst::makeNumericCompare(awst::makeIntrinsicCall("bitlen", awst::WType::uint64Type(), _loc, {}, {_value}),
			awst::NumericComparison::Lte, awst::makeIntegerConstant(uint64_t{64}, _loc), _loc);
		_preStmts.push_back(awst::makeAssertStatement(std::move(fits), _loc, _message));
	}
	return TypeCoercion::coerceScalar(std::move(_value), awst::WType::uint64Type(), _loc);
}

} // namespace

std::shared_ptr<awst::Expression> IntCoercion::checkedIndexToUint64(
	std::vector<std::shared_ptr<awst::Statement>>& _preStmts,
	std::shared_ptr<awst::Expression> _idx,
	awst::SourceLocation const& _loc,
	std::shared_ptr<awst::Expression> _length
)
{
	// Array index → uint64 with a bounds PRE-check: a wide (biguint) index >= 2^64 is always out of
	// bounds (no AVM array reaches 2^64 elements), so assert it fits in uint64 BEFORE truncating —
	// else `arr[2^128]` silently truncates the high bits and reads arr[low-64-bits] instead of
	// reverting (the downstream `index < length` check only sees the truncated value). Pins to a
	// temp so a side-effecting index (`a[--i]`) evaluates once.
	_idx = checkedNarrowToUint64(_preStmts, std::move(_idx), _loc,
		"__ckidx_", "TypeCoercion.checkedIndex", "array index out of bounds");
	if (_length)
	{
		_idx = awst::makeEvalOnce(std::move(_idx), _loc);
		_preStmts.push_back(awst::makeAssertStatement(awst::makeNumericCompare(_idx, awst::NumericComparison::Lt, std::move(_length), _loc), _loc, "array index out of bounds"));
	}
	return _idx;
}

std::shared_ptr<awst::Expression> IntCoercion::checkedAmountToUint64(
	std::vector<std::shared_ptr<awst::Statement>>& _preStmts,
	std::shared_ptr<awst::Expression> _amount,
	awst::SourceLocation const& _loc
)
{
	// Monetary amount → uint64 with an overflow PRE-check: a biguint amount
	// >= 2^64 can't be represented in the AVM amount field, so assert it fits
	// BEFORE truncating — else `payable(to).transfer(100 ether)` (1e20 > 2^64)
	// silently sends 1e20 mod 2^64 microAlgos. Pin to a temp so a side-effecting
	// amount evaluates once.
	return checkedNarrowToUint64(_preStmts, std::move(_amount), _loc,
		"__ckamt_", "TypeCoercion.checkedAmount",
		"transfer amount exceeds uint64 (AVM amounts are 64-bit)");
}

std::shared_ptr<awst::Expression> IntCoercion::checkedAllocationSizeToUint64(
	std::vector<std::shared_ptr<awst::Statement>>& pre,
	std::shared_ptr<awst::Expression> size, awst::SourceLocation const& loc)
{
	return checkedNarrowToUint64(pre, std::move(size), loc,
		"__cksize_", "TypeCoercion.checkedAllocationSize", "allocation size exceeds uint64");
}

void IntCoercion::assertImplicitlyConvertible(
	solidity::frontend::Type const* _srcSolType,
	solidity::frontend::Type const* _tgtSolType,
	awst::SourceLocation const& _loc,
	char const* _site
)
{
	if (!_srcSolType || !_tgtSolType)
		return;
	using namespace solidity::frontend;
	// The external callable view is solc's own calldata-to-memory adapter.
	// Preserve kind, nominal arguments and mutability checks; never waive all
	// function conversions merely because the runtime handle has equal width.
	auto externalView = [](Type const* type) -> Type const* {
		auto const* function = typeAs<FunctionType>(type);
		return function && function->kind() == FunctionType::Kind::External
			? function->asExternallyCallableFunction(false) : type;
	};
	_srcSolType = externalView(_srcSolType);
	_tgtSolType = externalView(_tgtSolType);
	// solc types an inline array of string literals by their common type
	// (`[hex"93ff", hex""]` is `string memory[2]`) without the UTF-8 rule it
	// applies to a lone literal; the element is the literal's bytes, as in
	// solc's code generation (SolLiteral keeps non-UTF-8 text as bytes).
	if (auto const* array = typeAs<ArrayType>(_tgtSolType);
		array && array->isString() && typeAs<StringLiteralType>(_srcSolType))
		return;
	// Accept when EITHER the raw pair OR the memory-normalized pair converts.
	// Raw-only: storage→storage array copies convert element types, their
	// memory forms don't. Normalized-only: internal calls to public fns with
	// CALLDATA params legally take MEMORY args. The mixup class this tripwire
	// targets (sign/width/kind) fails BOTH forms. Mapping-containing types
	// can't be re-located (storage-only) — raw check only.
	if (_srcSolType->isImplicitlyConvertibleTo(*_tgtSolType))
		return;
	if (!containsMappingType(_srcSolType) && !containsMappingType(_tgtSolType))
	{
		auto valueLocation = [](Type const* type) -> Type const* {
			// ArraySliceType explicitly forbids copyForLocation(). Its mobile
			// type is relocatable only where solc supplies an underlying array.
			if (typeAs<ArraySliceType>(type)) type = type->mobileType();
			return typeAs<ArrayType>(type) || typeAs<StructType>(type)
				? TypeProvider::withLocationIfReference(DataLocation::Memory, type) : type;
		};
		_srcSolType = valueLocation(_srcSolType);
		_tgtSolType = valueLocation(_tgtSolType);
	}
	if (!_srcSolType->isImplicitlyConvertibleTo(*_tgtSolType))
		Logger::instance().error(
			std::string("internal type-plumbing error at ") + _site
				+ ": lowering an implicit conversion solc says is ILLEGAL ("
				+ _srcSolType->humanReadableName() + " -> "
				+ _tgtSolType->humanReadableName()
				+ "). The source type-checked, so the compiler picked the wrong "
				  "source/target types here — report this.",
			_loc);
}

} // namespace puyasol::builder
