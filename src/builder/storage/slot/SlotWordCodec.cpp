/// @file SlotWordCodec.cpp
/// See SlotWordCodec.h. The transforms here are the single source of truth for
/// "what bytes does this value occupy in an EVM slot" — slot storage leaves and
/// transient words both delegate here.

#include "builder/storage/slot/SlotWordCodec.h"
#include "builder/types/TypeCoercion.h"
#include "builder/types/SolIntType.h"
#include "builder/solc/SolcTypes.h"
#include "Logger.h"

#include <libsolidity/ast/Types.h>

namespace puyasol::builder
{

namespace
{
/// Byte-shaped values are left-aligned, unlike ARC4's address alias.
std::optional<int64_t> byteWidth(awst::WType const* _w)
{
	if (awst::isArc4Address(_w)) return std::nullopt;
	if (auto width = awst::fixedBytesLength(_w)) return *width;
	if (auto const* array = wtypeAs<awst::ARC4StaticArray>(_w);
		array && array->arraySize() > 0)
		if (auto const* elem = wtypeAs<awst::ARC4UIntN>(array->elementType());
			elem && elem->n() == 8) return array->arraySize();
	return std::nullopt;
}

/// arc4.address (byte[32] alias) packed into a <=32-byte window.
bool isArc4Address(awst::WType const* _w, unsigned _size)
{
	return awst::isArc4Address(_w) && wtypeAs<awst::ARC4StaticArray>(_w) && _size <= 32;
}

/// Scalar / word-convention arms of nativeToPackedBytes (uint64, bool, application, biguint, account, arc4 bool, arc4.uintN).
std::shared_ptr<awst::Expression> tryPackScalarWord(
	std::shared_ptr<awst::Expression>& _value,
	awst::WType const* _wtype,
	unsigned _size,
	awst::SourceLocation const& _loc)
{
	if (_wtype == awst::WType::uint64Type() || _wtype == awst::WType::boolType())
	{
		// uint64-backed (incl. sub-64 signed: cell holds 64-bit TC, whose low
		// `size` bytes ARE the packed TC). bool → 0/1.
		std::shared_ptr<awst::Expression> u64 = std::move(_value);
		if (_wtype == awst::WType::boolType())
			u64 = awst::makeConditional(std::move(u64),
				awst::makeIntegerConstant("1", _loc), awst::makeIntegerConstant("0", _loc),
				awst::WType::uint64Type(), _loc);
		auto itob = awst::makeItob(std::move(u64), _loc);
		if (_size == 8)
			return itob;
		if (_size > 8)
			return awst::makeLeftPad(std::move(itob), _size - 8, _loc);
		return awst::makeExtract(std::move(itob),
			static_cast<int>(8 - _size), static_cast<int>(_size), _loc);
	}
	if (_wtype == awst::WType::applicationType())
	{
		// Contract references (a `C c;` state var, `new Child()` stored in the
		// ctor) are uint64 app ids at heart; store the id like a uint64.
		// asBytes(application) is not a cast puya has.
		auto asU64 = awst::makeReinterpretCast(
			std::move(_value), awst::WType::uint64Type(), _loc);
		return SlotWordCodec::nativeToPackedBytes(std::move(asU64),
			awst::WType::uint64Type(), _size, _loc);
	}
	if (_wtype == awst::WType::biguintType())
	{
		// Canonical 256-bit TC (signed) / plain magnitude (unsigned): the
		// trailing `size` bytes of the 32-byte form are the packed content.
		return _size == 32 ? awst::makeFittingWord32(std::move(_value), _loc)
			: awst::makeLowBytes(std::move(_value), static_cast<int>(_size), _loc);
	}
	if (_wtype == awst::WType::accountType())
	{
		// AVM account = 32 bytes; EVM address = trailing 20 (transient-codec convention).
		return awst::makeExtract(awst::makeAsBytes(std::move(_value), _loc),
			static_cast<int>(32 - _size), static_cast<int>(_size), _loc);
	}
	if (_wtype == awst::WType::arc4BoolType())
	{
		// ARC4 bool encodes true as 0x80; the packed slot byte is canonical 0x01.
		auto decoded = awst::makeARC4Decode(std::move(_value), awst::WType::boolType(), _loc);
		return SlotWordCodec::nativeToPackedBytes(std::move(decoded),
			awst::WType::boolType(), _size, _loc);
	}
	if (_wtype && _wtype->kind() == awst::WTypeKind::ARC4UIntN)
	{
		// arc4.uintN backing = exactly N/8 big-endian bytes; pad/trim to `size`.
		auto const* uintN = wtypeAs<awst::ARC4UIntN>(_wtype);
		unsigned const backing = uintN ? uintN->n() / 8 : _size;
		auto bytes = awst::makeAsBytes(std::move(_value), _loc);
		if (backing < _size) return awst::makeLeftPad(std::move(bytes), static_cast<int>(_size - backing), _loc);
		if (backing > _size)
			return awst::makeExtract(std::move(bytes), static_cast<int>(backing - _size), static_cast<int>(_size), _loc);
		return bytes;
	}
	return nullptr;
}

/// Byte-shaped arms of nativeToPackedBytes (bytes[N], arc4 byte arrays, arc4.address): left-aligned bytes, trailing-20 addresses.
std::shared_ptr<awst::Expression> tryPackByteShaped(
	std::shared_ptr<awst::Expression>& _value,
	awst::WType const* _wtype,
	unsigned _size,
	awst::SourceLocation const& _loc)
{
	if (auto width = byteWidth(_wtype); width && *width < _size)
		return awst::makeConcat(awst::makeAsBytes(std::move(_value), _loc),
			awst::makeBzero(static_cast<int>(_size - *width), _loc), _loc);
	if ((_wtype && _wtype->kind() == awst::WTypeKind::Bytes) || byteWidth(_wtype) == _size)
		return awst::makeAsBytes(std::move(_value), _loc);
	if (isArc4Address(_wtype, _size))
	{
		// arc4.address (byte[32] alias) in a PACKED slot: the EVM packs an
		// address as its 20 bytes, and this mode's convention stores the
		// TRAILING 20 of the 32-byte AVM form (same truncation the slot
		// readers already fold), as in a struct that packs {address, small
		// ints} into one word.
		return awst::makeExtract(awst::makeAsBytes(std::move(_value), _loc),
			static_cast<int>(32 - _size), static_cast<int>(_size), _loc);
	}
	return nullptr;
}

} // namespace

std::shared_ptr<awst::Expression> SlotWordCodec::nativeToPackedBytes(
	std::shared_ptr<awst::Expression> _value,
	awst::WType const* _wtype,
	unsigned _size,
	awst::SourceLocation const& _loc)
{
	if (auto packed = tryPackScalarWord(_value, _wtype, _size, _loc))
		return packed;
	if (auto packed = tryPackByteShaped(_value, _wtype, _size, _loc))
		return packed;

	Logger::instance().error(
		"unsupported type '" + std::string(_wtype ? _wtype->name() : "<null>")
		+ "' in packed storage slot", _loc);
	return awst::makeBytesConstant(std::vector<uint8_t>(_size, 0), _loc);
}

namespace
{

/// Scalar / word-convention arms of packedBytesToNative (uint64, bool, biguint, account).
std::shared_ptr<awst::Expression> tryUnpackScalarWord(
	std::shared_ptr<awst::Expression>& _raw,
	awst::WType const* _wtype,
	solidity::frontend::Type const* _solType,
	unsigned _size,
	awst::SourceLocation const& _loc)
{
	if (_wtype == awst::WType::uint64Type() || _wtype == awst::WType::boolType())
	{
		std::shared_ptr<awst::Expression> u64;
		if (_size > 8)   // e.g. contract type packed as 20 bytes: numeric low 8
			u64 = awst::makeBtoi(awst::makeExtract(std::move(_raw),
				static_cast<int>(_size - 8), 8, _loc), _loc);
		else
			u64 = awst::makeBtoi(std::move(_raw), _loc);
		// Sub-64 signed: cell convention is 64-bit TC — sign-extend from `size` bytes.
		if (auto it = SolIntType::fromSol(_solType);
			it && it->isSigned && it->bits < 64 && _wtype == awst::WType::uint64Type())
			u64 = IntCoercion::signExtendToUint64(std::move(u64), it->bits, _loc);
		if (_wtype == awst::WType::boolType())
			return awst::makeNumericCompare(std::move(u64), awst::NumericComparison::Ne,
				awst::makeIntegerConstant("0", _loc), _loc);
		return u64;
	}
	if (_wtype == awst::WType::biguintType())
	{
		auto native = awst::makeAsBiguint(std::move(_raw), _loc);
		// 64 < bits < 256 signed: extend to the canonical 256-bit TC cell form.
		return IntCoercion::signExtendSignedElement(std::move(native), _solType, _loc);
	}
	if (_wtype == awst::WType::accountType())
		return awst::makeAsAccount(awst::makeLeftPad(std::move(_raw), 32 - _size, _loc), _loc);
	return nullptr;
}

/// Byte-shaped arms of packedBytesToNative (bytes[N], arc4 byte arrays): left-aligned bytes.
std::shared_ptr<awst::Expression> tryUnpackByteShaped(
	std::shared_ptr<awst::Expression>& _raw,
	awst::WType const* _wtype,
	unsigned _size,
	awst::SourceLocation const& _loc)
{
	if (auto width = byteWidth(_wtype); width && *width < _size)
		return awst::makeReinterpretCast(awst::makeExtract(std::move(_raw),
			0, static_cast<int>(*width), _loc), _wtype, _loc);
	if ((_wtype && _wtype->kind() == awst::WTypeKind::Bytes) || byteWidth(_wtype) == _size)
		return awst::makeReinterpretCast(std::move(_raw), _wtype, _loc);
	return nullptr;
}

} // namespace

std::shared_ptr<awst::Expression> SlotWordCodec::packedBytesToNative(
	std::shared_ptr<awst::Expression> _raw,
	awst::WType const* _wtype,
	solidity::frontend::Type const* _solType,
	unsigned _size,
	awst::SourceLocation const& _loc)
{
	// A leaf is read in the mapped type of its Solidity value type: bool, uint64, biguint, account or bytes[N].
	solAssert(_wtype != awst::WType::applicationType() && _wtype != awst::WType::arc4BoolType()
		&& !(_wtype && _wtype->kind() == awst::WTypeKind::ARC4UIntN) && !isArc4Address(_wtype, _size),
		"a storage word is unpacked into an application or an ARC-4 scalar");
	// An enum read from storage panics when out of range, whatever the value then flows into. solc checks it
	// only where the value is used (a conversion, comparison, return, encoding, memory copy or getter): a read
	// kept in a local reverts here and not on solc (documented in evm/other-entries.md).
	_raw = TypeCoercion::checkedEnum(std::move(_raw), _solType, _loc);
	if (auto native = tryUnpackScalarWord(_raw, _wtype, _solType, _size, _loc))
		return native;
	if (auto native = tryUnpackByteShaped(_raw, _wtype, _size, _loc))
		return native;

	Logger::instance().error(
		"unsupported type '" + std::string(_wtype ? _wtype->name() : "<null>")
		+ "' in packed storage slot", _loc);
	return nullptr;
}

} // namespace puyasol::builder
