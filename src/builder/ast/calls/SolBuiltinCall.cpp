#include "builder/ast/SolFunctionCall.h"
#include "builder/calls/NativePayment.h"
#include "builder/calls/Precompile.h"
#include "builder/calls/ApplicationCall.h"
#include "awst/NameGen.h"
#include "builder/avm/BigUIntMathHelpers.h"
#include "builder/solc/SolcFacts.h"
#include "builder/avm/Ripemd160Builder.h"
#include "builder/avm/BuildArtifacts.h"
#include "builder/avm/EvmFeaturePolicy.h"
#include "builder/context/ContractContext.h"
#include "builder/storage/slot/EvmSlotLowering.h"
#include "builder/types/TypeMapper.h"
#include "Logger.h"

#include <libsolidity/ast/AST.h>
#include <libsolidity/ast/ASTUtils.h>

#include <sstream>

namespace puyasol::builder
{

namespace
{
std::shared_ptr<awst::Expression> buildEcrecover(
	ContractContext& _ctx,
	std::vector<std::shared_ptr<awst::Expression>>& _args,
	awst::SourceLocation const& _loc)
{
	// ecrecover(bytes32 hash, uint8 v, bytes32 r, bytes32 s) → address.
	if (_args.size() != 4) return nullptr;

	// Normalise each word operand to 32 bytes. uint64 (e.g. a literal 0 arg)
	// can't reinterpret to bytes (not bytes-backed) — itob + left-pad; biguint is
	// minimal-length — ARC4-encode to a full uint256 word; bytes[N] reinterprets.
	auto toBytes = [&](std::shared_ptr<awst::Expression> expr) -> std::shared_ptr<awst::Expression> {
		if (expr->wtype == awst::WType::uint64Type())
			return awst::makeUInt64Word(std::move(expr), _loc);
		if (expr->wtype == awst::WType::biguintType())
			return awst::makeAsBytes(
				awst::makeARC4Encode(std::move(expr),
					_ctx.typeMapper.createType<awst::ARC4UIntN>(256), _loc),
				_loc);
		return awst::makeAsBytesIfNeeded(std::move(expr), _loc);
	};
	// v is uint8 at the language level, so a uint64 carrier holds it exactly.
	auto v = std::move(_args[1]);
	if (v->wtype != awst::WType::uint64Type())
		v = awst::makeBtoi(awst::makeAsBytes(std::move(v), _loc), _loc);

	// v, r and s are read by the range checks and the recovery, so they are
	// pinned. Names are unique per call: all pre-effects flush before any reads
	// lower, so `ecrecover(a)==ecrecover(b)` with a shared name would have both
	// sides read the second call's operands.
	auto id = std::to_string(awst::NameGen::next("BuiltinCallables.s_ecrecoverTmpCounter") + 1);
	auto pin = [&](char const* _operand, std::shared_ptr<awst::Expression> _value) {
		auto name = awst::generatedName("__ecrecover_") + _operand + "_" + id;
		auto const* type = _value->wtype;
		_ctx.preEffects().push_back(awst::makeAssignmentStatement(
			awst::makeVarExpression(name, type, _loc), std::move(_value), _loc));
		return std::function<std::shared_ptr<awst::Expression>()>(
			[name, type, _loc] { return awst::makeVarExpression(name, type, _loc); });
	};
	auto readV = pin("v", std::move(v));
	auto readR = pin("r", toBytes(std::move(_args[2])));
	auto readS = pin("s", toBytes(std::move(_args[3])));
	// EVM ecrecover returns address(0) for v ∉ {27,28}, r ∉ [1,N-1], s ∉ [1,N-1];
	// AVM ecdsa_pk_recover would panic, so it only runs on valid operands.
	// (Residue: an in-range r whose x-coordinate isn't on the curve still
	// panics where EVM returns 0 — not checkable without the recover itself.)
	warnKeylessAddress(_ctx.typeMapper.profile(), "ecrecover's result", std::nullopt, _loc);
	// solc calls precompile 1, whose output is then the return data: the address as a word, nothing for operands it
	// refuses. The result is the output word, which solc zeroes before the call.
	bool const returnData = ApplicationCall::returnDataRead(_ctx.typeMapper);
	auto recovered = builder::ecRecover(_ctx.typeMapper, toBytes(std::move(_args[0])), readV, readR, readS,
		returnData ? std::shared_ptr<awst::Expression>(awst::makeBytesConstant({}, _loc)) : awst::makeBzero(32, _loc),
		_loc, _ctx.preEffects());
	if (returnData)
		recovered = awst::makeZeroExtendToN(
			ApplicationCall::setReturnData(_ctx.typeMapper, std::move(recovered), _loc, _ctx.preEffects()), 32, _loc);
	return awst::makeAsAccount(std::move(recovered), _loc);
}

/// `addmod`/`mulmod`'s division-by-zero check of the modulus `_z` (solc's Panic 0x12; no payload on the AVM).
std::shared_ptr<awst::Expression> modulusIsNotZero(std::shared_ptr<awst::Expression> const& _z,
	awst::SourceLocation const& _loc)
{
	return awst::makeAssert(awst::makeNumericCompare(_z, awst::NumericComparison::Ne,
		awst::makeBiguintConstant("0", _loc), _loc), _loc, "modulo by zero");
}

/// Builtin value lowering after CallOperands has sequenced the arguments.
/// Dispatch uses solc's resolved kind, never the spelling of the callee.
std::shared_ptr<awst::Expression> buildBuiltinCall(
	ContractContext& ctx,
	solidity::frontend::FunctionType::Kind kind,
	std::vector<std::shared_ptr<awst::Expression>> args,
	awst::SourceLocation const& loc)
{
	using Kind = solidity::frontend::FunctionType::Kind;
	switch (kind)
	{
	case Kind::KECCAK256:
	case Kind::SHA256:
	{
		auto call = awst::makeIntrinsicCall(
			kind == Kind::KECCAK256 ? "keccak256" : "sha256", awst::WType::bytesType(), loc);
		call->stackArgs = std::move(args);
		// solc calls precompile 2 for sha256: the 32 bytes are then the return data.
		if (kind == Kind::SHA256 && ApplicationCall::returnDataRead(ctx.typeMapper))
			return ApplicationCall::setReturnData(ctx.typeMapper, std::move(call), loc, ctx.preEffects());
		return call;
	}
	case Kind::AddMod:
	case Kind::MulMod:
	{
		if (args.size() != 3) return nullptr;
		auto x = promoteToBiguint(std::move(args[0]), loc);
		auto y = promoteToBiguint(std::move(args[1]), loc);
		auto z = awst::makeEvalOnce(promoteToBiguint(std::move(args[2]), loc), loc);
		// Keep the zero check even if the arithmetic result is unused. The legacy pipeline checked the modulus
		// where it was evaluated, before the other two arguments (SolBuiltinCall::toAwst).
		if (ctx.viaIRSequencing())
			ctx.queuePreExpression(modulusIsNotZero(z, loc), loc);
		auto value = awst::makeBigUIntBinOp(std::move(x),
			kind == Kind::AddMod ? awst::BigUIntBinaryOperator::Add : awst::BigUIntBinaryOperator::Mult,
			std::move(y), loc);
		return awst::makeBigUIntBinOp(std::move(value), awst::BigUIntBinaryOperator::Mod, std::move(z), loc);
	}
	case Kind::GasLeft:
		EvmFeaturePolicy::report(EvmFeature::GasLeft, ctx.typeMapper.profile(), loc);
		return promoteToBiguint(awst::makeGlobal("OpcodeBudget", awst::WType::uint64Type(), loc), loc);
	case Kind::Selfdestruct:
	{
		// Post-Cancun selfdestruct sends the balance without deleting the app.
		if (!args.empty())
		{
			auto create = buildNativeSweep(ctx.typeMapper, ctx.preEffects(), std::move(args[0]), loc);
			ctx.queuePreExpression(awst::makeSubmitInnerTransaction({std::move(create)}, loc), loc);
		}
		// It halts like Yul stop(): the caller never continues.
		std::vector<std::shared_ptr<awst::Statement>> halt;
		ApplicationCall::returnRaw(ctx.typeMapper, awst::makeBytesConstant({}, loc), loc, halt);
		for (auto& statement: halt) ctx.queuePreEffect(std::move(statement));
		return awst::makeVoidConstant(loc);
	}
	case Kind::ECRecover:
		return buildEcrecover(ctx, args, loc);
	default:
		return nullptr;
	}
}

} // namespace

std::shared_ptr<awst::Expression> SolFunctionCall::lowerBuiltin()
{
	using Kind = solidity::frontend::FunctionType::Kind;
	auto const& function = dynamic_cast<solidity::frontend::FunctionType const&>(
		*m_call.expression().annotation().type);
	// No AVM counterpart: preserve the argument's effects, issue the central hard
	// error, and return a type-correct poison value that never reaches TEAL. AVM has
	// no blob transaction context, and a block seed is not a block or blob hash.
	if (function.kind() == Kind::BlockHash || function.kind() == Kind::BlobHash)
	{
		builder::EvmFeaturePolicy::report(function.kind() == Kind::BlockHash
			? builder::EvmFeature::BlockHash : builder::EvmFeature::BlobHash, m_ctx.typeMapper.profile(), m_loc);
		(void) m_ctx.buildExpr(*m_call.arguments()[0]);
		return awst::makeBytesConstant(std::vector<uint8_t>(32, 0), m_loc, awst::BytesEncoding::Base16,
			m_ctx.typeMapper.createType<awst::BytesWType>(32));
	}

	// ripemd160: no AVM opcode; lower to synthesized __builtin_ripemd160
	// (Ripemd160Builder). Compile-time fold for empty input, which also keeps
	// the helper out of the program. solc calls precompile 3, whose output, the
	// hash left-padded to a word, is then the return data.
	if (function.kind() == Kind::RIPEMD160)
	{
		bool const returnData = ApplicationCall::returnDataRead(m_ctx.typeMapper);
		auto const* literal = SolcFacts::expressionAs<solidity::frontend::Literal>(m_call.arguments()[0].get());
		if (literal && (literal->token() == solidity::frontend::Token::StringLiteral
				|| literal->token() == solidity::frontend::Token::HexStringLiteral)
			&& literal->value().empty())
		{
			std::vector<uint8_t> const hash{0x9c, 0x11, 0x85, 0xa5, 0xc5, 0xe9, 0xfc, 0x54, 0x61, 0x28,
				0x08, 0x97, 0x7e, 0xe8, 0xf5, 0x48, 0xb2, 0x25, 0x8d, 0x31};
			if (returnData)
			{
				std::vector<uint8_t> word(12, 0);
				word.insert(word.end(), hash.begin(), hash.end());
				ApplicationCall::setReturnData(m_ctx.typeMapper, awst::makeBytesConstant(word, m_loc), m_loc,
					m_ctx.preEffects());
			}
			return awst::makeBytesConstant(hash, m_loc, awst::BytesEncoding::Base16,
				m_ctx.typeMapper.createType<awst::BytesWType>(20));
		}
		m_ctx.typeMapper.artifacts().needsRipemd160 = true;
		auto arg = EvmSlotLowering::materializeRefValue(m_ctx, m_scope, m_ctx.buildExpr(*m_call.arguments()[0]),
			m_call.arguments()[0]->annotation().type, awst::WType::bytesType(), m_loc);
		auto call = awst::makeSubroutineCall(awst::SubroutineID{ripemd160SubroutineId()}, awst::WType::bytesType(), m_loc);
		if (arg)
			arg = awst::makeAsBytesIfNeeded(std::move(arg), m_loc);
		awst::pushCallArg(call->args, "data", std::move(arg));
		std::shared_ptr<awst::Expression> hash = std::move(call);
		if (returnData)
		{
			hash = awst::makePinned(m_ctx.preEffects(), "__ripemd160_", "SolBuiltinCall.ripemd160", std::move(hash),
				m_loc);
			ApplicationCall::setReturnData(m_ctx.typeMapper, awst::makeLeftPad(hash, 12, m_loc), m_loc,
				m_ctx.preEffects());
		}
		return awst::makeReinterpretCast(std::move(hash), m_ctx.typeMapper.createType<awst::BytesWType>(20), m_loc);
	}

	// erc7201: slot = keccak256(bytes32(uint(keccak256(bytes(id))) - 1)) & ~0xff.
	if (function.kind() == Kind::ERC7201)
	{
		auto id = EvmSlotLowering::materializeRefValue(m_ctx, m_scope, m_ctx.buildExpr(*m_call.arguments()[0]),
			m_call.arguments()[0]->annotation().type, awst::WType::stringType(), m_loc);
		if (id)
			id = awst::makeAsBytesIfNeeded(std::move(id), m_loc);
		auto minusOne = awst::makeBigUIntBinOp(awst::makeAsBiguint(awst::makeKeccak256(id, m_loc), m_loc),
			awst::BigUIntBinaryOperator::Sub, awst::makeOne(m_loc, awst::WType::biguintType()), m_loc);
		// 32-byte big-endian word: b| with bzero(32) left-pads the biguint bytes.
		auto word = awst::makeBytesBinOp(awst::makeBzero(32, m_loc), awst::BytesBinaryOperator::BitOr,
			awst::makeAsBytes(std::move(minusOne), m_loc), m_loc);
		auto top31 = awst::makeExtract3(awst::makeKeccak256(std::move(word), m_loc),
			awst::makeZero(m_loc), awst::makeIntegerConstant("31", m_loc), m_loc);
		return awst::makeAsBiguint(awst::makeConcat(std::move(top31), awst::makeBytesConstant({0}, m_loc), m_loc), m_loc);
	}

	// CallOperands owns legacy/via-IR argument sequencing. A storage argument
	// (`keccak256(b)`, `sha256(b)` with `bytes storage b` a slot handle) passes its value.
	auto const parameters = function.parameterTypes();
	// The legacy pipeline evaluates `addmod`/`mulmod`'s modulus first and checks it for zero there, before the
	// other two arguments run (ExpressionCompiler); via-IR checks after all three.
	bool const legacyModulus = !m_ctx.viaIRSequencing()
		&& (function.kind() == Kind::AddMod || function.kind() == Kind::MulMod);
	auto args = CallOperands::build(m_ctx, m_call, m_loc, [&](solidity::frontend::Expression const& source, size_t i) {
		auto value = m_ctx.buildExpr(source);
		if (legacyModulus && i == 2)
		{
			value = awst::makeEvalOnce(promoteToBiguint(std::move(value), m_loc), m_loc);
			m_ctx.queuePreExpression(modulusIsNotZero(value, m_loc), m_loc);
			return value;
		}
		if (i < parameters.size() && !parameters[i]->isValueType())
			value = EvmSlotLowering::materializeRefValue(m_ctx, m_scope, std::move(value), source.annotation().type,
				m_ctx.typeMapper.map(parameters[i]), m_loc);
		return value;
	});
	auto result = buildBuiltinCall(m_ctx, function.kind(), std::move(args), m_loc);
	if (result)
		return result;

	Logger::instance().error("unhandled builtin: " + m_call.expression().annotation().type->richIdentifier(), m_loc);
	return awst::makeVoidConstant(m_loc);
}

} // namespace puyasol::builder
