/// @file TypeCoercion.cpp
/// Centralised type coercion / conversion utilities for AWST expressions.

#include "builder/types/TypeCoercion.h"
#include "Logger.h"
#include "builder/types/CalldataLocals.h"
#include "builder/types/ApplicationTarget.h"

#include <libsolidity/ast/TypeProvider.h>
#include "builder/types/Arc4Defaults.h"
#include "builder/types/Arc4ArrayWidening.h"
#include "builder/types/TypeMapper.h"
#include "builder/solc/SolcTypes.h"

#include <libsolutil/Numeric.h>

#include <algorithm>

#include <libsolidity/ast/AST.h>

namespace puyasol::builder
{

// ── Numeric ──────────────────────────────────────────────────────

std::shared_ptr<awst::Expression> TypeCoercion::checkedEnum(
	std::shared_ptr<awst::Expression> value,
	solidity::frontend::Type const* type, awst::SourceLocation const& loc,
	std::vector<std::shared_ptr<awst::Statement>>* effects)
{
	auto const* enumeration = typeAs<solidity::frontend::EnumType>(type);
	if (!enumeration) return value;
	uint64_t const members = enumeration->numberOfMembers();
	// A storage read arrives through its own range check (SlotWordCodec's CheckedMaybe), and a value converted
	// to the enum through the assertion below, possibly behind a cast, an eval-once or a change of carrier: no
	// second check when that one's bound is no larger.
	for (awst::Expression const* node = value.get(); node;)
	{
		if (auto const* checked = dynamic_cast<awst::CheckedMaybe const*>(node))
		{
			if (checked->below && *checked->below <= members) return value;
			break;
		}
		if (auto const* once = dynamic_cast<awst::SingleEvaluation const*>(node))
		{
			if (once->below && *once->below <= members) return value;
			node = once->source.get();
		}
		else if (auto const* cast = dynamic_cast<awst::ReinterpretCast const*>(node)) node = cast->expr.get();
		else if (auto const* call = dynamic_cast<awst::IntrinsicCall const*>(node);
			call && call->stackArgs.size() == 1 && (call->opCode == "btoi" || call->opCode == "itob"
				|| call->opCode == "extract" || call->opCode == "extract_uint64"))
			node = call->stackArgs[0].get();
		else break;
	}
	value = awst::makeEvalOnce(std::move(value), loc);
	// A packed storage byte is compared as its integer.
	bool const isRaw = value->wtype == awst::WType::bytesType();
	auto valid = awst::makeNumericCompare(isRaw ? awst::makeBtoi(value, loc) : value, awst::NumericComparison::Lt,
		awst::makeIntegerConstant(members, loc, isRaw ? awst::WType::uint64Type() : value->wtype), loc);
	if (effects)
	{
		effects->push_back(awst::makeAssertStatement(std::move(valid), loc, enumOutOfRange));
		// The assertion runs first: what is evaluated once holds a checked value from here on.
		if (auto* once = dynamic_cast<awst::SingleEvaluation*>(value.get()))
			once->below = std::min(once->below.value_or(members), members);
		return value;
	}
	auto pair = awst::makeTupleExpression(awst::withFlag(isRaw || value->wtype == awst::WType::biguintType()
		? value->wtype : awst::WType::uint64Type()), loc);
	pair->items = {value, std::move(valid)};
	auto checked = awst::makeCheckedMaybe(std::move(pair), value->wtype, enumOutOfRange, loc);
	checked->below = members;
	return checked;
}

// ── Defaults ─────────────────────────────────────────────────────

std::shared_ptr<awst::Expression> TypeCoercion::makeDefaultValue(
	awst::WType const* _type,
	awst::SourceLocation const& _loc
)
{
	if (!_type)
		return awst::makeBytesConstant({}, _loc);
	if (_type == awst::WType::boolType())
		return awst::makeFalse(_loc);
	if (_type == awst::WType::uint64Type())
		return awst::makeZero(_loc);
	if (_type == awst::WType::biguintType())
		return awst::makeBiguintConstant("0", _loc);

	if (isArc4EncodedType(_type))
	{
		// One layout/default implementation owns packed bool runs and dynamic
		// head/tail offsets. Large fixed zeros use runtime creation; a failed
		// dynamic encoding is an error, never an empty or guessed value.
		auto const size = computeEncodedElementSize(_type).fixedBytes<int>();
		if (size && *size > kLargeBytesRuntimeThreshold)
			return makeZeroBytesRuntime(*size, _type, _loc);
		if (auto bytes = arc4DefaultEncoding(_type))
			return awst::makeBytesConstant(
				std::move(*bytes), _loc, awst::BytesEncoding::Base16, _type);
		throw SizeError("ARC4 default encoding is unsupported or exceeds the materialization limit");
	}

	if (auto const* tupleType = wtypeAs<awst::WTuple>(_type))
	{
		auto tuple = awst::makeTupleExpression(_type, _loc);
		for (auto const* component: tupleType->types())
			tuple->items.push_back(makeDefaultValue(component, _loc));
		if (isCalldataReferenceType(_type))
		{
			// solc pushZeroValue / zeroValueFunction: offset = calldatasize(), length = 0.
			auto data = CalldataLocals::blob(_loc);
			tuple->items[0] = coerceScalar(awst::makeLen(data, _loc), tupleType->types()[0], _loc);
			tuple->items[2] = std::move(data);
		}
		return tuple;
	}

	std::vector<uint8_t> bytes;
	if (_type == awst::WType::accountType())
		bytes.assign(32, 0);
	else if (auto const* bytesType = wtypeAs<awst::BytesWType>(_type);
		bytesType && bytesType->length())
	{
		int const size = computeEncodedElementSize(_type).fixedBytes<int>().value();
		if (size > kLargeBytesRuntimeThreshold)
			return makeZeroBytesRuntime(size, _type, _loc);
		bytes.assign(static_cast<size_t>(size), 0);
	}
	return awst::makeBytesConstant(
		std::move(bytes), _loc, awst::BytesEncoding::Base16, _type);
}

std::vector<uint8_t> TypeCoercion::intLiteralToBytesN(std::string const& _decimal, int _n)
{
	// Low-N-byte big-endian form of a non-negative integer literal, re-parsed as
	// a u256 (also handles 0x… literals). Bytes beyond N drop; missing high
	// bytes stay 0.
	std::vector<uint8_t> out(_n > 0 ? static_cast<size_t>(_n) : 0, 0);
	if (_n <= 0 || _decimal.empty())
		return out;
	solidity::toBigEndian(solidity::u256(_decimal), out);
	return out;
}

namespace
{

/// Right-pad a StringConstant to a BytesConstant of length _n; nullptr if
/// _src is not a StringConstant.
std::shared_ptr<awst::BytesConstant> stringToBytesN(
	awst::Expression const* _src,
	awst::WType const* _targetType,
	int _n,
	awst::SourceLocation const& _loc
)
{
	auto const* sc = dynamic_cast<awst::StringConstant const*>(_src);
	if (!sc || _n <= 0)
		return nullptr;

	// A string longer than the target width can't be right-padded into bytes[N].
	// Solidity rejects such conversions up front; the resize rung handles any other.
	if (static_cast<int>(sc->value.size()) > _n)
		return nullptr;

	std::vector<uint8_t> val(sc->value.begin(), sc->value.end());
	val.resize(_n, 0); // right-pad with zeroes
	return awst::makeBytesConstant(
		std::move(val), _loc, awst::BytesEncoding::Base16, _targetType);
}

// ── coerceForAssignment rungs, tried in the order below. Each returns nullptr
// when its shape doesn't apply and only then leaves `_expr` untouched; a claim
// consumes `_expr` and yields the converted value. ────────────────────────

/// Scalar ARC4 integer widening (arc4.uintN → arc4.uintM, arc4.intN →
/// arc4.intM, N < M, same signedness — the only integer element conversions
/// solc admits implicitly). Both are byte-level: unsigned prepends zeros,
/// signed prepends a runtime 0x00/0xFF run keyed on the top bit. A general
/// rule here means every aggregate copy that recurses per element inherits
/// it — mirroring solc, where array copies delegate to the one scalar
/// conversion function instead of enumerating element kinds.
std::shared_ptr<awst::Expression> tryWidenArc4ScalarInt(
	std::shared_ptr<awst::Expression>& _expr,
	awst::WType const* _targetType,
	awst::SourceLocation const& _loc)
{
	auto const* srcInt = wtypeAs<awst::ARC4UIntN>(_expr->wtype);
	auto const* tgtInt = wtypeAs<awst::ARC4UIntN>(_targetType);
	if (!(srcInt && tgtInt && srcInt->n() < tgtInt->n()
		&& srcInt->n() % 8 == 0 && tgtInt->n() % 8 == 0
		&& srcInt->isSigned() == tgtInt->isSigned()))
		return nullptr;
	int const pad = static_cast<int>((tgtInt->n() - srcInt->n()) / 8);
	if (!srcInt->isSigned())
		return awst::makeReinterpretCast(
			awst::makeLeftPad(
				awst::makeAsBytes(std::move(_expr), _loc), pad, _loc),
			_targetType, _loc);
	auto once = awst::makeEvalOnce(
		awst::makeAsBytes(std::move(_expr), _loc), _loc);
	auto prefix = awst::makeSignFill(once, 0, static_cast<uint64_t>(pad), _loc);
	return awst::makeReinterpretCast(
		awst::makeConcat(std::move(prefix), once, _loc), _targetType, _loc);
}

/// Left-aligned byte strings: right-pad or keep the prefix at the target width.
std::shared_ptr<awst::Expression> tryResizeFixedBytes(
	std::shared_ptr<awst::Expression>& expr,
	awst::WType const* target,
	awst::SourceLocation const& loc)
{
	auto width = awst::fixedBytesLength(target);
	if (!width) return nullptr;
	auto length = awst::fixedBytesLength(expr->wtype);
	if (auto const* bytes = dynamic_cast<awst::BytesConstant const*>(expr.get()))
	{
		auto value = bytes->value;
		value.resize(*width, 0);
		return awst::makeBytesConstant(std::move(value), loc, bytes->encoding, target);
	}
	std::shared_ptr<awst::Expression> value = awst::makeAsBytes(std::move(expr), loc);
	if (!length)
	{
		// Only pad short values: concatenating onto an already-full AVM
		// bytes value can overflow the stack-value size limit.
		value = awst::makeEvalOnce(std::move(value), loc);
		auto shortValue = awst::makeNumericCompare(awst::makeLen(value, loc),
			awst::NumericComparison::Lt, awst::makeIntegerConstant(*width, loc), loc);
		value = awst::makeConditional(shortValue, awst::makeRightPad(value, *width, loc),
			value, awst::WType::bytesType(), loc);
	}
	else if (*length < *width)
		value = awst::makeRightPad(std::move(value), *width - *length, loc);
	if (!length || *length > *width)
		value = awst::makeExtract(std::move(value), 0, *width, loc);
	return awst::makeReinterpretCast(std::move(value), target, loc);
}

/// Bytes-kind target: IntegerConstant → BytesConstant(bytes[N]), string
/// literal → right-padded bytes[N], then any string/bytes-compatible source
/// via (width-adjusting) ReinterpretCast. nullptr = not a bytes target, or a
/// source with no byte conversion (unsized accounts use the next rung).
std::shared_ptr<awst::Expression> tryCoerceToBytes(
	std::shared_ptr<awst::Expression>& _expr,
	awst::WType const* _targetType,
	awst::SourceLocation const& _loc)
{
	// String storage and byte views use the same bytes on AVM, but retain
	// distinct AWST types. This belongs at every conversion boundary.
	if (_targetType == awst::WType::stringType()
		&& _expr->wtype->kind() == awst::WTypeKind::Bytes)
		return awst::makeReinterpretCast(std::move(_expr), _targetType, _loc);
	if (_targetType->kind() != awst::WTypeKind::Bytes)
		return nullptr;
	auto const* bytesType = wtypeAs<awst::BytesWType>(_targetType);
	if (bytesType && bytesType->length().has_value())
	{
		int N = static_cast<int>(*bytesType->length());

		// IntegerConstant → bytes[N]
		if (auto const* intConst = dynamic_cast<awst::IntegerConstant const*>(_expr.get()))
		{
			return awst::makeBytesConstant(
				TypeCoercion::intLiteralToBytesN(intConst->value, N), _loc,
				awst::BytesEncoding::Base16, _targetType);
		}

		if (awst::isNumericWType(_expr->wtype) || _expr->wtype == awst::WType::accountType())
		{
			std::shared_ptr<awst::Expression> bytes;
			if (_expr->wtype == awst::WType::uint64Type()) bytes = awst::makeItob(std::move(_expr), _loc);
			else if (N == 32) return awst::makeReinterpretCast(awst::makeFittingWord32(std::move(_expr), _loc), _targetType, _loc);
			else bytes = awst::makeAsBytes(std::move(_expr), _loc);
			return awst::makeReinterpretCast(awst::makeLeftPadToN(std::move(bytes), N, _loc), _targetType, _loc);
		}

		// String → bytes[N] (right-padded)
		if (auto padded = stringToBytesN(_expr.get(), _targetType, N, _loc))
			return padded;

		// The ARC-4 form of bytesN (a static array of N bytes) holds the same bytes.
		if (auto const* array = wtypeAs<awst::ARC4StaticArray>(_expr->wtype);
			array && array->arraySize() == N && !awst::isArc4Address(array))
			if (auto const* element = wtypeAs<awst::ARC4UIntN>(array->elementType()); element && element->n() == 8)
				return awst::makeReinterpretCast(std::move(_expr), _targetType, _loc);
	}

	// String/bytes-compatible → bytes via ReinterpretCast.
	if (_expr->wtype == awst::WType::stringType()
		|| _expr->wtype->kind() == awst::WTypeKind::Bytes)
	{
		if (auto resized = tryResizeFixedBytes(_expr, _targetType, _loc))
			return resized;
		return awst::makeReinterpretCast(std::move(_expr), _targetType, _loc);
	}
	return nullptr;
}

/// Account ↔ bytes carriers after any fixed-width magnitude conversion.
std::shared_ptr<awst::Expression> tryAccountBytesReinterpret(
	std::shared_ptr<awst::Expression>& _expr,
	awst::WType const* _targetType,
	awst::SourceLocation const& _loc)
{
	if ((_targetType == awst::WType::accountType() && _expr->wtype->kind() == awst::WTypeKind::Bytes)
		|| (_expr->wtype == awst::WType::accountType() && _targetType->kind() == awst::WTypeKind::Bytes))
		return awst::makeReinterpretCast(std::move(_expr), _targetType, _loc);
	return nullptr;
}

/// Physical account → application coercion accepts only the canonical encoding.
/// Profile-aware runtime self aliases belong to ApplicationTarget::resolve.
std::shared_ptr<awst::Expression> tryAccountToApplication(
	std::shared_ptr<awst::Expression>& _expr,
	awst::WType const* _targetType,
	awst::SourceLocation const& _loc)
{
	if (!(_targetType == awst::WType::applicationType()
		&& _expr->wtype == awst::WType::accountType()))
		return nullptr;
	return ApplicationTarget::requireApplication(
		ApplicationTarget::canonicalId(std::move(_expr), _loc), _loc);
}

/// uint64 → bool (0/non-0)
std::shared_ptr<awst::Expression> tryUInt64ToBool(
	std::shared_ptr<awst::Expression>& _expr,
	awst::WType const* _targetType,
	awst::SourceLocation const& _loc)
{
	if (!(_targetType == awst::WType::boolType()
		&& _expr->wtype == awst::WType::uint64Type()))
		return nullptr;
	return awst::makeNumericCompare(std::move(_expr), awst::NumericComparison::Ne, awst::makeZero(_loc), _loc);
}

/// The scalar rules: `_expr` converted to `_targetType`, which is another type. nullptr, and `_expr` as it was,
/// when no rule applies.
std::shared_ptr<awst::Expression> tryScalarRules(
	std::shared_ptr<awst::Expression>& _expr,
	awst::WType const* _targetType,
	awst::SourceLocation const& _loc)
{
	// application → account: encode the app id into a fake address of the
	// form `bzero(24) ++ itob(app_id)`. Solidity contract types (e.g. `A`)
	// type-map to `account` (Solidity treats contract values as addresses),
	// but `new A()` produces an `application` (uint64 app_id). When a
	// function declared `returns (A)` returns a `new A()` expression — or
	// any other application/account site mixing — this implicit cast
	// closes the gap. Round-trips losslessly with the inverse account →
	// application path in coerceForAssignment.
	if (_targetType == awst::WType::accountType()
		&& _expr->wtype == awst::WType::applicationType())
	{
		return awst::makeReinterpretCast(
			awst::makeUInt64Word(awst::makeAsUInt64(std::move(_expr), _loc), _loc), _targetType, _loc);
	}

	// biguint/uint64 → account: a bare address literal (`0x9BA1…`, 40 hex digits)
	// type-maps to biguint, but the assignment/param target is `account`; uncoerced,
	// puya rejects the store ("assignment target type differs").
	// Right-align the integer into a 32-byte address (12 zero bytes ++ 20-byte
	// value), mirroring the explicit `address(uint)` cast. Ubiquitous in real
	// contracts (hardcoded router/multisig/fee/dead addresses).
	if (_targetType == awst::WType::accountType()
		&& (_expr->wtype == awst::WType::biguintType()
			|| _expr->wtype == awst::WType::uint64Type()))
	{
		std::shared_ptr<awst::Expression> asBytes = _expr->wtype == awst::WType::uint64Type()
			? std::shared_ptr<awst::Expression>(awst::makeItob(std::move(_expr), _loc)) : awst::makeAsBytes(std::move(_expr), _loc);
		auto last32 = awst::makeFittingWord32(std::move(asBytes), _loc);
		return awst::makeReinterpretCast(std::move(last32), awst::WType::accountType(), _loc);
	}

	if (_expr->wtype == awst::WType::uint64Type() && _targetType == awst::WType::biguintType())
	{
		// A constant stays one: the rules that read an operand's value (the overflow check of `x + 1`) see it.
		if (auto const* constant = dynamic_cast<awst::IntegerConstant const*>(_expr.get()))
			return awst::makeIntegerConstant(constant->value, _loc, awst::WType::biguintType());
		return awst::makeUInt64ToBiguint(std::move(_expr), _loc);
	}

	// biguint → uint64: safely extract lower 64 bits
	// btoi only works on ≤8 bytes, but biguint from ABI-decoded uint256 is 32 bytes;
	// makeBiguintToUInt64 takes the low 8 bytes by the operand's known width.
	if (_expr->wtype == awst::WType::biguintType() && _targetType == awst::WType::uint64Type())
		return awst::makeBiguintToUInt64(std::move(_expr), _loc);

	if (auto bytes = tryCoerceToBytes(_expr, _targetType, _loc)) return bytes;
	if (auto cast = tryAccountBytesReinterpret(_expr, _targetType, _loc)) return cast;
	if (auto cast = tryAccountToApplication(_expr, _targetType, _loc)) return cast;
	return tryUInt64ToBool(_expr, _targetType, _loc);
}

/// A value leaves a conversion with a type that is not the target's: no rule covers the pair. After a reported
/// error the lowering goes on from placeholders, whose types follow from that error.
void reportNoRule(awst::WType const* _from, awst::WType const* _to, awst::SourceLocation const& _loc)
{
	if (awst::structurallyEquivalent(_from, _to) || Logger::instance().hasErrors()) return;
	Logger::instance().error("this conversion is not supported (" + _from->name() + " to " + _to->name() + ")", _loc);
}

} // namespace

std::shared_ptr<awst::Expression> TypeCoercion::coerceScalar(
	std::shared_ptr<awst::Expression> _expr,
	awst::WType const* _targetType,
	awst::SourceLocation const& _loc
)
{
	if (!_expr || !_targetType
		|| awst::structurallyEquivalent(_expr->wtype, _targetType))
		return _expr;
	if (auto converted = tryScalarRules(_expr, _targetType, _loc)) return converted;
	reportNoRule(_expr->wtype, _targetType, _loc);
	return _expr;
}

std::shared_ptr<awst::Expression> TypeCoercion::coerceForAssignment(
	std::shared_ptr<awst::Expression> _expr,
	awst::WType const* _targetType,
	awst::SourceLocation const& _loc,
	std::vector<std::shared_ptr<awst::Statement>>* _pre)
{
	if (!_expr || !_targetType || _expr->wtype == _targetType)
		return _expr;

	// One scalar representation conversion, followed by aggregate adapters.
	if (!awst::structurallyEquivalent(_expr->wtype, _targetType))
		if (auto converted = tryScalarRules(_expr, _targetType, _loc)) _expr = std::move(converted);
	if (_expr->wtype == _targetType)
		return _expr;

	// Rungs in shape order; the first to claim `_expr` decides. The scalar
	// ARC4 integer widening comes first so every aggregate copy that recurses
	// per element inherits it.
	if (auto widened = tryWidenArc4ScalarInt(_expr, _targetType, _loc))
		return widened;
	// One array emitter owns shape, element conversion, copying and padding.
	if (auto copied = tryConvertArc4Array(_expr, _targetType, _pre, _loc))
		return copied;
	// solc accepted the copy. An array no rung above converts would be stored as the source's bytes read at the
	// target's element width: refuse it here, where the missing case shows.
	auto const isArray = [](awst::WType const* type) {
		return wtypeAs<awst::ARC4StaticArray>(type) || wtypeAs<awst::ARC4DynamicArray>(type);
	};
	if (isArray(_expr->wtype) && isArray(_targetType) && !awst::structurallyEquivalent(_expr->wtype, _targetType))
		Logger::instance().error("this copy of an array to an array of another element type is not supported ("
			+ _expr->wtype->name() + " to " + _targetType->name() + ")", _loc);
	else
		reportNoRule(_expr->wtype, _targetType, _loc);
	return _expr;
}

} // namespace puyasol::builder
