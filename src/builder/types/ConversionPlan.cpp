#include "builder/types/ConversionPlan.h"
#include "builder/types/TypeCoercion.h"
#include "builder/solc/SolcTypes.h"
#include "Logger.h"

#include <libsolidity/ast/Types.h>

namespace puyasol::builder
{

namespace
{
/// A slot handle (a biguint slot)
/// of a storage struct or array, about to convert to the aggregate's value:
/// EvmSlotLowering::materializeRefValue's own condition, unmet because the
/// site never read the referenced value (convertOperand does).
bool unreadStorageReference(solidity::frontend::Type const* _source, awst::WType const* _value, awst::WType const* _target)
{
	using namespace solidity::frontend;
	if (!_source || !_value || !_target || !_source->dataStoredIn(DataLocation::Storage)
		|| (!typeAs<StructType>(_source) && !typeAs<ArrayType>(_source)))
		return false;
	auto const* tuple = dynamic_cast<awst::WTuple const*>(_value);
	auto const* base = tuple && tuple->types().size() == 2 && tuple->types()[1] == awst::WType::uint64Type()
		? awst::asBytesWType(tuple->types()[0]) : nullptr;
	if (_value != awst::WType::biguintType() && !(base && base->length() == 32))
		return false;
	auto const kind = _target->kind();
	return kind == awst::WTypeKind::ARC4Struct || kind == awst::WTypeKind::ARC4StaticArray
		|| kind == awst::WTypeKind::ARC4DynamicArray || kind == awst::WTypeKind::Bytes
		|| _target == awst::WType::stringType();
}
} // namespace

std::shared_ptr<awst::Expression> convertValue(
	solidity::frontend::Type const* _source,
	solidity::frontend::Type const* _target,
	awst::WType const* _targetRepresentation,
	ConversionContext _context,
	std::shared_ptr<awst::Expression> _value,
	awst::SourceLocation const& _loc,
	std::vector<std::shared_ptr<awst::Statement>>* _pre)
{
	using Context = ConversionContext;
	if (!_value) return nullptr;
	if (_context == Context::ExplicitInteger)
	{
		_value = TypeCoercion::checkedEnum(std::move(_value), _source, _loc);
		// Fixed bytes and addresses carry their numeric magnitude in bytes;
		// use biguint first so a wide source never reaches AVM's 8-byte btoi.
		if (_value->wtype == awst::WType::accountType()
			|| (_value->wtype && _value->wtype->kind() == awst::WTypeKind::Bytes))
			_value = awst::makeAsBiguint(std::move(_value), _loc);
		return IntCoercion::convertInteger(
			std::move(_value), _source, _target, _targetRepresentation, _loc, /*explicit*/ true);
	}
	char const* site = "implicit conversion";
	switch (_context)
	{
	case Context::Assignment: site = "assignment"; break;
	case Context::Initialization: site = "variable-declaration init"; break;
	case Context::Argument: site = "internal-call arg"; break;
	case Context::Return: site = "return"; break;
	case Context::AbiArgument: site = "ABI-call arg"; break;
	case Context::ExplicitInteger: break; // handled above; not an implicit conversion
	}
	IntCoercion::assertImplicitlyConvertible(_source, _target, _loc, site);
	// A tuple snapshot can hide the literal node, but solc still gives its
	// exact byte count. Preserve the value's evaluation and pad using that fact.
	if (auto const* literal = typeAs<solidity::frontend::StringLiteralType>(_source))
		if (auto const* bytes = typeAs<solidity::frontend::FixedBytesType>(_target);
			bytes && literal->value().size() <= bytes->numBytes())
			_value = awst::makeReinterpretCast(awst::makeRightPad(
				awst::makeAsBytes(std::move(_value), _loc),
				static_cast<int>(bytes->numBytes() - literal->value().size()), _loc),
				_targetRepresentation, _loc);
	// Solc gives each tuple component its own conversion. Representation-only
	// casts lose signed widening, including when the tuple is returned by a call.
	if (auto const* target = typeAs<solidity::frontend::TupleType>(_target))
	{
		if (target->components().empty()) return _value;
		auto const* source = typeAs<solidity::frontend::TupleType>(_source);
		auto const* sourceW = wtypeAs<awst::WTuple>(_value->wtype);
		auto const* targetW = wtypeAs<awst::WTuple>(_targetRepresentation);
		solAssert(source && sourceW && targetW, "tuple conversion between values that are not tuples");
		solAssert(source->components().size() == target->components().size(), "tuple conversion: the component counts differ");
		solAssert(sourceW->types().size() == targetW->types().size(), "tuple conversion: the item counts differ");
		auto items = awst::tupleItems(std::move(_value), _loc, _pre);
		auto result = awst::makeTupleExpression(targetW, _loc);
		for (size_t i = 0; i < target->components().size(); ++i)
			result->items.push_back(convertValue(source->components()[i],
				target->components()[i], targetW->types()[i], _context, std::move(items[i]), _loc, _pre));
		return result;
	}
	if (unreadStorageReference(_source, _value->wtype, _targetRepresentation))
	{
		// A compiler bug at the calling site, reported there instead of as puya's
		// "cannot encode (bytes[32],uint64,)" (or a reinterpretation of the slot).
		Logger::instance().error(std::string("internal: a storage reference reached a ") + site
			+ " conversion as its slot handle; its value was never read", _loc);
		return _value;
	}
	_value = TypeCoercion::coerceForAssignment(
		std::move(_value), _targetRepresentation, _loc, _pre);
	if (_context == Context::AbiArgument)
		_value = TypeCoercion::checkedEnum(std::move(_value), _target, _loc);
	return IntCoercion::convertInteger(
		std::move(_value), _source, _target, _targetRepresentation, _loc, /*explicit*/ false);
}

} // namespace puyasol::builder
