/// @file SolAddressProperty.cpp
/// Address balance and explicitly adapted AVM code metadata.

#include "builder/ast/SolMemberAccess.h"
#include "builder/avm/ExecutionContext.h"
#include "builder/solc/SourceAnalysis.h"
#include "builder/solc/SolcConstFold.h"
#include "awst/NameGen.h"
#include "builder/avm/EvmFeaturePolicy.h"
#include "builder/avm/AppCodeSizeLowering.h"
#include "builder/ast/calls/InnerCallHandlers.h"
#include "builder/types/ApplicationTarget.h"
#include "builder/types/TypeMapper.h"
#include "builder/types/TypeCoercion.h"
#include "Logger.h"

namespace puyasol::builder
{

namespace
{

std::shared_ptr<awst::Expression> readApprovalProgram(
	ContractContext& ctx, std::shared_ptr<awst::Expression> appId,
	awst::SourceLocation const& loc)
{
	auto const* tupleType = awst::withFlag(awst::WType::bytesType());
	auto appParamsGet = awst::makeAppParamsGet("AppApprovalProgram", std::move(appId), tupleType, loc);
	// Stash (bytes, bool) into a fresh temp before extracting the bytes elem.
	// puya's TupleItemExpression miscompiles pop ordering for a raw
	// IntrinsicCall; VarExpression works (same pattern as SolNewExpression).
	// Unique names keep multiple reads in the same expression independent.
	auto tmp = [&, result = awst::Local::fresh("__app_program_result_", "SolAddressProperty.s_appProgramTmpCounter", tupleType, 1)] {
		return result.at(loc);
	};
	ctx.preEffects().push_back(awst::makeAssignmentStatement(tmp(), std::move(appParamsGet), loc));
	// Missing apps return a uint64 zero VALUE, not bytes: guard extraction.
	return awst::makeConditional(awst::makeTupleItem(tmp(), 1, awst::WType::boolType(), loc),
		awst::makeTupleItem(tmp(), 0, awst::WType::bytesType(), loc), awst::makeBytesConstant({}, loc),
		awst::WType::bytesType(), loc);
}

std::shared_ptr<awst::Expression> buildAddressBalance(
	ContractContext& ctx, solidity::frontend::MemberAccess const& node, awst::SourceLocation const& loc)
{
	EvmFeaturePolicy::report(
		EvmFeature::AddressBalance, ctx.typeMapper.profile(), loc);

	// A contract value (bzero24 ++ appId), from `address(c)` or stored in an
	// `address`, names its application's escrow, as payments resolve it.
	auto value = ctx.buildExpr(node.expression());
	if (ExecutionContext::isAppAddress(value.get()))
		return awst::makeUInt64ToBiguint(ExecutionContext::selfBalance(ctx.typeMapper, loc), loc);
	auto base = TypeCoercion::coerceForAssignment(std::move(value), awst::WType::accountType(), loc);
	// Solidity balance is uint256.
	return awst::makeUInt64ToBiguint(ExecutionContext::balanceOf(ctx.typeMapper, ApplicationTarget::account(
		ctx.typeMapper, std::move(base), "balance target application does not exist", loc), loc), loc);
}

} // anonymous namespace

std::shared_ptr<awst::Expression> SolMemberAccess::buildCodeMetadata(
	ContractContext& ctx, Context& scope,
	solidity::frontend::Expression const& source, CodeProperty property,
	awst::SourceLocation const& loc)
{
	// Even a constant metadata result must evaluate its receiver, including
	// calls, reverts and delayed storage write-backs, exactly once.
	auto receiver = ctx.lower(source);
	bool const self = ExecutionContext::isAppAddress(receiver.value.get());
	auto const constant = SolcConstFold::constantAddress(source);
	bool const zero = constant && *constant == 0;
	bool const precompile = detectPrecompileAddress(source).has_value();
	auto address = ctx.emitSequencedOperand(
		std::move(receiver.effects), std::move(receiver.value), true, loc);
	auto empty = [&]() -> std::shared_ptr<awst::Expression> {
		if (property == CodeProperty::Size)
			return awst::makeZero(loc, awst::WType::uint64Type());
		auto bytes = awst::makeBytesConstant({}, loc);
		if (property == CodeProperty::Hash)
			return awst::makeReinterpretCast(awst::makeKeccak256(bytes, loc),
				ctx.typeMapper.createType<awst::BytesWType>(32), loc);
		return bytes;
	};
	if (property == CodeProperty::Hash)
	{
		if (!self && !zero && !precompile)
			Logger::instance().error(
				"`address(addr).codehash` is supported for this contract, the zero address and a precompile "
				"address only: another account's code cannot be read as EVM code on the AVM.", loc);
		else
			Logger::instance().warning(
				"`address.codehash` uses AVM approval-program bytes, not EVM "
				"bytecode identity. Self during construction hashes empty code; "
				"constant zero/precompile addresses use the compiler's "
				"zero/empty-code convention, not an account-state lookup.", loc);
		if (!self && !precompile)
			return awst::makeBytesConstant(std::vector<uint8_t>(32, 0), loc,
				awst::BytesEncoding::Base16, ctx.typeMapper.createType<awst::BytesWType>(32));
	}
	else
		Logger::instance().warning(property == CodeProperty::Size
			? "`address.code.length` returns allocated AVM program capacity, not exact "
			  "EVM code size. Only self and zero-padded application-id addresses resolve; "
			  "missing applications read as zero."
			: "`address.code` returns AVM approval-program bytes, not EVM bytecode. "
			  "Only self and zero-padded application-id addresses resolve; missing "
			  "applications read as empty. Programs exceeding the AVM stack byte-value "
			  "limit cannot be materialised.", loc);

	if (zero || precompile || (self && scope.isInConstructor()))
		return empty();

	auto currentId = ExecutionContext::appId(ctx.typeMapper.program(), loc);
	auto appId = ApplicationTarget::resolve(ctx.typeMapper, std::move(address), loc);
	if (property == CodeProperty::Size)
		return lowerAppCodeSize(ctx.typeMapper, std::move(appId), loc,
			ctx.preEffects(), scope.isInConstructor());
	appId = ctx.emitSequencedOperand({}, std::move(appId), true, loc);
	// AVM reference zero aliases self. Suppress it, and only the current
	// contract during construction, before issuing any application lookup.
	std::shared_ptr<awst::Expression> readable = awst::makeNumericCompare(appId, awst::NumericComparison::Ne,
		awst::makeZero(loc), loc);
	if (scope.isInConstructor())
		readable = awst::makeNumericCompare(
			awst::makeConditional(readable, appId, currentId, awst::WType::uint64Type(), loc),
			awst::NumericComparison::Ne, currentId, loc);
	// Code the constructor reaches: self has no code while it runs.
	else if (ctx.typeMapper.analysis().constructorReadsCode(ctx.currentContract.id()))
		readable = awst::makeBoolBinOp(std::move(readable), awst::BinaryBooleanOperator::And,
			awst::makeBoolBinOp(awst::makeNot(ExecutionContext::underConstruction(ctx.typeMapper, loc), loc),
				awst::BinaryBooleanOperator::Or,
				awst::makeNumericCompare(appId, awst::NumericComparison::Ne, currentId, loc), loc), loc);
	auto read = ctx.lowerOperand([&]() -> std::shared_ptr<awst::Expression> {
		auto code = readApprovalProgram(ctx, appId, loc);
		if (property == CodeProperty::Hash)
			return awst::makeReinterpretCast(awst::makeKeccak256(code, loc),
				ctx.typeMapper.createType<awst::BytesWType>(32), loc);
		return code;
	});
	auto noCode = ctx.lowerOperand(empty);
	auto* type = read.value->wtype;
	return ctx.emitConditional(readable, std::move(read), std::move(noCode), type, loc);
}

std::shared_ptr<awst::Expression> SolMemberAccess::lowerAddressProperty()
{
	auto const& member = memberName();
	if (member == "balance")
		return buildAddressBalance(m_ctx, m_memberAccess, m_loc);
	if (member == "code" || member == "codehash")
		return buildCodeMetadata(m_ctx, m_scope, baseExpression(),
			member == "code" ? CodeProperty::Bytes : CodeProperty::Hash, m_loc);

	// `send`, `transfer` and the low-level calls, named and not called: no value. buildMemberAccess runs
	// what the address is taken from.
	return nullptr;
}

} // namespace puyasol::builder
