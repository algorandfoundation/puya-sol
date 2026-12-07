/// @file SolMetaTypeAccess.cpp
/// type(X).max/min/name/interfaceId.

#include "builder/ast/SolMemberAccess.h"
#include "builder/abi/SelectorSemantics.h"
#include "builder/avm/EvmFeaturePolicy.h"
#include "builder/solc/SolcFacts.h"
#include "builder/types/TypeMapper.h"
#include "builder/types/TypeCoercion.h"
#include "builder/ast/calls/InnerCallHandlers.h"
#include "builder/solc/SolcTypes.h"

#include <libsolidity/ast/AST.h>
#include <sstream>

namespace puyasol::builder
{

using namespace solidity::frontend;

namespace
{

// type(uintN).max / type(uintN).min, type(EnumType).max / .min.
// Returns nullptr for other type arguments (matches the fallthrough).
std::shared_ptr<awst::Expression> buildTypeBounds(
	std::string const& member, Type const* typeArg,
	awst::SourceLocation const& loc)
{
	if (auto const* intType = typeAs<IntegerType>(typeArg))
	{
		// solc already computes both bounds as a 256-bit two's-complement u256
		// (min() = s2u(minValue()), max() = the signed/unsigned max). Route through
		// the shared canonicaliser (as the literal lowering does) for the right slot
		// width + wtype.
		solidity::u256 tc = (member == "max") ? intType->max() : intType->min();
		return builder::IntCoercion::canonicalIntConstant(tc, intType->numBits(), loc);
	}

	if (auto const* enumType = typeAs<EnumType>(typeArg))
	{
		return awst::makeIntegerConstant((member == "max")
			? std::to_string(enumType->numberOfMembers() - 1)
			: std::string("0"), loc, awst::WType::biguintType());
	}
	return nullptr;
}

// type(I).interfaceId uses solc's EIP-165 value under --evm-selectors.
// Compatibility mode XORs ARC-4 MethodConstants so interface IDs remain
// consistent with the selector values exposed by that mode.
std::shared_ptr<awst::Expression> buildInterfaceId(
	ContractContext& ctx, Type const* typeArg,
	awst::WType const* targetType, awst::SourceLocation const& loc)
{
	if (auto const* contractType = typeAs<ContractType>(typeArg))
	{
		if (builder::SelectorSemantics::enabled(ctx.typeMapper))
			return awst::makeBytesConstant(
				builder::SolcFacts::interfaceId(
					contractType->contractDefinition()),
				loc, awst::BytesEncoding::Base16, targetType);

		std::shared_ptr<awst::Expression> acc;
		// interfaceFunctionList(false) = own functions only, no inherited (mirrors solc).
		for (auto const& it: contractType->contractDefinition().interfaceFunctionList(false))
		{
			// ARC-4 selector so the XOR matches the XOR of f.selector values
			// (a public getter's by its declaration).
			auto sel = awst::makeMethodConstant(
				SelectorSemantics::buildMethodSelector(ctx, it.second->declaration(), *it.second),
				awst::WType::bytesType(), loc);
			acc = acc ? std::shared_ptr<awst::Expression>(awst::makeBytesBinOp(std::move(acc),
				awst::BytesBinaryOperator::BitXor, std::move(sel), loc)) : std::move(sel);
		}
		if (acc)
			return awst::makeReinterpretCast(std::move(acc), targetType, loc);
	}
	return awst::makeBytesConstant(
		{0, 0, 0, 0}, loc, awst::BytesEncoding::Base16, targetType);
}

} // anonymous namespace

std::shared_ptr<awst::Expression> SolMemberAccess::lowerMetaTypeMember()
{
	std::string member = memberName();
	auto const* baseType = baseExpression().annotation().type;

	// The base is `type(X)` (lowerMemberAccess).
	Type const* typeArg = typeAs<MagicType>(baseType)->typeArgument();

	if (member == "max" || member == "min")
		if (auto bounds = buildTypeBounds(member, typeArg, m_loc))
			return bounds;

	// type(C).name: solc gives the member to a contract type alone.
	if (member == "name")
		return awst::makeUtf8BytesConstant(dynamic_cast<ContractType const&>(*typeArg).contractDefinition().name(),
			m_loc, awst::WType::stringType());

	// EVM bytecode introspection has no AVM meaning: the deployed program is
	// TEAL, so any answer here — including solc's real object — describes a
	// contract that does not exist on chain. Hard error via the central policy.
	if (member == "creationCode" || member == "runtimeCode")
	{
		builder::EvmFeaturePolicy::report(
			member == "creationCode" ? builder::EvmFeature::CreationCode
				: builder::EvmFeature::RuntimeCode,
			m_ctx.typeMapper.profile(), m_loc);
		return awst::makeBytesConstant({}, m_loc);
	}

	if (member == "interfaceId")
		return buildInterfaceId(
			m_ctx, typeArg,
			m_ctx.typeMapper.map(m_memberAccess.annotation().type), m_loc);

	return nullptr;
}

} // namespace puyasol::builder
