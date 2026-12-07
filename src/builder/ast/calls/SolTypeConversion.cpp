/// @file SolTypeConversion.cpp
/// Type conversion calls: uint256(x), address(y), bytes32(z), bool(w), etc.

#include "builder/ast/SolFunctionCall.h"
#include "builder/avm/EvmFeaturePolicy.h"
#include "builder/avm/ExecutionContext.h"
#include "builder/solc/SolcConstFold.h"
#include "builder/solc/SolcFacts.h"
#include "builder/solc/SourceAnalysis.h"
#include "builder/types/TypeMapper.h"
#include "builder/types/TypeCoercion.h"
#include "builder/types/ConversionPlan.h"

#include "builder/storage/slot/EvmSlotLowering.h"
#include "builder/solc/SolcTypes.h"
#include "Logger.h"

namespace puyasol::builder
{

std::shared_ptr<awst::Expression> SolFunctionCall::lowerTypeConversion()
{
	auto* targetType = m_ctx.typeMapper.map(m_call.annotation().type);
	using namespace solidity::frontend;
	// algorand addresses are 32-byte accounts: no exact 160-bit or 20-byte form.
	if (auto const* source = m_call.arguments()[0]->annotation().type;
		m_ctx.typeMapper.profile().addressWidth() == AddressWidth::Account
		&& (typeAs<AddressType>(source) || typeAs<ContractType>(source))
		&& (typeAs<IntegerType>(m_call.annotation().type) || typeAs<FixedBytesType>(m_call.annotation().type)))
		Logger::instance().error("`" + m_call.annotation().type->toString(true) + "(address)`: an address is the "
			"32-byte AVM account under the ARC-4 profile, with no exact 160-bit form "
			"(--contract-abi evm gives 160-bit addresses)", m_loc);

	// `address(this)` / `payable(this)`: the application's address, the
	// same bzero(24) ++ itob(appId) as bare `this` (SolIdentifier).
	if (typeAs<solidity::frontend::AddressType>(m_call.annotation().type)
		&& SolcFacts::isThis(*m_call.arguments()[0]))
		return ExecutionContext::thisAddress(m_ctx.typeMapper.program(), awst::WType::accountType(), m_loc);

	// `address(L)` of a library: no application identity unless --delegatable
	// deploys and links it (ExecutionContext::libraryAddress).
	if (auto const* library = typeAs<solidity::frontend::TypeType>(m_call.arguments()[0]->annotation().type);
		library && typeAs<solidity::frontend::AddressType>(m_call.annotation().type)
		&& !m_ctx.typeMapper.program().delegatable)
		EvmFeaturePolicy::report(EvmFeature::LibraryAddress, m_ctx.typeMapper.profile(), m_loc);

	// Enum range check: EnumType(x) must assert x < numMembers
	if (typeAs<solidity::frontend::EnumType>(m_call.annotation().type))
		return handleEnumConversion();
	if (typeAs<solidity::frontend::IntegerType>(m_call.annotation().type))
		return convertValue(m_call.arguments()[0]->annotation().type, m_call.annotation().type, targetType,
			ConversionContext::ExplicitInteger, m_ctx.buildExpr(*m_call.arguments()[0]), m_loc);

	auto const* sourceType = m_call.arguments()[0]->annotation().type;
	auto const* solTarget = m_call.annotation().type;
	auto argument = m_ctx.buildExpr(*m_call.arguments()[0]);
	argument = EvmSlotLowering::materializeRefValue(m_ctx, m_scope,
		std::move(argument), sourceType, targetType, m_loc);
	// Solc has validated explicit conversion legality. Adapt only the target
	// carrier here; bytes20 addresses additionally need AVM's 32-byte width.
	using Category = solidity::frontend::Type::Category;
	if (solTarget->category() == Category::Address)
		switch (sourceType->category())
		{
		case Category::Integer:
		case Category::FixedBytes:
			warnKeylessAddress(m_ctx.typeMapper.profile(), "`address(" + sourceType->toString(true) + ")`",
				SolcConstFold::constantAddress(m_call), m_loc);
			break;
		case Category::RationalNumber:
			warnKeylessAddress(m_ctx.typeMapper.profile(), "an `address` of a number",
				SolcConstFold::constantAddress(m_call), m_loc);
			break;
		default: break;
		}
	switch (solTarget->category())
	{
	case Category::Address:
	case Category::Contract:
		if (sourceType->category() == Category::FixedBytes)
			return awst::makeAsAccount(awst::makeWord32(std::move(argument), m_loc), m_loc);
		[[fallthrough]];
	case Category::Bool:
	case Category::FixedBytes:
		return TypeCoercion::coerceScalar(std::move(argument), targetType, m_loc);
	default: break;
	}
	if (sourceType->isImplicitlyConvertibleTo(*solTarget))
		return convertValue(sourceType, solTarget, targetType, ConversionContext::Argument, std::move(argument), m_loc, &m_ctx.preEffects());

	// solc permits reference conversions only where implicitly convertible,
	// plus bytes <-> string views. It does not permit bytes-to-numeric arrays.
	auto const* sourceArray = typeAs<solidity::frontend::ArrayType>(sourceType);
	if (auto const* slice = typeAs<solidity::frontend::ArraySliceType>(sourceType))
		sourceArray = &slice->arrayType(); // solc delegates explicit conversion to the underlying array.
	auto const* targetArray = typeAs<solidity::frontend::ArrayType>(solTarget);
	if (sourceArray && targetArray && sourceArray->isByteArrayOrString()
		&& targetArray->isByteArrayOrString())
		return awst::makeReinterpretCast(std::move(argument), targetType, m_loc);
	Logger::instance().error("Unsupported explicit conversion from "
		+ sourceType->toString() + " to " + solTarget->toString(), m_loc);
	return awst::makeVoidConstant(m_loc);
}

// ─────────────────────────────────────────────────────────────────────
// Enum conversion with range check
// ─────────────────────────────────────────────────────────────────────

std::shared_ptr<awst::Expression> SolFunctionCall::handleEnumConversion()
{
	auto const* enumType = typeAs<solidity::frontend::EnumType>(
		m_call.annotation().type);
	auto argExpr = m_ctx.buildExpr(*m_call.arguments()[0]);
	// Check the full word before narrowing, even for a discarded cast.
	argExpr = TypeCoercion::checkedEnum(std::move(argExpr), enumType, m_loc, &m_ctx.preEffects());
	return TypeCoercion::coerceScalar(std::move(argExpr), m_ctx.typeMapper.map(enumType), m_loc);
}

} // namespace puyasol::builder
