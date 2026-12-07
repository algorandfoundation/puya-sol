#include "builder/types/SolIntType.h"
#include "builder/solc/SolcTypes.h"

#include <libsolidity/ast/Types.h>

namespace puyasol::builder
{

std::optional<SolIntType> SolIntType::fromSol(solidity::frontend::Type const* _type)
{
	using namespace solidity::frontend;
	if (!_type)
		return std::nullopt;
	if (auto const* udvt = typeAs<UserDefinedValueType>(_type))
		_type = &udvt->underlyingType();
	if (auto const* intType = typeAs<IntegerType>(_type))
		return SolIntType{intType->numBits(), intType->isSigned()};
	return std::nullopt;
}

std::optional<SolIntType> SolIntType::fromSolOrEnum(solidity::frontend::Type const* _type)
{
	using namespace solidity::frontend;
	if (!_type)
		return std::nullopt;
	if (auto const* enumType = typeAs<EnumType>(_type))
		_type = enumType->encodingType();
	return fromSol(_type);
}

std::optional<SolIntType> SolIntType::fromArc4(awst::WType const* _type)
{
	auto const* arc4 = wtypeAs<awst::ARC4UIntN>(_type);
	if (!arc4)
		return std::nullopt;
	return SolIntType{static_cast<unsigned>(arc4->n()), arc4->isSigned()};
}

} // namespace puyasol::builder
