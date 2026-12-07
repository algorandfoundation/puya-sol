#include "builder/types/Arc4Defaults.h"
#include "AvmLimits.h"

#include <utility>

namespace puyasol::builder
{

namespace
{

// Defaults are consumed as one stack value or one box initializer, never an
// unbounded host allocation. Larger zero regions use size-only creation paths.
constexpr uint64_t kMaxMaterializedDefault = avm::maxBoxSize;

/// The bytes of a run of `count` packed bools.
EncodedSize boolRunSize(uint64_t count) { return EncodedSize::fixed(count / 8 + (count % 8 != 0)); }

std::optional<std::vector<uint8_t>> arc4AggregateDefaultEncoding(
	std::vector<awst::WType const*> const& _fields)
{
	struct FieldEncoding { bool dynamic; std::vector<uint8_t> bytes; };
	std::vector<FieldEncoding> encodings;
	uint64_t headSize = 0, totalSize = 0;
	auto add = [&](awst::WType const* field, EncodedSize size) {
		if (!field && size.bytes > kMaxMaterializedDefault) return false;
		auto bytes = field ? arc4DefaultEncoding(field)
			: std::optional<std::vector<uint8_t>>{std::vector<uint8_t>(size.bytes, 0)};
		if (!bytes) return false;
		bool const dynamic = size.kind == EncodedSize::Kind::Dynamic;
		headSize += dynamic ? 2 : bytes->size();
		totalSize += bytes->size() + (dynamic ? 2 : 0);
		if (totalSize > kMaxMaterializedDefault) return false;
		encodings.push_back({dynamic, std::move(*bytes)});
		return true;
	};
	bool const valid = walkArc4Head(_fields,
		[&](uint64_t, size_t, uint64_t count) { return add(nullptr, boolRunSize(count)); },
		[&](size_t i, uint64_t, EncodedSize const& size) { return add(_fields[i], size); }).has_value();
	if (!valid || headSize > 0xFFFF) return std::nullopt;
	std::vector<uint8_t> head, tail;
	head.reserve(totalSize);
	for (auto const& field: encodings)
	{
		if (field.dynamic)
		{
			auto const offset = headSize + tail.size();
			if (offset > 0xFFFF) return std::nullopt;
			head.push_back(static_cast<uint8_t>(offset >> 8));
			head.push_back(static_cast<uint8_t>(offset));
			tail.insert(tail.end(), field.bytes.begin(), field.bytes.end());
		}
		else
			head.insert(head.end(), field.bytes.begin(), field.bytes.end());
	}
	head.insert(head.end(), tail.begin(), tail.end());
	return head;
}

EncodedSize arc4AggregateEncodedSize(std::vector<awst::WType const*> const& _fields)
{
	auto total = EncodedSize::fixed(0);
	// Validate every field, even after a dynamic field.
	walkArc4Head(_fields,
		[&](uint64_t, size_t, uint64_t count) { total = total.plus(boolRunSize(count)); return true; },
		[&](size_t, uint64_t, EncodedSize const& size) { total = total.plus(size); return true; });
	return total;
}

std::vector<awst::WType const*> arc4StructFieldTypes(
	awst::ARC4Struct const* _type)
{
	std::vector<awst::WType const*> result;
	result.reserve(_type->fields().size());
	for (auto const& [name, fieldType]: _type->fields())
		result.push_back(fieldType);
	return result;
}

} // namespace

std::optional<uint64_t> walkArc4Head(std::vector<awst::WType const*> const& _fields,
	std::function<bool(uint64_t, size_t, uint64_t)> const& _run,
	std::function<bool(size_t, uint64_t, EncodedSize const&)> const& _member)
{
	uint64_t head = 0, bools = 0;
	auto flush = [&](size_t end) {
		auto const count = std::exchange(bools, 0);
		if (!count) return true;
		bool const more = _run(head, end - count, count);
		head += boolRunSize(count).bytes;
		return more;
	};
	for (size_t i = 0; i < _fields.size(); ++i)
	{
		if (_fields[i] == awst::WType::arc4BoolType()) { ++bools; continue; }
		if (!flush(i)) return std::nullopt;
		auto const size = computeEncodedElementSize(_fields[i]);
		if (!_member(i, head, size)) return std::nullopt;
		if (size.kind == EncodedSize::Kind::Dynamic) head += 2;
		else if (size.kind == EncodedSize::Kind::Fixed) head += size.bytes;
	}
	if (!flush(_fields.size())) return std::nullopt;
	return head;
}

std::optional<uint64_t> arc4BoolFieldBit(awst::WType const* _structure, std::string const& _name)
{
	auto const* arc4 = dynamic_cast<awst::ARC4Struct const*>(_structure);
	if (!arc4) return std::nullopt;
	std::optional<uint64_t> bit;
	walkArc4Head(arc4StructFieldTypes(arc4),
		[&](uint64_t offset, size_t first, uint64_t count) {
			for (uint64_t k = 0; k < count && !bit; ++k)
				if (arc4->fields()[first + k].first == _name) bit = offset * 8 + k;
			return !bit;
		},
		[](size_t, uint64_t, EncodedSize const& size) {
			return size.kind == EncodedSize::Kind::Dynamic || size.kind == EncodedSize::Kind::Fixed;
		});
	return bit;
}

bool isArc4EncodedType(awst::WType const* _type)
{
	if (!_type)
		return false;
	if (_type == awst::WType::arc4BoolType())
		return true;
	switch (_type->kind())
	{
	case awst::WTypeKind::ARC4UIntN:
	case awst::WTypeKind::ARC4UFixedNxM:
	case awst::WTypeKind::ARC4Tuple:
	case awst::WTypeKind::ARC4DynamicArray:
	case awst::WTypeKind::ARC4StaticArray:
	case awst::WTypeKind::ARC4Struct:
		return true;
	default:
		return false;
	}
}

std::shared_ptr<awst::Expression> makeZeroBytesRuntime(
	int _n,
	awst::WType const* _targetType,
	awst::SourceLocation const& _loc)
{
	auto bzero = awst::makeBzero(_n, _loc);
	if (_targetType == awst::WType::bytesType())
		return bzero;
	return awst::makeReinterpretCast(std::move(bzero), _targetType, _loc);
}

bool arc4IsDynamic(awst::WType const* _type)
{
	if (!_type) return false;
	auto const size = computeEncodedElementSize(_type);
	size.fixedBytes(); // Unsupported/overflow must not masquerade as fixed encoding.
	return size.kind == EncodedSize::Kind::Dynamic;
}

std::optional<std::vector<uint8_t>> arc4DefaultEncoding(awst::WType const* _type)
{
	if (!_type)
		return std::nullopt;
	auto const size = computeEncodedElementSize(_type);
	if (size.kind == EncodedSize::Kind::Overflow
		|| size.kind == EncodedSize::Kind::Unsupported
		|| (size.kind == EncodedSize::Kind::Fixed && size.bytes > kMaxMaterializedDefault))
		return std::nullopt;
	// Every fixed encoding has the same all-zero default. Packed standalone
	// bools use one byte; dynamic containers below supply their offset/length
	// headers. This is the same layout used for sizing and classification.
	if (size.kind == EncodedSize::Kind::Fixed)
		return std::vector<uint8_t>(static_cast<size_t>(size.bytes), 0);
	if (size.kind == EncodedSize::Kind::Packed)
		return std::vector<uint8_t>{0};
	switch (_type->kind())
	{
	case awst::WTypeKind::ARC4DynamicArray:
		return std::vector<uint8_t>{0, 0};
	case awst::WTypeKind::ARC4StaticArray:
	{
		// Dynamic elements (fixed ones returned above): count heads, then the tails.
		auto const* array = static_cast<awst::ARC4StaticArray const*>(_type);
		auto const count = static_cast<uint64_t>(array->arraySize());
		if (count > kMaxMaterializedDefault / 2) return std::nullopt;
		return arc4AggregateDefaultEncoding(
			std::vector<awst::WType const*>(count, array->elementType()));
	}
	case awst::WTypeKind::ARC4Struct:
		return arc4AggregateDefaultEncoding(arc4StructFieldTypes(static_cast<awst::ARC4Struct const*>(_type)));
	case awst::WTypeKind::ARC4Tuple:
		return arc4AggregateDefaultEncoding(static_cast<awst::ARC4Tuple const*>(_type)->types());
	case awst::WTypeKind::Bytes:
		return std::vector<uint8_t>{0, 0};
	case awst::WTypeKind::Basic:
		if (_type == awst::WType::stringType()) return std::vector<uint8_t>{0, 0};
		return std::nullopt;
	default:
		return std::nullopt;
	}
}

EncodedSize computeEncodedElementSize(awst::WType const* _type)
{
	if (!_type)
		return {EncodedSize::Kind::Unsupported};

	switch (_type->kind())
	{
	case awst::WTypeKind::ARC4UIntN:
		return EncodedSize::fixed(static_cast<awst::ARC4UIntN const*>(_type)->n() / 8);
	case awst::WTypeKind::ARC4UFixedNxM:
		return EncodedSize::fixed(static_cast<awst::ARC4UFixedNxM const*>(_type)->n() / 8);
	case awst::WTypeKind::ARC4Struct:
		return arc4AggregateEncodedSize(arc4StructFieldTypes(static_cast<awst::ARC4Struct const*>(_type)));
	case awst::WTypeKind::ARC4Tuple:
		return arc4AggregateEncodedSize(static_cast<awst::ARC4Tuple const*>(_type)->types());
	case awst::WTypeKind::ARC4StaticArray:
	{
		auto const* arr = static_cast<awst::ARC4StaticArray const*>(_type);
		if (arr->arraySize() < 0)
			return {EncodedSize::Kind::Unsupported};
		auto const count = static_cast<uint64_t>(arr->arraySize());
		if (arr->elementType() == awst::WType::arc4BoolType())
			return EncodedSize::fixed(count / 8 + (count % 8 != 0));
		return computeEncodedElementSize(arr->elementType()).times(count);
	}
	case awst::WTypeKind::ARC4DynamicArray:
	{
		auto const element = computeEncodedElementSize(
			static_cast<awst::ARC4DynamicArray const*>(_type)->elementType());
		if (element.kind == EncodedSize::Kind::Unsupported || element.kind == EncodedSize::Kind::Overflow)
			return element;
		return {EncodedSize::Kind::Dynamic};
	}
	case awst::WTypeKind::Bytes:
	{
		auto const* bytesType = static_cast<awst::BytesWType const*>(_type);
		if (bytesType->length())
		{
			if (*bytesType->length() < 0)
				return {EncodedSize::Kind::Unsupported};
			return EncodedSize::fixed(*bytesType->length());
		}
		return {EncodedSize::Kind::Dynamic};
	}
	case awst::WTypeKind::Basic:
	{
		if (_type == awst::WType::biguintType() || _type == awst::WType::accountType())
			return EncodedSize::fixed(32);
		if (_type == awst::WType::uint64Type() || _type == awst::WType::boolType())
			return EncodedSize::fixed(8);
		if (_type == awst::WType::arc4BoolType())
			return {EncodedSize::Kind::Packed};
		if (_type == awst::WType::stringType())
			return {EncodedSize::Kind::Dynamic};
		return {EncodedSize::Kind::Unsupported};
	}
	default:
		return {EncodedSize::Kind::Unsupported};
	}
}

bool memoryUsesArena(awst::WType const* _type)
{
	if (!_type)
		return false;
	// Carrier capacity only. MemoryRepresentationPlan combines this bound with
	// alias and observation proofs; small objects may also require scratch.
	return computeEncodedElementSize(_type).fixedBytes().value_or(0) > avm::maxAvmBytesSize;
}

uint64_t Arc4ArrayAllocation::bytes(uint64_t _count) const
{
	return header + (packedBool ? (_count + 7) / 8 : _count * elementBytes);
}

uint64_t Arc4ArrayAllocation::capacity() const
{
	return packedBool ? (avm::maxAvmBytesSize - header) * 8
		: elementBytes ? (avm::maxAvmBytesSize - header) / elementBytes : 65535;
}

std::optional<Arc4ArrayAllocation> arc4ArrayAllocation(awst::WType const* _arrayType, awst::WType const* _elementType)
{
	bool const dynamic = _arrayType && _arrayType->kind() == awst::WTypeKind::ARC4DynamicArray;
	Arc4ArrayAllocation shape{dynamic ? 2u : 0u, 0, _elementType == awst::WType::arc4BoolType() && dynamic};
	if (shape.packedBool) return shape;
	auto const encoded = arc4DefaultEncoding(_elementType);
	if (!encoded) return std::nullopt;
	shape.elementBytes = encoded->size() + (arc4IsDynamic(_elementType) ? 2 : 0);
	return shape;
}

} // namespace puyasol::builder
