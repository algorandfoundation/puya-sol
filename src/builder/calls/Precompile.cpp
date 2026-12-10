/// @file Precompile.cpp
/// Precompile algorithms consume normalized bytes and return complete result bytes.

#include "builder/calls/Precompile.h"
#include "builder/abi/ByteSlice.h"
#include "builder/avm/BuildArtifacts.h"
#include "builder/avm/Ripemd160Builder.h"
#include "builder/types/TypeMapper.h"
#include "Logger.h"
#include "awst/NameGen.h"

namespace puyasol::builder
{
namespace
{

constexpr char SECP256K1_GROUP_ORDER[] =
	"115792089237316195423570985008687907852837564279074904382605163141518161494337";

std::shared_ptr<awst::Expression> ecRecoverInput(
	TypeMapper& types,
	std::shared_ptr<awst::Expression> _input, awst::SourceLocation const& _loc,
	std::vector<std::shared_ptr<awst::Statement>>& _out)
{
	auto input = awst::makeEvalOnce(readPaddedBytes(types, std::move(_input), awst::makeZero(_loc),
		awst::makeIntegerConstant("128", _loc), _loc), _loc);
	auto word = [&](uint64_t _offset) { return [=] { return awst::makeExtract(input, _offset, 32, _loc); }; };
	auto v = awst::makeAsBiguint(word(32)(), _loc);
	// Invalid v/r/s succeeds with empty return data, leaving output memory intact.
	return ecRecover(types, word(0)(), [&] { return v; },
		word(64), word(96), awst::makeBytesConstant({}, _loc), _loc, _out);
}

std::shared_ptr<awst::Expression> ecPairing(
	std::shared_ptr<awst::Expression> _input, awst::SourceLocation const& _loc,
	std::vector<std::shared_ptr<awst::Statement>>& _out)
{
	auto input = awst::makeEvalOnce(std::move(_input), _loc);
	auto length = awst::makeLen(input, _loc);
	_out.push_back(awst::makeAssertStatement(awst::makeNumericCompare(
		awst::makeUInt64BinOp(length, awst::UInt64BinaryOperator::Mod, awst::makeIntegerConstant("192", _loc), _loc),
		awst::NumericComparison::Eq, awst::makeZero(_loc), _loc), _loc,
		"pairing input must contain complete 192-byte pairs"));

	auto suffix = std::to_string(awst::NameGen::next("Precompile.pairing"));
	auto offset = awst::makeVarExpression(awst::generatedName("__pairing_offset_") + suffix, awst::WType::uint64Type(), _loc);
	auto g1 = awst::makeVarExpression(awst::generatedName("__pairing_g1_") + suffix, awst::WType::bytesType(), _loc);
	auto g2 = awst::makeVarExpression(awst::generatedName("__pairing_g2_") + suffix, awst::WType::bytesType(), _loc);
	_out.push_back(awst::makeAssignmentStatement(offset, awst::makeZero(_loc), _loc));
	for (auto const& points: {g1, g2})
		_out.push_back(awst::makeAssignmentStatement(points, awst::makeBytesConstant({}, _loc), _loc));
	auto slice = [&](uint64_t start, uint64_t size) {
		return awst::makeExtract3(input, awst::makeUInt64BinOp(offset, awst::UInt64BinaryOperator::Add,
			awst::makeIntegerConstant(start, _loc), _loc), awst::makeIntegerConstant(size, _loc), _loc);
	};
	auto body = awst::makeBlock(_loc, {awst::makeAssignmentStatement(g1, awst::makeConcat(g1, slice(0, 64), _loc), _loc)});
	// EVM imaginary/real coordinate order -> AVM real/imaginary order.
	auto pair = awst::makeConcat(awst::makeConcat(slice(96, 32), slice(64, 32), _loc),
		awst::makeConcat(slice(160, 32), slice(128, 32), _loc), _loc);
	body->body.push_back(awst::makeAssignmentStatement(g2, awst::makeConcat(g2, std::move(pair), _loc), _loc));
	body->body.push_back(awst::makeAssignmentStatement(offset, awst::makeUInt64BinOp(
		offset, awst::UInt64BinaryOperator::Add, awst::makeIntegerConstant("192", _loc), _loc), _loc));
	_out.push_back(awst::makeWhileLoop(awst::makeNumericCompare(
		offset, awst::NumericComparison::Lt, length, _loc), std::move(body), _loc));
	// G2 list first: ec_pairing_check charges per chunk of its second list, sized by the first group's
	// points, so BN254g2 costs 7,400 per two pairs (rounded up) against BN254g1's 14,800 per pair.
	auto check = awst::makeIntrinsicCall("ec_pairing_check", awst::WType::boolType(), _loc, {"BN254g2"}, {g2, g1});
	auto valid = awst::makeConditional(awst::makeNumericCompare(length, awst::NumericComparison::Eq,
		awst::makeZero(_loc), _loc), awst::makeTrue(_loc), std::move(check), awst::WType::boolType(), _loc);
	return awst::makeUInt64Word(awst::makeAsUInt64(std::move(valid), _loc), _loc);
}

std::shared_ptr<awst::Expression> modExp(
	TypeMapper& types,
	std::shared_ptr<awst::Expression> _input, awst::SourceLocation const& _loc,
	std::vector<std::shared_ptr<awst::Statement>>& _out)
{
	auto input = awst::makeEvalOnce(readPaddedBytes(types, std::move(_input), awst::makeZero(_loc),
		awst::makeIntegerConstant("192", _loc), _loc), _loc);
	auto word = [&](uint64_t offset) {
		return awst::makeAsBiguint(awst::makeExtract(input, offset, 32, _loc), _loc);
	};
	// The supported shape is still 32/32/32; never silently reinterpret a
	// different EIP-198 layout as three fixed-width operands.
	for (uint64_t offset: {0, 32, 64})
		_out.push_back(awst::makeAssertStatement(awst::makeNumericCompare(word(offset), awst::NumericComparison::Eq,
				awst::makeBiguintConstant("32", _loc), _loc), _loc, "modexp precompile only supports 32-byte operands"));
	auto suffix = std::to_string(awst::NameGen::next("Precompile.modexp"));
	auto var = [&](std::string name) {
		return awst::makeVarExpression(awst::generatedName("modexp_") + name + "_" + suffix, awst::WType::biguintType(), _loc);
	};
	auto result = var("result"), base = var("base"), mod = var("mod"), power = var("power");
	auto u64 = [&](std::string name) {
		return awst::makeVarExpression(awst::generatedName("modexp_") + name + "_" + suffix, awst::WType::uint64Type(), _loc);
	};
	auto exp = awst::makeVarExpression(awst::generatedName("modexp_exp_") + suffix, awst::WType::bytesType(), _loc);
	auto table = awst::makeVarExpression(awst::generatedName("modexp_table_") + suffix, awst::WType::bytesType(), _loc);
	auto k = u64("k"), position = u64("position"), digit = u64("digit");
	auto constant = [&](char const* value) { return awst::makeBiguintConstant(value, _loc); };
	auto index = [&](uint64_t value) { return awst::makeIntegerConstant(value, _loc); };
	auto op = [&](auto left, awst::BigUIntBinaryOperator kind, auto right) {
		return awst::makeBigUIntBinOp(std::move(left), kind, std::move(right), _loc);
	};
	auto u64op = [&](auto left, awst::UInt64BinaryOperator kind, auto right) {
		return awst::makeUInt64BinOp(std::move(left), kind, std::move(right), _loc);
	};
	auto assign = [&](auto& block, auto target, auto value) {
		block->body.push_back(awst::makeAssignmentStatement(target, std::move(value), _loc));
	};
	_out.push_back(awst::makeAssignmentStatement(mod, word(160), _loc));
	_out.push_back(awst::makeAssignmentStatement(result, constant("0"), _loc));
	auto nonZero = awst::makeBlock(_loc);
	assign(nonZero, result, op(constant("1"), awst::BigUIntBinaryOperator::Mod, mod));
	assign(nonZero, base, op(word(96), awst::BigUIntBinaryOperator::Mod, mod));
	// Left to right from the top set bit: `bitlen` counts the exponent's
	// significant bits.
	assign(nonZero, exp, awst::makeExtract(input, 128, 32, _loc));
	assign(nonZero, k, awst::makeIntrinsicCall("bitlen", awst::WType::uint64Type(), _loc, {exp}));
	// Up to 64 bits (zeta^n, w^i): square-and-multiply over each bit, read
	// with `getbit` (cost 1; bit 0 is the leftmost bit of the leftmost byte).
	auto small = awst::makeBlock(_loc), bits = awst::makeBlock(_loc), set = awst::makeBlock(_loc);
	assign(small, position, u64op(index(256), awst::UInt64BinaryOperator::Sub, k));
	assign(bits, result,
		op(op(result, awst::BigUIntBinaryOperator::Mult, result), awst::BigUIntBinaryOperator::Mod, mod));
	assign(set, result, op(op(result, awst::BigUIntBinaryOperator::Mult, base), awst::BigUIntBinaryOperator::Mod, mod));
	bits->body.push_back(awst::makeIfElse(awst::makeNumericCompare(
		awst::makeGetbit(exp, position, _loc), awst::NumericComparison::Ne, index(0), _loc), std::move(set), nullptr, _loc));
	assign(bits, position, u64op(position, awst::UInt64BinaryOperator::Add, index(1)));
	small->body.push_back(awst::makeWhileLoop(awst::makeNumericCompare(
		position, awst::NumericComparison::Lt, index(256), _loc), std::move(bits), _loc));
	// Wider (a field inversion, x^(r-2), is 254 bits): a fixed 4-bit window.
	// Per bit, square-and-multiply pays a multiply for half the bits and the
	// loop's bookkeeping every bit; per 4-bit digit this pays four squarings,
	// one multiply by base^digit from a 16-entry table (built once, 15
	// multiplies), and the bookkeeping once.
	auto wide = awst::makeBlock(_loc);
	assign(wide, power, result);
	assign(wide, table, awst::makeZeroExtendToN(awst::makeAsBytes(power, _loc), 32, _loc));
	assign(wide, digit, index(1));
	auto fill = awst::makeBlock(_loc);
	assign(fill, power, op(op(power, awst::BigUIntBinaryOperator::Mult, base), awst::BigUIntBinaryOperator::Mod, mod));
	assign(fill, table, awst::makeConcat(table, awst::makeZeroExtendToN(awst::makeAsBytes(power, _loc), 32, _loc), _loc));
	assign(fill, digit, u64op(digit, awst::UInt64BinaryOperator::Add, index(1)));
	wide->body.push_back(awst::makeWhileLoop(awst::makeNumericCompare(
		digit, awst::NumericComparison::Lt, index(16), _loc), std::move(fill), _loc));
	// One byte per iteration, its two 4-bit digits in turn (high, then low):
	// one `getbyte` and one loop step per two digits. The walk starts at the
	// byte holding the top set bit; when that bit is in the low half, the
	// high digit is 0 and costs four squarings of 1, once.
	assign(wide, position,
		u64op(u64op(index(256), awst::UInt64BinaryOperator::Sub, k), awst::UInt64BinaryOperator::FloorDiv, index(8)));
	auto body = awst::makeBlock(_loc);
	auto byte = awst::makeIntrinsicCall("getbyte", awst::WType::uint64Type(), _loc, {exp, position});
	auto current = u64("byte");
	assign(body, current, std::move(byte));
	for (int half = 0; half < 2; ++half)
	{
		for (int square = 0; square < 4; ++square)
			assign(body, result,
				op(op(result, awst::BigUIntBinaryOperator::Mult, result), awst::BigUIntBinaryOperator::Mod, mod));
		assign(body, digit, half == 0
			? u64op(current, awst::UInt64BinaryOperator::RShift, index(4))
			: u64op(current, awst::UInt64BinaryOperator::BitAnd, index(15)));
		auto hit = awst::makeBlock(_loc);
		auto entry = awst::makeExtract3(table,
			u64op(digit, awst::UInt64BinaryOperator::Mult, index(32)), index(32), _loc);
		assign(hit, result, op(
			op(result, awst::BigUIntBinaryOperator::Mult, awst::makeAsBiguint(std::move(entry), _loc)),
			awst::BigUIntBinaryOperator::Mod, mod));
		body->body.push_back(awst::makeIfElse(awst::makeNumericCompare(
			digit, awst::NumericComparison::Ne, index(0), _loc), std::move(hit), nullptr, _loc));
	}
	assign(body, position, u64op(position, awst::UInt64BinaryOperator::Add, index(1)));
	wide->body.push_back(awst::makeWhileLoop(awst::makeNumericCompare(
		position, awst::NumericComparison::Lt, index(32), _loc), std::move(body), _loc));
	nonZero->body.push_back(awst::makeIfElse(awst::makeNumericCompare(
		k, awst::NumericComparison::Lte, index(64), _loc), std::move(small), std::move(wide), _loc));
	_out.push_back(awst::makeIfElse(awst::makeNumericCompare(
		mod, awst::NumericComparison::Ne, constant("0"), _loc), std::move(nonZero), nullptr, _loc));
	// Every value here is below the 32-byte modulus.
	return awst::makeZeroExtendToN(awst::makeAsBytes(result, _loc), 32, _loc);
}

/// EIP-2537 BLS12-381 (0x0b-0x11) on the AVM's ec_* ops, which also take Fp2 as c0 || c1. EIP-2537 field
/// elements are 64 bytes with the top 16 zero; the AVM's are 48. Input the EVM rejects (length, padding, a
/// coordinate >= p, a point off the curve or, for MSM and pairing, outside the subgroup) fails the call
/// with empty data: each check runs before the AVM op that would abort on it.
class Bls12381
{
public:
	using Expr = std::shared_ptr<awst::Expression>;

	Bls12381(TypeMapper& _types, awst::SourceLocation const& _loc): m_types(_types), m_loc(_loc) {}

	/// `__bls_<address>(input) -> (ok, output)`, one outlined subroutine per precompile.
	Expr call(uint64_t _address, Expr _input)
	{
		auto id = helper("precompile:bls:" + std::to_string(_address), "__bls_" + std::to_string(_address),
			{{"input", awst::WType::bytesType(), m_loc}}, resultType(), [&](awst::Block& body) {
				operation(_address, body);
			});
		return awst::makeSubroutineCall(awst::SubroutineID{id}, resultType(), m_loc, {{std::nullopt, std::move(_input)}});
	}

	awst::WTuple const* resultType()
	{
		return m_types.createType<awst::WTuple>(std::vector<awst::WType const*>{awst::WType::boolType(), awst::WType::bytesType()});
	}

private:
	static constexpr char const* P =
		"4002409555221667393417789825735904156556882819939007885332058136124031650490837864442687629129015664037894272559787";

	Expr u64(uint64_t _value) { return awst::makeIntegerConstant(_value, m_loc); }
	Expr big(char const* _value) { return awst::makeBiguintConstant(_value, m_loc); }
	Expr var(std::string const& _name, awst::WType const* _type) { return awst::makeVarExpression(_name, _type, m_loc); }
	Expr bigOp(Expr _a, awst::BigUIntBinaryOperator _op, Expr _b) { return awst::makeBigUIntBinOp(std::move(_a), _op, std::move(_b), m_loc); }
	Expr eq(Expr _a, Expr _b) { return awst::makeNumericCompare(std::move(_a), awst::NumericComparison::Eq, std::move(_b), m_loc); }
	Expr element(Expr _bytes, uint64_t _offset) { return awst::makeAsBiguint(awst::makeExtract(std::move(_bytes), _offset, 48, m_loc), m_loc); }

	std::string helper(std::string const& _key, std::string _name, std::vector<awst::SubroutineArgument> _args,
		awst::WType const* _type, std::function<void(awst::Block&)> const& _fill)
	{
		return outlinedHelper(m_types.artifacts(), _key, [&] { return _name; }, std::move(_args), _type, true, m_loc, _fill);
	}
	Expr callHelper(std::string const& _id, awst::WType const* _type, std::vector<Expr> _args)
	{
		auto call = awst::makeSubroutineCall(awst::SubroutineID{_id}, _type, m_loc);
		for (auto& arg: _args) awst::pushCallArg(call->args, std::move(arg));
		return call;
	}
	void ifReturn(awst::Block& _body, Expr _condition, Expr _value)
	{
		_body.body.push_back(awst::makeIfElse(std::move(_condition),
			awst::makeBlock(m_loc, {awst::makeReturnStatement(std::move(_value), m_loc)}), nullptr, m_loc));
	}
	Expr pin(awst::Block& _body, Expr _value)
	{
		return awst::makePinned(_body.body, "__bls_", "Precompile.bls", std::move(_value), m_loc);
	}

	/// a * b mod p for a, b < p: Horner over b's three 128-bit limbs keeps every operand within 64 bytes.
	Expr mulmod(Expr _a, Expr _b)
	{
		auto id = helper("precompile:bls-mulmod", "__bls_mulmod",
			{{"a", awst::WType::biguintType(), m_loc}, {"b", awst::WType::biguintType(), m_loc}}, awst::WType::biguintType(),
			[&](awst::Block& body) {
				auto a = var("a", awst::WType::biguintType()), r = var("r", awst::WType::biguintType());
				auto limbs = var("limbs", awst::WType::bytesType()), i = var("i", awst::WType::uint64Type());
				body.body.push_back(awst::makeAssignmentStatement(limbs, awst::makeZeroExtendToN(
					awst::makeAsBytes(var("b", awst::WType::biguintType()), m_loc), 48, m_loc), m_loc));
				body.body.push_back(awst::makeAssignmentStatement(r, big("0"), m_loc));
				body.body.push_back(awst::makeAssignmentStatement(i, u64(0), m_loc));
				auto step = awst::makeBlock(m_loc, {awst::makeAssignmentStatement(r, bigOp(bigOp(
					bigOp(r, awst::BigUIntBinaryOperator::Mult, big("340282366920938463463374607431768211456")),
					awst::BigUIntBinaryOperator::Add,
					bigOp(a, awst::BigUIntBinaryOperator::Mult,
						awst::makeAsBiguint(awst::makeExtract3(limbs, i, u64(16), m_loc), m_loc))),
					awst::BigUIntBinaryOperator::Mod, big(P)), m_loc)});
				step->body.push_back(awst::makeAssignmentStatement(i, awst::makeUInt64BinOp(i, awst::UInt64BinaryOperator::Add, u64(16), m_loc), m_loc));
				body.body.push_back(awst::makeWhileLoop(awst::makeNumericCompare(i, awst::NumericComparison::Lt, u64(48), m_loc), std::move(step), m_loc));
				body.body.push_back(awst::makeReturnStatement(r, m_loc));
			});
		return callHelper(id, awst::WType::biguintType(), {std::move(_a), std::move(_b)});
	}

	/// Every 64-byte element 0-padded and below p.
	Expr fieldsOk(Expr _data)
	{
		auto id = helper("precompile:bls-fields-ok", "__bls_fields_ok", {{"data", awst::WType::bytesType(), m_loc}},
			awst::WType::boolType(), [&](awst::Block& body) {
				auto data = var("data", awst::WType::bytesType()), offset = var("offset", awst::WType::uint64Type());
				body.body.push_back(awst::makeAssignmentStatement(offset, u64(0), m_loc));
				auto step = awst::makeBlock(m_loc);
				ifReturn(*step, awst::makeBoolBinOp(awst::makeBytesComparison(awst::makeExtract3(data, offset, u64(16), m_loc),
					awst::EqualityComparison::Ne, awst::makeBzero(16, m_loc), m_loc), awst::BinaryBooleanOperator::Or,
					awst::makeNumericCompare(awst::makeAsBiguint(awst::makeExtract3(data, awst::makeUInt64BinOp(offset,
						awst::UInt64BinaryOperator::Add, u64(16), m_loc), u64(48), m_loc), m_loc), awst::NumericComparison::Gte, big(P), m_loc),
					m_loc), awst::makeFalse(m_loc));
				step->body.push_back(awst::makeAssignmentStatement(offset, awst::makeUInt64BinOp(offset, awst::UInt64BinaryOperator::Add, u64(64), m_loc), m_loc));
				body.body.push_back(awst::makeWhileLoop(awst::makeNumericCompare(offset, awst::NumericComparison::Lt,
					awst::makeLen(data, m_loc), m_loc), std::move(step), m_loc));
				body.body.push_back(awst::makeReturnStatement(awst::makeTrue(m_loc), m_loc));
			});
		return callHelper(id, awst::WType::boolType(), {std::move(_data)});
	}

	/// `__bls_fields(data, wide)`: 64-byte elements to 48 (wide = 1), or 48 to 64.
	Expr fields(Expr _data, bool _wide)
	{
		auto id = helper("precompile:bls-fields", "__bls_fields",
			{{"data", awst::WType::bytesType(), m_loc}, {"wide", awst::WType::boolType(), m_loc}},
			awst::WType::bytesType(), [&](awst::Block& body) {
				auto data = var("data", awst::WType::bytesType()), result = var("result", awst::WType::bytesType());
				auto offset = var("offset", awst::WType::uint64Type());
				body.body.push_back(awst::makeAssignmentStatement(result, awst::makeBytesConstant({}, m_loc), m_loc));
				body.body.push_back(awst::makeAssignmentStatement(offset, u64(0), m_loc));
				auto step = [&](uint64_t size) {
					return awst::makeUInt64BinOp(offset, awst::UInt64BinaryOperator::Add, u64(size), m_loc);
				};
				auto narrow = awst::makeBlock(m_loc, {awst::makeAssignmentStatement(result, awst::makeConcat(result,
					awst::makeExtract3(data, step(16), u64(48), m_loc), m_loc), m_loc)});
				narrow->body.push_back(awst::makeAssignmentStatement(offset, step(64), m_loc));
				auto widen = awst::makeBlock(m_loc, {awst::makeAssignmentStatement(result, awst::makeConcat(result,
					awst::makeLeftPad(awst::makeExtract3(data, offset, u64(48), m_loc), 16, m_loc), m_loc), m_loc)});
				widen->body.push_back(awst::makeAssignmentStatement(offset, step(48), m_loc));
				auto loop = awst::makeBlock(m_loc, {awst::makeIfElse(var("wide", awst::WType::boolType()),
					std::move(narrow), std::move(widen), m_loc)});
				body.body.push_back(awst::makeWhileLoop(awst::makeNumericCompare(offset, awst::NumericComparison::Lt,
					awst::makeLen(data, m_loc), m_loc), std::move(loop), m_loc));
				body.body.push_back(awst::makeReturnStatement(result, m_loc));
			});
		return callHelper(id, awst::WType::bytesType(), {std::move(_data), _wide ? awst::makeTrue(m_loc) : awst::makeFalse(m_loc)});
	}

	/// y^2 = x^3 + 4 (G1) or x^3 + 4(1 + i) (G2) over AVM-encoded coordinates below p; (0, 0) is infinity.
	Expr onCurve(Expr _point, bool _g2)
	{
		auto id = helper(_g2 ? "precompile:bls-g2-curve" : "precompile:bls-g1-curve", _g2 ? "__bls_g2_on_curve" : "__bls_g1_on_curve",
			{{"point", awst::WType::bytesType(), m_loc}}, awst::WType::boolType(), [&](awst::Block& body) {
				auto point = var("point", awst::WType::bytesType());
				ifReturn(body, awst::makeBytesComparison(point, awst::EqualityComparison::Eq,
					awst::makeBzero(_g2 ? 192 : 96, m_loc), m_loc), awst::makeTrue(m_loc));
				auto mod = [&](Expr value) {
					return bigOp(std::move(value), awst::BigUIntBinaryOperator::Mod, big(P));
				};
				auto plus4 = [&](Expr value) {
					return mod(bigOp(std::move(value), awst::BigUIntBinaryOperator::Add, big("4")));
				};
				if (!_g2)
				{
					auto x = pin(body, element(point, 0)), y = pin(body, element(point, 48));
					body.body.push_back(awst::makeReturnStatement(eq(mulmod(y, y), plus4(mulmod(mulmod(x, x), x))), m_loc));
					return;
				}
				// (a0 + a1 i)(b0 + b1 i) = (a0 b0 - a1 b1) + (a0 b1 + a1 b0) i
				auto mul = [&](std::pair<Expr, Expr> const& a, std::pair<Expr, Expr> const& b) {
					auto real = pin(body, mod(bigOp(
						bigOp(mulmod(a.first, b.first), awst::BigUIntBinaryOperator::Add, big(P)),
						awst::BigUIntBinaryOperator::Sub, mulmod(a.second, b.second))));
					auto imaginary = pin(body, mod(bigOp(mulmod(a.first, b.second), awst::BigUIntBinaryOperator::Add,
						mulmod(a.second, b.first))));
					return std::pair{real, imaginary};
				};
				std::pair x{pin(body, element(point, 0)), pin(body, element(point, 48))};
				std::pair y{pin(body, element(point, 96)), pin(body, element(point, 144))};
				auto y2 = mul(y, y), x3 = mul(mul(x, x), x);
				body.body.push_back(awst::makeReturnStatement(awst::makeBoolBinOp(eq(y2.first, plus4(x3.first)),
					awst::BinaryBooleanOperator::And, eq(y2.second, plus4(x3.second)), m_loc), m_loc));
			});
		return callHelper(id, awst::WType::boolType(), {std::move(_point)});
	}

	/// A 64-byte-element EIP-2537 point at `_offset` of the input, AVM-encoded; returns (false, "") unless it
	/// is on the curve (and, `_subgroup`, in the subgroup).
	Expr point(awst::Block& _body, Expr _input, Expr _offset, bool _g2, bool _subgroup)
	{
		auto wire = pin(_body, awst::makeExtract3(std::move(_input), std::move(_offset), u64(_g2 ? 256 : 128), m_loc));
		ifReturn(_body, awst::makeNot(fieldsOk(wire), m_loc), failure());
		auto avm = pin(_body, fields(wire, true));
		auto valid = onCurve(avm, _g2);
		if (_subgroup)
			valid = awst::makeBoolBinOp(std::move(valid), awst::BinaryBooleanOperator::And, awst::makeIntrinsicCall(
				"ec_subgroup_check", awst::WType::boolType(), m_loc, {_g2 ? "BLS12_381g2" : "BLS12_381g1"}, {avm}), m_loc);
		ifReturn(_body, awst::makeNot(std::move(valid), m_loc), failure());
		return avm;
	}

	Expr failure() { return awst::makeTupleExpression(resultType(), m_loc, {awst::makeFalse(m_loc), awst::makeBytesConstant({}, m_loc)}); }
	Expr success(Expr _output) { return awst::makeTupleExpression(resultType(), m_loc, {awst::makeTrue(m_loc), std::move(_output)}); }

	void operation(uint64_t _address, awst::Block& _body)
	{
		bool const g2 = _address == 0x0d || _address == 0x0e || _address == 0x11;
		std::string const group = g2 ? "BLS12_381g2" : "BLS12_381g1";
		uint64_t const size = g2 ? 256 : 128;
		auto input = var("input", awst::WType::bytesType());
		auto length = awst::makeLen(input, m_loc);
		auto op = [&](char const* name, std::initializer_list<Expr> args) {
			return awst::makeIntrinsicCall(name, awst::WType::bytesType(), m_loc, {group}, args);
		};
		if (_address == 0x0b || _address == 0x0d)
		{
			ifReturn(_body, awst::makeNumericCompare(length, awst::NumericComparison::Ne, u64(2 * size), m_loc), failure());
			auto a = point(_body, input, u64(0), g2, false), b = point(_body, input, u64(size), g2, false);
			_body.body.push_back(awst::makeReturnStatement(success(fields(op("ec_add", {a, b}), false)), m_loc));
			return;
		}
		if (_address == 0x10 || _address == 0x11)
		{
			ifReturn(_body, awst::makeBoolBinOp(awst::makeNumericCompare(length, awst::NumericComparison::Ne, u64(size / 2), m_loc),
				awst::BinaryBooleanOperator::Or, awst::makeNot(fieldsOk(input), m_loc), m_loc), failure());
			_body.body.push_back(awst::makeReturnStatement(success(fields(op("ec_map_to", {fields(input, true)}), false)), m_loc));
			return;
		}
		// MSM: (point, 32-byte scalar) items; pairing: (G1, G2) items. At least one.
		bool const pairing = _address == 0x0f;
		uint64_t const item = pairing ? 384 : size + 32;
		ifReturn(_body, awst::makeBoolBinOp(awst::makeNumericCompare(length, awst::NumericComparison::Eq, u64(0), m_loc),
			awst::BinaryBooleanOperator::Or, awst::makeNumericCompare(
				awst::makeUInt64BinOp(length, awst::UInt64BinaryOperator::Mod, u64(item), m_loc),
				awst::NumericComparison::Ne, u64(0), m_loc), m_loc), failure());
		auto offset = var("offset", awst::WType::uint64Type());
		auto first = var("points", awst::WType::bytesType()), second = var("others", awst::WType::bytesType());
		_body.body.push_back(awst::makeAssignmentStatement(offset, u64(0), m_loc));
		for (auto const& list: {first, second})
			_body.body.push_back(awst::makeAssignmentStatement(list, awst::makeBytesConstant({}, m_loc), m_loc));
		auto at = [&](uint64_t start) {
			return awst::makeUInt64BinOp(offset, awst::UInt64BinaryOperator::Add, u64(start), m_loc);
		};
		// ec_pairing_check fails on a point outside the subgroup: check each first. The pairing passes the
		// G2 list first: BLS12_381g2 costs 10,000 per two pairs (rounded up), BLS12_381g1 20,000 per pair.
		auto step = awst::makeBlock(m_loc);
		auto head = point(*step, input, offset, g2, true);
		step->body.push_back(awst::makeAssignmentStatement(first, awst::makeConcat(first, head, m_loc), m_loc));
		auto tail = pairing ? point(*step, input, at(128), true, true) : Expr(awst::makeExtract3(input, at(size), u64(32), m_loc));
		step->body.push_back(awst::makeAssignmentStatement(second, awst::makeConcat(second, tail, m_loc), m_loc));
		step->body.push_back(awst::makeAssignmentStatement(offset, at(item), m_loc));
		_body.body.push_back(awst::makeWhileLoop(awst::makeNumericCompare(offset, awst::NumericComparison::Lt, length, m_loc),
			std::move(step), m_loc));
		auto output = pairing
			? Expr(awst::makeUInt64Word(awst::makeAsUInt64(awst::makeIntrinsicCall("ec_pairing_check",
				awst::WType::boolType(), m_loc, {"BLS12_381g2"}, {second, first}), m_loc), m_loc))
			: fields(op("ec_multi_scalar_mul", {first, second}), false);
		_body.body.push_back(awst::makeReturnStatement(success(std::move(output)), m_loc));
	}

	TypeMapper& m_types;
	awst::SourceLocation m_loc;
};

/// P256VERIFY (0x100, EIP-7951): a 32-byte 1 for a valid (hash, r, s, x, y), else empty. ecdsa_verify
/// returns 0 for r/s out of range and a key off the curve.
std::shared_ptr<awst::Expression> p256Verify(std::shared_ptr<awst::Expression> _input, awst::SourceLocation const& _loc,
	std::vector<std::shared_ptr<awst::Statement>>& _out)
{
	auto result = awst::Local::fresh("__p256_result_", "Precompile.p256", awst::WType::bytesType()).at(_loc);
	_out.push_back(awst::makeAssignmentStatement(result, awst::makeBytesConstant({}, _loc), _loc));
	std::vector<std::shared_ptr<awst::Expression>> words;
	for (uint64_t offset = 0; offset < 160; offset += 32)
		words.push_back(awst::makeExtract(_input, offset, 32, _loc));
	auto valid = awst::makeBlock(_loc, {awst::makeAssignmentStatement(result, awst::makeUInt64Word(
		awst::makeIntegerConstant(uint64_t{1}, _loc), _loc), _loc)});
	auto verified = awst::makeIntrinsicCall("ecdsa_verify", awst::WType::boolType(), _loc, {"Secp256r1"});
	verified->stackArgs = std::move(words);
	auto verify = awst::makeBlock(_loc, {awst::makeIfElse(std::move(verified), std::move(valid), nullptr, _loc)});
	_out.push_back(awst::makeIfElse(awst::makeNumericCompare(awst::makeLen(_input, _loc), awst::NumericComparison::Eq,
		awst::makeIntegerConstant(uint64_t{160}, _loc), _loc), std::move(verify), nullptr, _loc));
	return result;
}

/// ecrecover guard: r/s must be in [1, N-1] before ecdsa_pk_recover, which would otherwise
/// panic instead of returning empty/zero output. Each reader is read twice; callers own pinning.
std::shared_ptr<awst::Expression> secp256k1RangeCondition(
	std::function<std::shared_ptr<awst::Expression>()> const& readR,
	std::function<std::shared_ptr<awst::Expression>()> const& readS,
	awst::SourceLocation const& loc)
{
	// operand != 0 && operand < N
	auto inRange = [&](auto const& read) {
		auto nonZero = awst::makeNumericCompare(awst::makeAsBiguint(read(), loc), awst::NumericComparison::Ne,
			awst::makeBiguintConstant("0", loc), loc);
		auto belowN = awst::makeNumericCompare(awst::makeAsBiguint(read(), loc), awst::NumericComparison::Lt,
			awst::makeBiguintConstant(SECP256K1_GROUP_ORDER, loc), loc);
		return awst::makeBoolBinOp(std::move(nonZero), awst::BinaryBooleanOperator::And, std::move(belowN), loc);
	};
	return awst::makeBoolBinOp(inRange(readR), awst::BinaryBooleanOperator::And, inRange(readS), loc);
}

} // namespace

std::shared_ptr<awst::Expression> ecRecover(
	TypeMapper& types, std::shared_ptr<awst::Expression> _hash,
	std::function<std::shared_ptr<awst::Expression>()> const& _readV,
	std::function<std::shared_ptr<awst::Expression>()> const& _readR,
	std::function<std::shared_ptr<awst::Expression>()> const& _readS,
	std::shared_ptr<awst::Expression> _invalid, awst::SourceLocation const& _loc,
	std::vector<std::shared_ptr<awst::Statement>>& _out)
{
	bool const narrow = _readV()->wtype == awst::WType::uint64Type();
	auto constant = [&](char const* _value) -> std::shared_ptr<awst::Expression> {
		if (narrow) return awst::makeIntegerConstant(_value, _loc);
		return awst::makeBiguintConstant(_value, _loc);
	};
	auto valid = awst::makeBoolBinOp(
		awst::makeBoolBinOp(
			awst::makeNumericCompare(_readV(), awst::NumericComparison::Eq, constant("27"), _loc),
			awst::BinaryBooleanOperator::Or,
			awst::makeNumericCompare(_readV(), awst::NumericComparison::Eq, constant("28"), _loc), _loc),
		awst::BinaryBooleanOperator::And, secp256k1RangeCondition(_readR, _readS, _loc), _loc);
	std::shared_ptr<awst::Expression> recoveryId = narrow
		? std::shared_ptr<awst::Expression>(
			awst::makeUInt64BinOp(_readV(), awst::UInt64BinaryOperator::Sub, constant("27"), _loc))
		: awst::makeBiguintToUInt64(awst::makeBigUIntBinOp(_readV(), awst::BigUIntBinaryOperator::Sub,
			constant("27"), _loc), _loc);

	auto suffix = std::to_string(awst::NameGen::next("Precompile.ecrecover"));
	auto result = awst::makeVarExpression(awst::generatedName("__ecrecover_") + suffix, awst::WType::bytesType(), _loc);
	_out.push_back(awst::makeAssignmentStatement(result, std::move(_invalid), _loc));
	auto block = awst::makeBlock(_loc);
	auto tupleType = types.createType<awst::WTuple>(
		std::vector<awst::WType const*>{awst::WType::bytesType(), awst::WType::bytesType()});
	auto recovered = awst::makeVarExpression(awst::generatedName("__ecrecover_key_") + suffix, tupleType, _loc);
	auto call = awst::makeIntrinsicCall("ecdsa_pk_recover", tupleType, _loc, {"Secp256k1"},
		{std::move(_hash), std::move(recoveryId), _readR(), _readS()});
	block->body.push_back(awst::makeAssignmentStatement(recovered, std::move(call), _loc));
	auto hash = awst::makeKeccak256(awst::makeConcat(
		awst::makeTupleItem(recovered, 0, awst::WType::bytesType(), _loc),
		awst::makeTupleItem(recovered, 1, awst::WType::bytesType(), _loc), _loc), _loc);
	block->body.push_back(awst::makeAssignmentStatement(result,
		awst::makeLeftPad(awst::makeExtract(std::move(hash), 12, 20, _loc), 12, _loc), _loc));
	_out.push_back(awst::makeIfElse(std::move(valid), std::move(block), nullptr, _loc));
	return result;
}

namespace
{
std::shared_ptr<awst::Expression> precompileOutput(
	TypeMapper& types, uint64_t address, std::shared_ptr<awst::Expression> input,
	awst::SourceLocation const& loc, std::vector<std::shared_ptr<awst::Statement>>& out)
{
	input = awst::makeEvalOnce(std::move(input), loc);
	switch (address)
	{
	case 1: return ecRecoverInput(types, std::move(input), loc, out);
	case 2: return awst::makeIntrinsicCall("sha256", awst::WType::bytesType(), loc, {}, {input});
	case 3:
	{
		types.artifacts().needsRipemd160 = true;
		auto call = awst::makeSubroutineCall(awst::SubroutineID{ripemd160SubroutineId()},
			awst::WType::bytesType(), loc);
		awst::pushCallArg(call->args, "data", std::move(input));
		return awst::makeLeftPad(std::move(call), 12, loc);
	}
	case 4: return input;
	case 5: return modExp(types, std::move(input), loc, out);
	case 6:
	case 7:
	{
		auto bytes = awst::makeEvalOnce(readPaddedBytes(types, std::move(input), awst::makeZero(loc),
			awst::makeIntegerConstant(address == 6 ? "128" : "96", loc), loc), loc);
		return awst::makeIntrinsicCall(address == 6 ? "ec_add" : "ec_scalar_mul", awst::WType::bytesType(), loc,
			{"BN254g1"}, {awst::makeExtract(bytes, 0, 64, loc), awst::makeExtract(bytes, 64, address == 6 ? 64 : 32, loc)});
	}
	case 8: return ecPairing(std::move(input), loc, out);
	case 0x100: return p256Verify(std::move(input), loc, out);
	default:
		Logger::instance().error("EVM precompile " + std::to_string(address)
			+ " has no supported AVM implementation", loc);
		return nullptr;
	}
}

} // namespace

PrecompileResult evaluatePrecompile(
	TypeMapper& types, uint64_t address, std::shared_ptr<awst::Expression> input,
	awst::SourceLocation const& loc, std::vector<std::shared_ptr<awst::Statement>>& out)
{
	// A string literal argument (`address(1).staticcall("")`) arrives typed as a string.
	input = awst::makeAsBytesIfNeeded(std::move(input), loc);
	if (address >= 0x0b && address <= 0x11)
	{
		Bls12381 bls(types, loc);
		auto result = awst::makePinned(out, "__bls_result_", "Precompile.bls", bls.call(address, std::move(input)), loc);
		return {awst::makeTupleItem(result, 1, awst::WType::bytesType(), loc),
			awst::makeTupleItem(result, 0, awst::WType::boolType(), loc)};
	}
	return {precompileOutput(types, address, std::move(input), loc, out), nullptr};
}

} // namespace puyasol::builder
