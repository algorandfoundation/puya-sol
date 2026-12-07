#include "awst/WType.h"

#include <array>
#include <map>
#include <string_view>

namespace puyasol::awst
{

bool structurallyEquivalent(WType const* _lhs, WType const* _rhs)
{
	// One type: one kind and one serialized form. Each arm compares the fields serializeWType writes for the
	// kind (the JSON class, name and mutability of every type, then its parameters, recursively).
	if (_lhs == _rhs)
		return true;
	if (!_lhs || !_rhs || _lhs->kind() != _rhs->kind() || std::string_view{_lhs->jsonType()} != _rhs->jsonType()
		|| _lhs->name() != _rhs->name() || _lhs->immutable() != _rhs->immutable())
		return false;
	auto const sameTypes = [](std::vector<WType const*> const& _a, std::vector<WType const*> const& _b) {
		return std::equal(_a.begin(), _a.end(), _b.begin(), _b.end(), structurallyEquivalent);
	};
	switch (_lhs->kind())
	{
	case WTypeKind::Bytes:
		return static_cast<BytesWType const*>(_lhs)->length() == static_cast<BytesWType const*>(_rhs)->length();
	case WTypeKind::ARC4UIntN:
	{
		auto const* lhs = static_cast<ARC4UIntN const*>(_lhs);
		auto const* rhs = static_cast<ARC4UIntN const*>(_rhs);
		return lhs->n() == rhs->n() && lhs->arc4Alias() == rhs->arc4Alias();
	}
	case WTypeKind::ARC4UFixedNxM:
	{
		auto const* lhs = static_cast<ARC4UFixedNxM const*>(_lhs);
		auto const* rhs = static_cast<ARC4UFixedNxM const*>(_rhs);
		return lhs->n() == rhs->n() && lhs->m() == rhs->m();
	}
	case WTypeKind::ARC4Tuple:
		return sameTypes(static_cast<ARC4Tuple const*>(_lhs)->types(), static_cast<ARC4Tuple const*>(_rhs)->types());
	case WTypeKind::ARC4DynamicArray:
	{
		auto const* lhs = static_cast<ARC4DynamicArray const*>(_lhs);
		auto const* rhs = static_cast<ARC4DynamicArray const*>(_rhs);
		return structurallyEquivalent(lhs->elementType(), rhs->elementType()) && lhs->arc4Alias() == rhs->arc4Alias();
	}
	case WTypeKind::ARC4StaticArray:
	{
		auto const* lhs = static_cast<ARC4StaticArray const*>(_lhs);
		auto const* rhs = static_cast<ARC4StaticArray const*>(_rhs);
		return structurallyEquivalent(lhs->elementType(), rhs->elementType())
			&& lhs->arraySize() == rhs->arraySize() && lhs->arc4Alias() == rhs->arc4Alias();
	}
	case WTypeKind::ARC4Struct:
	{
		auto const* lhs = static_cast<ARC4Struct const*>(_lhs);
		auto const* rhs = static_cast<ARC4Struct const*>(_rhs);
		return lhs->frozen() == rhs->frozen() && std::equal(lhs->fields().begin(), lhs->fields().end(),
			rhs->fields().begin(), rhs->fields().end(), [](auto const& _a, auto const& _b) {
				return _a.first == _b.first && structurallyEquivalent(_a.second, _b.second);
			});
	}
	case WTypeKind::WTuple:
	{
		auto const* lhs = static_cast<WTuple const*>(_lhs);
		auto const* rhs = static_cast<WTuple const*>(_rhs);
		return sameTypes(lhs->types(), rhs->types()) && lhs->names() == rhs->names();
	}
	case WTypeKind::WInnerTransactionFields:
	case WTypeKind::WInnerTransaction:
		return static_cast<WInnerTransactionBase const*>(_lhs)->transactionType()
			== static_cast<WInnerTransactionBase const*>(_rhs)->transactionType();
	default:
		// Basic types: the class, name and mutability compared above are all they write.
		return true;
	}
}

namespace
{
// Concrete type for basic singletons (accesses protected WType ctor).
struct BasicWType: public WType
{
	BasicWType(std::string _name, WTypeKind _kind, bool _immutable = true)
		: WType(std::move(_name), _kind, _immutable)
	{
	}
};

// ARC4 basic type — serializes with _type: "ARC4Type" for puya compat.
struct ARC4BasicWType: public WType
{
	ARC4BasicWType(std::string _name)
		: WType(std::move(_name), WTypeKind::Basic, true)
	{
	}
	char const* jsonType() const override { return "ARC4Type"; }
};

// Singleton basic types — allocated once, never freed (static lifetime).
BasicWType const g_voidType("void", WTypeKind::Basic, true);
BasicWType const g_boolType("bool", WTypeKind::Basic, true);
BasicWType const g_uint64Type("uint64", WTypeKind::Basic, true);
BasicWType const g_biguintType("biguint", WTypeKind::Basic, true);
BasicWType const g_stringType("string", WTypeKind::Basic, true);
BytesWType const g_bytesType(std::nullopt);
BasicWType const g_accountType("account", WTypeKind::Basic, true);
BasicWType const g_applicationType("application", WTypeKind::Basic, true);
BasicWType const g_stateKeyType("state_key", WTypeKind::Basic, true);
BasicWType const g_boxKeyType("box_key", WTypeKind::Basic, true);
ARC4BasicWType const g_arc4BoolType("arc4.bool");
} // namespace

WType const* WType::voidType() { return &g_voidType; }
WType const* WType::boolType() { return &g_boolType; }
WType const* WType::uint64Type() { return &g_uint64Type; }
WType const* WType::biguintType() { return &g_biguintType; }
WType const* WType::stringType() { return &g_stringType; }
WType const* WType::bytesType() { return &g_bytesType; }
WType const* WType::accountType() { return &g_accountType; }
WType const* WType::applicationType() { return &g_applicationType; }
WType const* WType::stateKeyType() { return &g_stateKeyType; }
WType const* WType::boxKeyType() { return &g_boxKeyType; }
WType const* WType::arc4BoolType() { return &g_arc4BoolType; }
WType const* WType::innerTransactionFieldsType(int _txnType)
{
	static std::array<WInnerTransactionFields const, 6> const s_types{
		WInnerTransactionFields(1), WInnerTransactionFields(2), WInnerTransactionFields(3),
		WInnerTransactionFields(4), WInnerTransactionFields(5), WInnerTransactionFields(6)};
	return &s_types.at(static_cast<size_t>(_txnType - 1));
}
WType const* WType::innerTransactionType(int _txnType)
{
	static std::array<WInnerTransaction const, 6> const s_types{
		WInnerTransaction(1), WInnerTransaction(2), WInnerTransaction(3),
		WInnerTransaction(4), WInnerTransaction(5), WInnerTransaction(6)};
	return &s_types.at(static_cast<size_t>(_txnType - 1));
}
WType const* WType::submittedType(std::vector<int> const& _txnTypes)
{
	if (_txnTypes.size() == 1) return innerTransactionType(_txnTypes.front());
	static std::map<std::vector<int>, WTuple const> s_groups;
	auto group = s_groups.find(_txnTypes);
	if (group == s_groups.end())
	{
		std::vector<WType const*> types;
		for (int const type: _txnTypes) types.push_back(innerTransactionType(type));
		group = s_groups.try_emplace(_txnTypes, std::move(types)).first;
	}
	return &group->second;
}
WTuple const* withFlag(WType const* _type)
{
	static std::map<WType const*, WTuple const> s_tuples;
	return &s_tuples.try_emplace(_type, std::vector<WType const*>{_type, WType::boolType()}).first->second;
}

} // namespace puyasol::awst
