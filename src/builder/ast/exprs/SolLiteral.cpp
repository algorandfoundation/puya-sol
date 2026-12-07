/// @file SolLiteral.cpp — literal expression translation.

#include "builder/ast/SolExpression.h"
#include "builder/avm/EvmFeaturePolicy.h"
#include "builder/solc/SolcConstFold.h"
#include <libsolidity/ast/ASTForward.h>
#include "Logger.h"
#include "builder/types/TypeMapper.h"
#include "builder/types/TypeCoercion.h"
#include "builder/solc/SolcTypes.h"

#include <libsolidity/ast/AST.h>
#include <libsolutil/Numeric.h>
#include <libsolutil/UTF8.h>
#include <sstream>

namespace puyasol::builder
{

using namespace solidity::frontend;

std::shared_ptr<awst::Expression> SolExpression::lowerLiteral(Literal const& _literal)
{
	switch (_literal.token())
	{
	case Token::TrueLiteral:
		return awst::makeTrue(m_loc);
	case Token::FalseLiteral:
		return awst::makeFalse(m_loc);
	case Token::Number:
	{
		auto* mappedType = m_ctx.typeMapper.map(m_solType);
		if (mappedType != awst::WType::uint64Type() && mappedType != awst::WType::biguintType())
			mappedType = awst::WType::biguintType();
		// A number literal's type is RationalNumberType (never a concrete intN here:
		// m_solType = annotation().type), so no signed sub-word wrap is reachable —
		// negative literals are UnaryOperation, type(T).min is lowerMetaTypeMember, and
		// explicit casts are lowerTypeConversion. The shared helper just promotes to
		// biguint when the magnitude overflows uint64.
		if (auto const* ratType = typeAs<RationalNumberType>(m_solType))
			return builder::IntCoercion::rationalIntConstant(
				ratType->literalValue(nullptr), mappedType, m_loc);
		// Non-rational fallthrough (an address literal): its digits, without the underscores solc allows.
		auto e = awst::makeIntegerConstant(_literal.valueWithoutUnderscores(), m_loc, mappedType);
		// Solc classifies checksummed address literals as AddressType, not
		// rationals. Give them the same 32-byte carrier as converted accounts.
		if (typeAs<AddressType>(m_solType))
		{
			warnKeylessAddress(m_ctx.typeMapper.profile(), "a 20-byte address literal",
				SolcConstFold::constantAddress(_literal), m_loc);
			return TypeCoercion::coerceScalar(std::move(e), awst::WType::accountType(), m_loc);
		}
		return e;
	}
	case Token::StringLiteral:
		// Solc permits arbitrary escaped bytes for bytes/bytesN, but requires
		// UTF-8 for string conversion. Keep non-text literals as byte constants
		// even when a tuple snapshot precedes their destination conversion.
		if (solidity::util::validateUTF8(_literal.value()))
			return awst::makeStringConstant(_literal.value(), m_loc);
		[[fallthrough]];
	case Token::HexStringLiteral:
	{
		auto const& raw = _literal.value();
		return awst::makeBytesConstant(
			std::vector<uint8_t>(raw.begin(), raw.end()), m_loc);
	}
	default:
	{
		return awst::makeStringConstant(_literal.value(), m_loc);
	}
	}
}

} // namespace puyasol::builder
