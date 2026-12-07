#pragma once

/// @file SolcTypes.h
/// Category-checked downcasts for solc `Type` and awst `WType` pointers.
///
/// Both hierarchies carry their own discriminator (`Type::category()`,
/// `WType::kind()`), and every LEAF class below owns exactly one value of it,
/// so a discriminator compare plus `static_cast` answers the same question a
/// `dynamic_cast` does without the RTTI walk. Like `dynamic_cast`, both
/// helpers map nullptr to nullptr.
///
/// Deliberately no trait for the shared bases (`Type`, `CompositeType`,
/// `ReferenceType`; `WType` and the internal basic singletons): several
/// categories share those, so they keep `dynamic_cast`. A missing trait is a
/// compile error, never a wrong answer.

#include "awst/WType.h"

#include <libsolidity/ast/Types.h>

namespace puyasol::builder
{

/// Leaf solc type class -> its Type::Category (1:1, see libsolidity/ast/Types.h).
template<class T> struct TypeCategory;
using SolCategory = solidity::frontend::Type::Category;
template<> struct TypeCategory<solidity::frontend::AddressType> { static constexpr auto value = SolCategory::Address; };
template<> struct TypeCategory<solidity::frontend::IntegerType> { static constexpr auto value = SolCategory::Integer; };
template<> struct TypeCategory<solidity::frontend::RationalNumberType> { static constexpr auto value = SolCategory::RationalNumber; };
template<> struct TypeCategory<solidity::frontend::StringLiteralType> { static constexpr auto value = SolCategory::StringLiteral; };
template<> struct TypeCategory<solidity::frontend::BoolType> { static constexpr auto value = SolCategory::Bool; };
template<> struct TypeCategory<solidity::frontend::ArrayType> { static constexpr auto value = SolCategory::Array; };
template<> struct TypeCategory<solidity::frontend::ArraySliceType> { static constexpr auto value = SolCategory::ArraySlice; };
template<> struct TypeCategory<solidity::frontend::FixedBytesType> { static constexpr auto value = SolCategory::FixedBytes; };
template<> struct TypeCategory<solidity::frontend::ContractType> { static constexpr auto value = SolCategory::Contract; };
template<> struct TypeCategory<solidity::frontend::StructType> { static constexpr auto value = SolCategory::Struct; };
template<> struct TypeCategory<solidity::frontend::EnumType> { static constexpr auto value = SolCategory::Enum; };
template<> struct TypeCategory<solidity::frontend::UserDefinedValueType> { static constexpr auto value = SolCategory::UserDefinedValueType; };
template<> struct TypeCategory<solidity::frontend::TupleType> { static constexpr auto value = SolCategory::Tuple; };
template<> struct TypeCategory<solidity::frontend::FunctionType> { static constexpr auto value = SolCategory::Function; };
template<> struct TypeCategory<solidity::frontend::MappingType> { static constexpr auto value = SolCategory::Mapping; };
template<> struct TypeCategory<solidity::frontend::TypeType> { static constexpr auto value = SolCategory::TypeType; };
template<> struct TypeCategory<solidity::frontend::MagicType> { static constexpr auto value = SolCategory::Magic; };

/// `dynamic_cast<T const*>(t)` for a leaf solc type class T: nullptr in,
/// nullptr out; nullptr when t's category is not T's.
template<class T>
T const* typeAs(solidity::frontend::Type const* t)
{
	return t && t->category() == TypeCategory<T>::value ? static_cast<T const*>(t) : nullptr;
}

/// True if `_t` is a MappingType, or any array/struct that (recursively)
/// contains one. Such a value is uncopyable: its only value uses are pointer
/// bindings. Solc's predicate requires a nameable type; literal/magic types
/// cannot contain stored mappings.
inline bool containsMappingType(solidity::frontend::Type const* _t)
{
	return _t && _t->nameable() && _t->containsNestedMapping();
}

/// Leaf awst WType class -> its WTypeKind (1:1, see awst/WType.h).
template<class T> struct WTypeKindOf;
template<> struct WTypeKindOf<awst::BytesWType> { static constexpr auto value = awst::WTypeKind::Bytes; };
template<> struct WTypeKindOf<awst::ARC4UIntN> { static constexpr auto value = awst::WTypeKind::ARC4UIntN; };
template<> struct WTypeKindOf<awst::ARC4UFixedNxM> { static constexpr auto value = awst::WTypeKind::ARC4UFixedNxM; };
template<> struct WTypeKindOf<awst::ARC4Tuple> { static constexpr auto value = awst::WTypeKind::ARC4Tuple; };
template<> struct WTypeKindOf<awst::ARC4DynamicArray> { static constexpr auto value = awst::WTypeKind::ARC4DynamicArray; };
template<> struct WTypeKindOf<awst::ARC4StaticArray> { static constexpr auto value = awst::WTypeKind::ARC4StaticArray; };
template<> struct WTypeKindOf<awst::ARC4Struct> { static constexpr auto value = awst::WTypeKind::ARC4Struct; };
template<> struct WTypeKindOf<awst::WTuple> { static constexpr auto value = awst::WTypeKind::WTuple; };
template<> struct WTypeKindOf<awst::WInnerTransactionFields> { static constexpr auto value = awst::WTypeKind::WInnerTransactionFields; };
template<> struct WTypeKindOf<awst::WInnerTransaction> { static constexpr auto value = awst::WTypeKind::WInnerTransaction; };

/// `dynamic_cast<T const*>(w)` for a leaf awst WType class T; nullptr-safe.
template<class T>
T const* wtypeAs(awst::WType const* w)
{
	return w && w->kind() == WTypeKindOf<T>::value ? static_cast<T const*>(w) : nullptr;
}

}
