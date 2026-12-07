#include "builder/avm/BigUIntMathHelpers.h"
#include "builder/types/TypeMapper.h"
#include "builder/avm/BuildArtifacts.h"
#include "awst/NameGen.h"
#include "builder/types/TypeCoercion.h"

#include <libsolutil/Numeric.h>

#include <sstream>
#include <string>

namespace puyasol::builder
{

std::shared_ptr<awst::Expression> lowWord(char const* _op, std::shared_ptr<awst::Expression> _lhs,
	std::shared_ptr<awst::Expression> _rhs, awst::SourceLocation const& _loc)
{
	static awst::WTuple wide({awst::WType::uint64Type(), awst::WType::uint64Type()});
	return awst::makeTupleItem(awst::makeIntrinsicCall(_op, &wide, _loc, {}, {std::move(_lhs), std::move(_rhs)}),
		1, awst::WType::uint64Type(), _loc);
}

std::shared_ptr<awst::Expression> wrapMod256(
	std::shared_ptr<awst::Expression> _expr,
	awst::SourceLocation const& _loc)
{
	// A value of at most 32 bytes is already below 2^256.
	if (auto const width = awst::maxValueBytes(*_expr); width && *width <= 32) return _expr;
	return awst::makeBigUIntBinOp(std::move(_expr), awst::BigUIntBinaryOperator::Mod, makePow256(_loc), _loc);
}

std::shared_ptr<awst::Expression> buildPowerOfTwoWord(
	std::shared_ptr<awst::Expression> _exponent, awst::SourceLocation const& _loc)
{
	auto bitIdx = awst::makeUInt64BinOp(awst::makeIntegerConstant("255", _loc), awst::UInt64BinaryOperator::Sub,
		std::move(_exponent), _loc);
	return awst::makeAsBiguint(
		awst::makeSetbit(awst::makeBzero(32, _loc), std::move(bitIdx), awst::makeOne(_loc), _loc), _loc);
}

std::shared_ptr<awst::Expression> promoteToBiguint(
	std::shared_ptr<awst::Expression> _expr,
	awst::SourceLocation const& _loc)
{
	if (_expr->wtype == awst::WType::biguintType())
		return _expr;

	// Integer constants: biguint constant directly (avoids itob(0) = 8 zero bytes).
	if (auto const* intConst = dynamic_cast<awst::IntegerConstant const*>(_expr.get()))
		return awst::makeIntegerConstant(intConst->value, _loc, awst::WType::biguintType());

	// account/bytes: reinterpret directly (itob takes only a uint64).
	if (_expr->wtype == awst::WType::accountType()
		|| (_expr->wtype && _expr->wtype->kind() == awst::WTypeKind::Bytes))
	{
		auto bytesExpr = _expr->wtype == awst::WType::accountType()
			? awst::makeAsBytes(std::move(_expr), _loc)
			: std::move(_expr);
		return awst::makeAsBiguint(std::move(bytesExpr), _loc);
	}

	return awst::makeUInt64ToBiguint(std::move(_expr), _loc);
}

std::shared_ptr<awst::Expression> shiftAmountToUint64(
	std::shared_ptr<awst::Expression> _amount,
	awst::SourceLocation const& _loc)
{
	auto* u64 = awst::WType::uint64Type();
	if (_amount->wtype != awst::WType::biguintType())
		return TypeCoercion::coerceScalar(std::move(_amount), u64, _loc);
	if (auto const* constant = dynamic_cast<awst::IntegerConstant const*>(_amount.get()))
		return awst::makeIntegerConstant(
			std::min(solidity::bigint(constant->value), solidity::bigint(256)).str(), _loc, u64);

	// Materialize once — the amount feeds both the <256 guard and the low-64
	// extract, so a side-effecting amount (`x >> f()`) still runs f() once.
	// makeEvalOnce is OperandPlan's materialize-once primitive: it single-
	// evaluates a non-trivial expression but returns a leaf (var/constant/
	// already-SE) as-is, skipping a pointless SE on a constant amount.
	auto amt = awst::makeEvalOnce(std::move(_amount), _loc);
	auto lt256 = awst::makeNumericCompare(amt, awst::NumericComparison::Lt,
		awst::makeIntegerConstant("256", _loc, awst::WType::biguintType()), _loc);
	// amount < 256 → the low-64 extract is the exact value; else clamp to 256,
	// which the downstream shift builders saturate on (0 / sign-fill).
	auto low64 = TypeCoercion::coerceScalar(amt, u64, _loc);
	return awst::makeConditional(std::move(lt256), std::move(low64),
		awst::makeIntegerConstant("256", _loc, u64), u64, _loc);
}

namespace
{
std::shared_ptr<awst::Expression> shiftBody(
	std::shared_ptr<awst::Expression> _value,
	std::shared_ptr<awst::Expression> _shiftAmt,
	bool _isLeftShift,
	awst::SourceLocation const& _loc)
{
	auto* biguint = awst::WType::biguintType();

	// EVM shl/shr saturate to 0 for shift >= 256 (EIP-145); Solidity's `<<`/`>>`
	// inherit it (shifts truncate, never overflow-check). The setbit-based 2^shift
	// indexes bit 255-shift, which underflows for shift >= 256 and panics on the AVM,
	// so clamp the index with `mod 256` AND select 0 for shift >= 256. Yul shl/shr
	// use this same helper; the signed-SAR guard below mirrors it.
	//
	// The VALUE is pinned to a temp EAGERLY (comma-expr, like the SAR helper): the
	// saturation conditional evaluates branches LAZILY, but Solidity requires the
	// shifted operand to evaluate even when the shift saturates — `(d/d) << 256`
	// with d=0 must REVERT, not fold to 0 (fuzzer find: evm=REVERT avm=0).
	auto const v = awst::Local::fresh("__shift_v_", "BigUIntMath.shift", biguint);
	auto vRead = [&]() { return v.at(_loc); };
	auto bindV = awst::makeAssignmentExpression(v.at(_loc), std::move(_value), _loc, biguint);

	// Materialize once — shift feeds both the index and the <256 guard (so
	// `x << f()` runs f() once); the guard evaluates unconditionally, so the
	// amount is effectively eager too. makeEvalOnce = OperandPlan primitive.
	auto shift = awst::makeEvalOnce(std::move(_shiftAmt), _loc);

	// 2^(shift mod 256)
	auto castPow = buildPowerOfTwoWord(awst::makeUInt64BinOp(
		shift, awst::UInt64BinaryOperator::Mod, awst::makeIntegerConstant("256", _loc), _loc), _loc);

	std::shared_ptr<awst::Expression> result = awst::makeBigUIntBinOp(vRead(),
		_isLeftShift ? awst::BigUIntBinaryOperator::Mult : awst::BigUIntBinaryOperator::FloorDiv,
		std::move(castPow), _loc);

	// Left shift must wrap mod 2^256 (EVM semantics).
	if (_isLeftShift)
		result = wrapMod256(std::move(result), _loc);

	// shift >= 256 → 0.
	auto lt256 = awst::makeNumericCompare(shift, awst::NumericComparison::Lt,
		awst::makeIntegerConstant("256", _loc, awst::WType::uint64Type()), _loc);
	auto cond = awst::makeConditional(std::move(lt256), std::move(result),
		awst::makeIntegerConstant("0", _loc, biguint), biguint, _loc);

	return awst::makeCommaExpression(biguint, _loc, {std::move(bindV), std::move(cond)});
}

std::shared_ptr<awst::Expression> arithmeticShiftRightBody(
	std::shared_ptr<awst::Expression> _value,
	std::shared_ptr<awst::Expression> _shiftAmt,
	awst::SourceLocation const& _loc)
{
	auto* biguint = awst::WType::biguintType();
	auto* u64 = awst::WType::uint64Type();
	int id = awst::NameGen::next("BigUIntMath.asr");
	std::string vName = awst::generatedName("__asr_v_") + std::to_string(id);
	std::string nrName = awst::generatedName("__asr_nr_") + std::to_string(id);
	std::string nName = awst::generatedName("__asr_n_") + std::to_string(id);
	std::string sName = awst::generatedName("__asr_s_") + std::to_string(id);
	auto vRead = [&]() { return awst::makeVarExpression(vName, biguint, _loc); };
	auto nrRead = [&]() { return awst::makeVarExpression(nrName, u64, _loc); };
	auto nRead = [&]() { return awst::makeVarExpression(nName, u64, _loc); };
	auto sRead = [&]() { return awst::makeVarExpression(sName, biguint, _loc); };

	// 2^n, for n in [0,255].
	auto pow2n = [&]() { return buildPowerOfTwoWord(nRead(), _loc); };

	// Pin both operands (each referenced 2-3x) so side effects run once.
	auto bindV = awst::makeAssignmentExpression(
		awst::makeVarExpression(vName, biguint, _loc), std::move(_value), _loc, biguint);
	auto bindNraw = awst::makeAssignmentExpression(
		awst::makeVarExpression(nrName, u64, _loc), std::move(_shiftAmt), _loc, u64);

	// Clamp shift to 255: setbit trick invalid above 255, and >=255 saturates.
	auto nLt256 = awst::makeNumericCompare(
		nrRead(), awst::NumericComparison::Lt, awst::makeIntegerConstant("256", _loc), _loc);
	auto clampedN = awst::makeConditional(
		std::move(nLt256), nrRead(), awst::makeIntegerConstant("255", _loc), u64, _loc);
	auto bindN = awst::makeAssignmentExpression(
		awst::makeVarExpression(nName, u64, _loc), std::move(clampedN), _loc, u64);

	// Logical shift (unsigned floordiv).
	auto shifted = awst::makeBigUIntBinOp(vRead(), awst::BigUIntBinaryOperator::FloorDiv, pow2n(), _loc);
	auto bindS = awst::makeAssignmentExpression(
		awst::makeVarExpression(sName, biguint, _loc), std::move(shifted), _loc, biguint);

	// fill = top-n sign bits.
	auto fill = awst::makeBigUIntBinOp(
		makePow256(_loc), awst::BigUIntBinaryOperator::Sub,
		awst::makeBigUIntBinOp(makePow256(_loc), awst::BigUIntBinaryOperator::FloorDiv, pow2n(), _loc), _loc);

	// negative iff v >= 2^255.
	auto neg = IntCoercion::isNegativeSigned(vRead(), 256, _loc);

	// result = neg ? (sTmp | fill) : sTmp
	auto orFill = awst::makeBigUIntBinOp(sRead(), awst::BigUIntBinaryOperator::BitOr, std::move(fill), _loc);
	auto result = awst::makeConditional(std::move(neg), std::move(orFill), sRead(), biguint, _loc);

	return awst::makeCommaExpression(biguint, _loc,
		{std::move(bindV), std::move(bindNraw), std::move(bindN), std::move(bindS), std::move(result)});
}

std::shared_ptr<awst::Expression> expBody(
	std::vector<std::shared_ptr<awst::Statement>>& _sink,
	bool _isUnchecked,
	std::shared_ptr<awst::Expression> _base,
	std::shared_ptr<awst::Expression> _exp,
	awst::SourceLocation const& _loc)
{
	int id = awst::NameGen::next("BigUIntMathHelpers.expCounter");
	std::string resultVar = awst::generatedName("__biguint_exp_result_") + std::to_string(id);
	std::string baseVar = awst::generatedName("__biguint_exp_base_") + std::to_string(id);
	std::string expVar = awst::generatedName("__biguint_exp_exp_") + std::to_string(id);

	auto makeVar = [&](std::string const& name) {
		return awst::makeVarExpression(name, awst::WType::biguintType(), _loc);
	};
	auto makeConst = [&](std::string const& value) {
		return awst::makeIntegerConstant(value, _loc, awst::WType::biguintType());
	};
	auto makeAssign = [&](std::string const& target, std::shared_ptr<awst::Expression> value) {
		return awst::makeAssignmentStatement(makeVar(target), std::move(value), _loc);
	};
	auto makeBinOp = [&](std::shared_ptr<awst::Expression> l, awst::BigUIntBinaryOperator op,
		std::shared_ptr<awst::Expression> r) {
		return awst::makeBigUIntBinOp(std::move(l), op, std::move(r), _loc);
	};

	auto* biguint = awst::WType::biguintType();
	auto isOdd = [&]() {
		auto expAnd1 = makeBinOp(makeVar(expVar), awst::BigUIntBinaryOperator::BitAnd, makeConst("1"));
		return awst::makeNumericCompare(std::move(expAnd1), awst::NumericComparison::Ne, makeConst("0"), _loc);
	};
	auto halve = [&]() {
		return makeAssign(expVar, makeBinOp(makeVar(expVar), awst::BigUIntBinaryOperator::FloorDiv, makeConst("2")));
	};
	// Unchecked: wrap products mod 2^256 (huge exponents e.g. 2**1113 overflow biguint).
	auto wrap = [&](std::shared_ptr<awst::Expression> v) { return _isUnchecked ? wrapMod256(std::move(v), _loc) : v; };

	// Square and multiply, from the low bit of the exponent up. The low bit is taken before the loop and each
	// later round squares the base first, so the square after the last bit, which nothing reads, is not computed
	// and the first product is the base itself. A base of 0 or 1 gives the same power for every exponent above
	// 0, so its exponent counts as 1 and the loop does not run.
	_sink.push_back(makeAssign(baseVar, std::move(_base)));
	_sink.push_back(makeAssign(expVar, std::move(_exp)));
	// x**0 is 1: the body returns at once.
	_sink.push_back(awst::makeIfElse(
		awst::makeNumericCompare(makeVar(expVar), awst::NumericComparison::Eq, makeConst("0"), _loc),
		awst::makeBlock(_loc, {awst::makeReturnStatement(makeConst("1"), _loc)}), nullptr, _loc));
	// The exponent is above 0 from here.
	_sink.push_back(makeAssign(expVar, awst::makeConditional(
		awst::makeNumericCompare(makeVar(baseVar), awst::NumericComparison::Lte, makeConst("1"), _loc),
		makeConst("1"), makeVar(expVar), biguint, _loc)));
	_sink.push_back(makeAssign(resultVar, awst::makeConditional(isOdd(), makeVar(baseVar), makeConst("1"), biguint, _loc)));
	_sink.push_back(halve());

	// while exp > 0: base = base * base; if exp & 1 != 0: result = result * base; exp = exp / 2
	auto body = awst::makeBlock(_loc);
	body->body.push_back(makeAssign(baseVar,
		wrap(makeBinOp(makeVar(baseVar), awst::BigUIntBinaryOperator::Mult, makeVar(baseVar)))));
	body->body.push_back(awst::makeIfElse(isOdd(), awst::makeBlock(_loc, {makeAssign(resultVar,
		wrap(makeBinOp(makeVar(resultVar), awst::BigUIntBinaryOperator::Mult, makeVar(baseVar))))}), nullptr, _loc));
	body->body.push_back(halve());
	_sink.push_back(awst::makeWhileLoop(
		awst::makeNumericCompare(makeVar(expVar), awst::NumericComparison::Gt, makeConst("0"), _loc), std::move(body), _loc));

	return makeVar(resultVar);
}

} // namespace

std::shared_ptr<awst::Expression> buildWrappingSubtract(
	ContractContext& m_ctx,
	bool _isUnchecked,
	std::shared_ptr<awst::Expression> _left,
	std::shared_ptr<awst::Expression> _right,
	awst::SourceLocation const& _loc)
{
	// Both operands referenced twice (assert + diff); wrap to avoid double-eval
	// on compound path (`x -= f()` bypasses SolBinaryOperation's eval-once).
	_left = awst::makeEvalOnce(std::move(_left), _loc);
	_right = awst::makeEvalOnce(std::move(_right), _loc);

	// Checked subtraction: assert a >= b (the explicit Panic survives even when
	// the difference is dead); the difference is then non-negative and <= a.
	if (!_isUnchecked)
	{
		auto cmp = awst::makeNumericCompare(_left, awst::NumericComparison::Gte, _right, _loc);
		m_ctx.preEffects().push_back(awst::makeAssertStatement(std::move(cmp), _loc, "underflow"));
		return awst::makeBigUIntBinOp(std::move(_left), awst::BigUIntBinaryOperator::Sub, std::move(_right), _loc);
	}

	// (a + 2^256 - b) % 2^256
	auto addPow = awst::makeBigUIntBinOp(std::move(_left), awst::BigUIntBinaryOperator::Add, makePow256(_loc), _loc);
	auto diff = awst::makeBigUIntBinOp(std::move(addPow), awst::BigUIntBinaryOperator::Sub, std::move(_right), _loc);
	return wrapMod256(std::move(diff), _loc);
}

namespace
{
std::shared_ptr<awst::Expression> signedModDivBody(
	std::shared_ptr<awst::Expression> _left,
	std::shared_ptr<awst::Expression> _right,
	BuilderBinaryOp _op,
	unsigned _resultBits,
	bool _checked,
	awst::SourceLocation const& _loc)
{
	bool const isDiv = (_op != BuilderBinaryOp::Mod);

	// Each operand is referenced 3x (sign test, negation, else-branch) — and again
	// by the overflow guard below. Pin via comma let-binding (not SingleEvaluation):
	// for DIV the first _right ref sits inside the short-circuit RHS of
	// Or(isLeftNeg, isRightNeg) — an SE temp defined there doesn't dominate later
	// uses (puya: "used but never defined").
	auto* biguintW = awst::WType::biguintType();
	int smdId = awst::NameGen::next("BigUIntMath.signedMulDiv");
	std::string lName = awst::generatedName("__smd_l_") + std::to_string(smdId);
	std::string rName = awst::generatedName("__smd_r_") + std::to_string(smdId);
	auto bindL = awst::makeAssignmentExpression(
		awst::makeVarExpression(lName, biguintW, _loc), std::move(_left), _loc, biguintW);
	auto bindR = awst::makeAssignmentExpression(
		awst::makeVarExpression(rName, biguintW, _loc), std::move(_right), _loc, biguintW);
	_left = awst::makeVarExpression(lName, biguintW, _loc);
	_right = awst::makeVarExpression(rName, biguintW, _loc);

	auto makeConst = [&](char const* val) {
		return awst::makeIntegerConstant(val, _loc, awst::WType::biguintType());
	};

	// Signed-division overflow: intN.min / -1 = +2^(N-1) doesn't fit intN → EVM reverts,
	// but the abs-value arithmetic below just wraps it back to intN.min. Guard it (div +
	// checked only; mod never overflows). Operands are canonical 256-bit two's complement,
	// so intN.min reads as 2^256 - 2^(resultBits-1) and -1 as 2^256-1 (both computed via
	// u256's mod-2^256 wrap). Pushed into the comma before the divide so it runs first.
	std::shared_ptr<awst::Expression> overflowAssert;
	if (isDiv && _checked)
	{
		std::string minStr = (solidity::u256(0) - (solidity::u256(1) << (_resultBits - 1))).str();
		std::string negOneStr = (solidity::u256(0) - 1).str();
		auto xIsMin = awst::makeNumericCompare(
			awst::makeVarExpression(lName, biguintW, _loc), awst::NumericComparison::Eq,
			awst::makeIntegerConstant(minStr, _loc, biguintW), _loc);
		auto yIsNeg1 = awst::makeNumericCompare(
			awst::makeVarExpression(rName, biguintW, _loc), awst::NumericComparison::Eq,
			awst::makeIntegerConstant(negOneStr, _loc, biguintW), _loc);
		auto bothTrue = awst::makeBoolBinOp(
			std::move(xIsMin), awst::BinaryBooleanOperator::And, std::move(yIsNeg1), _loc);
		overflowAssert = awst::makeAssert(
			awst::makeNot(std::move(bothTrue), _loc), _loc, "signed division overflow");
	}

	// |x| = x >= 2^255 ? 2^256 - x : x
	auto abs = [&](std::shared_ptr<awst::Expression> const& x, std::shared_ptr<awst::Expression> const& isNeg) {
		return awst::makeConditional(isNeg, awst::makeBigUIntBinOp(makePow256(_loc), awst::BigUIntBinaryOperator::Sub, x, _loc),
			x, awst::WType::biguintType(), _loc);
	};
	auto isLeftNeg = IntCoercion::isNegativeSigned(_left, 256, _loc);
	auto absLeft = abs(_left, isLeftNeg);
	auto isRightNeg = IntCoercion::isNegativeSigned(_right, 256, _loc);
	auto absRight = abs(_right, isRightNeg);

	// Compute abs result
	awst::BigUIntBinaryOperator unsignedOp =
		(_op == BuilderBinaryOp::Mod)
		? awst::BigUIntBinaryOperator::Mod
		: awst::BigUIntBinaryOperator::FloorDiv;

	// Bind before the sign branches: all magnitude reads must be dominated
	// by this assignment, including the zero-result and nonnegative arms.
	auto absResult = awst::makeVarExpression(awst::generatedName("__smd_abs_") + std::to_string(smdId), biguintW, _loc);
	auto bindMagnitude = awst::makeAssignmentExpression(absResult,
		awst::makeBigUIntBinOp(std::move(absLeft), unsignedOp, std::move(absRight), _loc), _loc, biguintW);

	// Sign: mod follows dividend; div negates if signs differ.
	auto negResult = awst::makeBigUIntBinOp(makePow256(_loc), awst::BigUIntBinaryOperator::Sub, absResult, _loc);

	std::shared_ptr<awst::Expression> shouldNegate;
	if (_op == BuilderBinaryOp::Mod)
		shouldNegate = isLeftNeg;
	else
	{
		// div: negate if signs differ — XOR = eitherNeg && !bothNeg
		auto bothNeg = awst::makeBoolBinOp(isLeftNeg, awst::BinaryBooleanOperator::And, isRightNeg, _loc);
		auto eitherNeg = awst::makeBoolBinOp(isLeftNeg, awst::BinaryBooleanOperator::Or, isRightNeg, _loc);
		shouldNegate = awst::makeBoolBinOp(std::move(eitherNeg), awst::BinaryBooleanOperator::And,
			awst::makeNot(std::move(bothNeg), _loc), _loc);
	}

	// Only negate if result is non-zero (negating 0 gives 2^256)
	auto isZero = awst::makeNumericCompare(absResult, awst::NumericComparison::Eq, makeConst("0"), _loc);
	auto notZero = awst::makeNot(std::move(isZero), _loc);
	auto shouldNegateAndNonZero = awst::makeBoolBinOp(std::move(shouldNegate), awst::BinaryBooleanOperator::And, std::move(notZero), _loc);

	std::shared_ptr<awst::Expression> result = awst::makeConditional(
		std::move(shouldNegateAndNonZero), std::move(negResult),
		std::move(absResult), awst::WType::biguintType(), _loc);

	// Unchecked intN.min / -1 is +2^(N-1): re-extend from N bits, where it wraps to intN.min.
	if (isDiv && !_checked)
		result = IntCoercion::signExtendToUint256(std::move(result), _resultBits, _loc);

	auto* rwtype = result->wtype;
	auto comma = awst::makeCommaExpression(rwtype, _loc);
	comma->expressions.push_back(std::move(bindL));
	comma->expressions.push_back(std::move(bindR));
	if (overflowAssert)
		comma->expressions.push_back(std::move(overflowAssert));
	comma->expressions.push_back(std::move(bindMagnitude));
	comma->expressions.push_back(std::move(result));
	return comma;
}

/// The uint64 tier (N ≤ 64; `*` only for N ≤ 32, where a product of two N-bit
/// values fits 64-bit two's complement): the operands are canonical 64-bit
/// two's complement, so the low word of `addw`/`mulw` (never a panic) is the
/// 64-bit two's complement of the true result whenever that fits N bits. Checked:
/// it fits iff `low + 2^(N-1)` lands in [0, 2^N) (N = 64: the sign rule).
/// Unchecked: re-extend from N bits. `a - b` is `~(~a + b)`.
std::shared_ptr<awst::Expression> buildSignedArithmetic64(
	ContractContext& _ctx,
	bool _isUnchecked,
	BuilderBinaryOp _op,
	std::shared_ptr<awst::Expression> _left,
	std::shared_ptr<awst::Expression> _right,
	unsigned _bits,
	awst::SourceLocation const& _loc)
{
	auto const* u64 = awst::WType::uint64Type();
	auto constant = [&](uint64_t _v) { return awst::makeIntegerConstant(_v, _loc); };
	auto binop = [&](std::shared_ptr<awst::Expression> _a, awst::UInt64BinaryOperator _o,
		std::shared_ptr<awst::Expression> _b) {
		return awst::makeUInt64BinOp(std::move(_a), _o, std::move(_b), _loc);
	};
	bool const isSub = _op == BuilderBinaryOp::Sub;
	bool const isMul = _op == BuilderBinaryOp::Mult;
	auto const* rightConstant = dynamic_cast<awst::IntegerConstant const*>(_right.get());
	bool const byOne = rightConstant && rightConstant->value == "1" && !isMul;
	uint64_t const half = uint64_t{1} << (_bits - 1);

	_left = awst::makeEvalOnce(std::move(_left), _loc);
	_right = awst::makeEvalOnce(std::move(_right), _loc);
	auto invert = [&](std::shared_ptr<awst::Expression> _v) {
		return awst::makeIntrinsicCall("~", u64, _loc, {}, {std::move(_v)});
	};
	std::shared_ptr<awst::Expression> result;
	if (isMul) result = lowWord("mulw", _left, _right, _loc);
	else if (isSub) result = invert(lowWord("addw", invert(_left), _right, _loc));
	else result = lowWord("addw", _left, _right, _loc);
	result = awst::makeEvalOnce(std::move(result), _loc);

	if (!_isUnchecked)
	{
		std::shared_ptr<awst::Expression> inRange;
		if (byOne) // x + 1 overflows only at MAX, x - 1 only at MIN
			inRange = awst::makeNumericCompare(_left, awst::NumericComparison::Ne, constant(isSub ? ~(half - 1) : half - 1), _loc);
		else if (_bits < 64)
			inRange = awst::makeNumericCompare(lowWord("addw", result, constant(half), _loc), awst::NumericComparison::Lt,
				constant(uint64_t{1} << _bits), _loc);
		else // add: the result's sign differs from both operands'; sub: from a's, while b's differs from a's
			inRange = awst::makeNumericCompare(
				binop(binop(_left, awst::UInt64BinaryOperator::BitXor, result), awst::UInt64BinaryOperator::BitAnd,
					binop(isSub ? _left : _right, awst::UInt64BinaryOperator::BitXor, isSub ? _right : result)),
				awst::NumericComparison::Lt, constant(half), _loc);
		_ctx.preEffects().push_back(awst::makeAssertStatement(std::move(inRange), _loc, "signed arithmetic overflow"));
		return result;
	}
	if (_bits == 64) return result;
	return IntCoercion::signExtendToUint64(std::move(result), _bits, _loc);
}

/// The signed value of an operand that is a constant: the carrier holds its two's complement.
std::optional<solidity::bigint> signedConstant(awst::Expression const& _operand, unsigned _bits)
{
	auto const* constant = dynamic_cast<awst::IntegerConstant const*>(&_operand);
	if (!constant) return std::nullopt;
	solidity::bigint const modulus = solidity::bigint(1) << _bits;
	solidity::bigint const value = ((solidity::bigint(constant->value) % modulus) + modulus) % modulus;
	return value >= modulus / 2 ? value - modulus : value;
}

/// With one operand of a signed N-bit `+`, `-` or `*` a constant, the values of the other operand for which the
/// result is in range are one interval of the type's range.
struct OperandInterval
{
	solidity::bigint low, high;
	bool constantOnLeft;
};

std::optional<OperandInterval> operandInterval(
	BuilderBinaryOp _op, unsigned _bits, awst::Expression const& _left, awst::Expression const& _right)
{
	auto const right = signedConstant(_right, _bits);
	auto const left = right ? std::nullopt : signedConstant(_left, _bits);
	if (!left && !right) return std::nullopt;
	solidity::bigint const max = (solidity::bigint(1) << (_bits - 1)) - 1, min = -max - 1;
	solidity::bigint const c = right ? *right : *left;
	solidity::bigint low = min, high = max;
	if (_op == BuilderBinaryOp::Add) { low = min - c; high = max - c; }
	else if (_op == BuilderBinaryOp::Sub && right) { low = min + c; high = max + c; }
	else if (_op == BuilderBinaryOp::Sub) { low = c - max; high = c - min; }
	// A quotient rounds toward zero, which is into the interval at either end.
	else if (c > 0) { low = min / c; high = max / c; }
	else if (c < 0) { low = max / c; high = min / c; }
	return OperandInterval{std::max(low, min), std::min(high, max), !right};
}

/// Whether the check that the other operand lies in `_interval` is at most one comparison: none when every value
/// does, or unequal to the one value that does not. A check against two 32-byte bounds is larger than the general
/// check (measured on int256: `x + 5` 206 against 189 bytes).
bool cheapInterval(OperandInterval const& _interval, unsigned _bits)
{
	solidity::bigint const max = (solidity::bigint(1) << (_bits - 1)) - 1, min = -max - 1;
	return (_interval.low == min && _interval.high >= max - 1) || (_interval.low == min + 1 && _interval.high == max);
}

/// The check that `_x`, an N-bit two's complement value below 2^N, lies in a cheap interval: null when every value
/// does, else unequal to the one value that does not.
std::shared_ptr<awst::Expression> cheapIntervalCheck(std::shared_ptr<awst::Expression> const& _x,
	OperandInterval const& _interval, unsigned _bits, awst::SourceLocation const& _loc)
{
	solidity::bigint const modulus = solidity::bigint(1) << _bits, max = modulus / 2 - 1, min = -max - 1;
	solidity::bigint const outside = _interval.low == min + 1 ? min + modulus : _interval.high == max - 1 ? max : 0;
	if (outside == 0) return nullptr;
	return awst::makeNumericCompare(_x, awst::NumericComparison::Ne, awst::makeBiguintConstant(outside.str(), _loc), _loc);
}

std::shared_ptr<awst::Expression> signedArithmeticBody(
	std::vector<std::shared_ptr<awst::Statement>>& _pre,
	bool _isUnchecked,
	BuilderBinaryOp _op,
	std::shared_ptr<awst::Expression> _left,
	std::shared_ptr<awst::Expression> _right,
	unsigned _bits,
	awst::SourceLocation const& _loc)
{
	bool isBiguint = (_bits > 64);
	bool isSub = (_op == BuilderBinaryOp::Sub);
	bool isMul = (_op == BuilderBinaryOp::Mult);

	// 2^N (wrap modulus) and 2^(N-1) (sign-bit boundary).
	auto [pow2NStr, halfNStr] = IntCoercion::pow2NAndHalf(_bits);

	auto makeBiguintConst = [&](std::string const& val) -> std::shared_ptr<awst::Expression> { return awst::makeBiguintConstant(val, _loc); };

	// A constant operand (solc folds a literal, a constant variable and an expression over them) that leaves
	// every value of the other operand in range, or all but one (`x + 1`, `x - 1`, `-1 * x`): no check, or one
	// comparison.
	auto const interval = operandInterval(_op, _bits, *_left, *_right);

	// The operands arrive pinned (the overflow check reads each again).
	_left = promoteToBiguint(std::move(_left), _loc);
	_right = promoteToBiguint(std::move(_right), _loc);

	// Mask to N bits (uint64 two's-comp may exceed 2^N, e.g. int8(-2)=2^64-2).
	if (_bits < 256)
	{
		auto maskOp = [&](std::shared_ptr<awst::Expression> v) {
			return awst::makeBigUIntBinOp(std::move(v), awst::BigUIntBinaryOperator::Mod, makeBiguintConst(pow2NStr), _loc);
		};
		_left = maskOp(std::move(_left));
		_right = maskOp(std::move(_right));
	}

	// Step 1: unsigned op in biguint. Sub uses (a + 2^N - b) to stay non-negative.
	std::shared_ptr<awst::Expression> rawResult;
	if (isSub)
	{
		auto aPlusPow = awst::makeBigUIntBinOp(_left, awst::BigUIntBinaryOperator::Add, makeBiguintConst(pow2NStr), _loc);
		rawResult = awst::makeBigUIntBinOp(std::move(aPlusPow), awst::BigUIntBinaryOperator::Sub, _right, _loc);
	}
	else
	{
		auto bigOp = isMul ? awst::BigUIntBinaryOperator::Mult : awst::BigUIntBinaryOperator::Add;
		rawResult = awst::makeBigUIntBinOp(_left, bigOp, _right, _loc);
	}

	// Step 2: wrap mod 2^N (two's complement).
	rawResult = awst::makeBigUIntBinOp(std::move(rawResult), awst::BigUIntBinaryOperator::Mod, makeBiguintConst(pow2NStr), _loc);

	// Step 3: signed overflow check (skipped when unchecked).
	if (!_isUnchecked)
	{
		auto isNeg = [&](std::shared_ptr<awst::Expression> const& val) {
			auto cmp = awst::makeNumericCompare(val, awst::NumericComparison::Lt, makeBiguintConst(halfNStr), _loc);
			return awst::makeNot(std::move(cmp), _loc);
		};
		std::shared_ptr<awst::Expression> overflowCond;
		if (interval && cheapInterval(*interval, _bits))
			overflowCond = cheapIntervalCheck(interval->constantOnLeft ? _right : _left, *interval, _bits, _loc);
		// add/sub: no overflow iff the operand signs rule it out (add: a_neg != b_neg,
		// sub: a_neg == b_neg) or a_neg == result_neg.
		else if (!isMul)
		{
			auto aNeg = isNeg(_left), bNeg = isNeg(_right), rNeg = isNeg(rawResult);
			overflowCond = awst::makeBoolBinOp(
				awst::makeNumericCompare(aNeg,
					isSub ? awst::NumericComparison::Eq : awst::NumericComparison::Ne, bNeg, _loc),
				awst::BinaryBooleanOperator::Or,
				awst::makeNumericCompare(aNeg, awst::NumericComparison::Eq, rNeg, _loc), _loc);
		}
		else // mul: abs(a)*abs(b) in range (a product of 0 is, whatever the signs)
		{
			auto absVal = [&](std::shared_ptr<awst::Expression> const& val) {
				auto neg = isNeg(val);
				auto negated = awst::makeBigUIntBinOp(makeBiguintConst(pow2NStr), awst::BigUIntBinaryOperator::Sub, val, _loc);
				return awst::makeConditional(std::move(neg), std::move(negated), val, awst::WType::biguintType(), _loc);
			};
			auto absProduct = awst::makeBigUIntBinOp(absVal(_left), awst::BigUIntBinaryOperator::Mult, absVal(_right), _loc);
			auto sameSign = awst::makeNumericCompare(isNeg(_left), awst::NumericComparison::Eq, isNeg(_right), _loc);
			auto ltHalf = awst::makeNumericCompare(absProduct, awst::NumericComparison::Lt, makeBiguintConst(halfNStr), _loc);
			auto leHalf = awst::makeNot(awst::makeNumericCompare(makeBiguintConst(halfNStr), awst::NumericComparison::Lt, absProduct, _loc), _loc);
			overflowCond = awst::makeConditional(std::move(sameSign), std::move(ltHalf), std::move(leHalf),
				awst::WType::boolType(), _loc);
		}
		if (overflowCond)
			_pre.push_back(awst::makeAssertStatement(std::move(overflowCond), _loc, "signed arithmetic overflow"));
	}

	// Step 4: canonical two's complement of the carrier (int40..int64 `*` only here).
	if (!isBiguint)
		return IntCoercion::signExtendToUint64(awst::makeBiguintToUInt64(std::move(rawResult), _loc), _bits, _loc);
	return IntCoercion::signExtendToUint256(std::move(rawResult), _bits, _loc);
}

using Operands = std::vector<std::shared_ptr<awst::Expression>>;
using Statements = std::vector<std::shared_ptr<awst::Statement>>;
using KernelBody = std::function<std::shared_ptr<awst::Expression>(Operands, Statements&)>;

/// The program's one body for kernel `_name` (the name spells every policy the
/// body depends on) over its operands as parameters, called here. Puya inlines
/// a single-use call. Effectful: a discarded call may still fail.
std::shared_ptr<awst::Expression> kernelCall(TypeMapper& _types, std::string const& _name, Operands _operands,
	awst::WType const* _result, awst::SourceLocation const& _loc, KernelBody const& _kernel)
{
	std::vector<awst::SubroutineArgument> params;
	Operands reads;
	for (size_t i = 0; i < _operands.size(); ++i)
	{
		auto const name = "__k" + std::to_string(i);
		params.emplace_back(name, _operands[i]->wtype, _loc);
		reads.push_back(awst::makeVarExpression(name, _operands[i]->wtype, _loc));
	}
	auto const id = std::string(kMathKernelPrefix) + _name;
	outlinedHelper(_types.artifacts(), id, [&] { return id; }, std::move(params), _result, false, _loc,
		[&](awst::Block& _body) {
			auto value = _kernel(std::move(reads), _body.body);
			_body.body.push_back(awst::makeReturnStatement(std::move(value), _loc));
		}, /*_outline=*/false);
	auto call = awst::makeSubroutineCall(awst::SubroutineID{id}, _result, _loc);
	for (auto& operand: _operands) awst::pushCallArg(call->args, std::move(operand));
	return call;
}

/// `_body` inline (statements into `_sink`), or the shared kernel `_name` when `_shared`.
std::shared_ptr<awst::Expression> inlineOrKernel(TypeMapper& _types, bool _shared, std::string const& _name,
	Operands _operands, awst::WType const* _result, Statements& _sink, awst::SourceLocation const& _loc, KernelBody const& _body)
{
	if (!_shared) return _body(std::move(_operands), _sink);
	return kernelCall(_types, _name, std::move(_operands), _result, _loc, _body);
}

/// A shift of a biguint by a uint64 amount shares one body: Puya inlines a single use and folds a constant amount
/// there (a whole-byte constant shift moves bytes instead, byteShift).
bool sharedShift(awst::Expression const& _value, awst::Expression const& _amount)
{
	return _value.wtype == awst::WType::biguintType() && _amount.wtype == awst::WType::uint64Type();
}

/// A whole-byte constant shift of a word below 2^256 moves its bytes; nullptr otherwise.
std::shared_ptr<awst::Expression> byteShift(std::shared_ptr<awst::Expression>& _value, awst::Expression const& _amount,
	bool _isLeftShift, awst::SourceLocation const& _loc)
{
	auto const* k = dynamic_cast<awst::IntegerConstant const*>(&_amount);
	if (!k || _amount.wtype != awst::WType::uint64Type()) return nullptr;
	solidity::bigint const n(k->value);
	if (n <= 0 || n >= 256 || n % 8 != 0) return nullptr;
	int const m = static_cast<int>(n / 8);
	auto word = awst::makeFittingWord32(std::move(_value), _loc);
	if (!_isLeftShift) return awst::makeAsBiguint(awst::makeExtract(std::move(word), 0, 32 - m, _loc), _loc);
	return awst::makeAsBiguint(awst::makeConcat(awst::makeExtract(std::move(word), m, 32 - m, _loc),
		awst::makeBzero(m, _loc), _loc), _loc);
}
/// Signed `/` and `%` of at most 64 bits on 64-bit two's complement carriers: the magnitudes'
/// unsigned quotient or remainder, negated when the result is negative (a quotient when the
/// signs differ, a remainder with the dividend's sign). A magnitude is (x ^ s * (2^64 - 1)) + s
/// for the 0/1 sign s, which cannot overflow and folds for constants; the result is negated as
/// addw's low word, so a zero result stays zero. Checked division overflows only at MIN / -1, a
/// positive 2^(N-1); unchecked, the result re-extends from N bits to MIN. Named locals, not
/// SingleEvaluation: the overflow test's short-circuit operand must not be the first evaluation
/// of a later read.
std::shared_ptr<awst::Expression> signedModDiv64Body(
	std::shared_ptr<awst::Expression> _left,
	std::shared_ptr<awst::Expression> _right,
	BuilderBinaryOp _op,
	unsigned _bits,
	bool _checked,
	awst::SourceLocation const& _loc)
{
	auto const* u64 = awst::WType::uint64Type();
	auto constant = [&](uint64_t _v) { return awst::makeIntegerConstant(_v, _loc); };
	auto binop = [&](std::shared_ptr<awst::Expression> _a, awst::UInt64BinaryOperator _o,
		std::shared_ptr<awst::Expression> _b) {
		return awst::makeUInt64BinOp(std::move(_a), _o, std::move(_b), _loc);
	};
	bool const isMod = _op == BuilderBinaryOp::Mod;
	auto comma = awst::makeCommaExpression(u64, _loc);
	std::string const id = std::to_string(awst::NameGen::next("BigUIntMath.signedModDiv64"));
	auto local = [&](char const* _name, std::shared_ptr<awst::Expression> _value) {
		auto var = awst::makeVarExpression(awst::generatedName("__sdm64_") + _name + "_" + id, u64, _loc);
		comma->expressions.push_back(awst::makeAssignmentExpression(var, std::move(_value), _loc, u64));
		return var;
	};
	auto flip = [&](std::shared_ptr<awst::Expression> _x, std::shared_ptr<awst::Expression> const& _s) {
		return binop(std::move(_x), awst::UInt64BinaryOperator::BitXor,
			binop(_s, awst::UInt64BinaryOperator::Mult, constant(~uint64_t{0})));
	};
	auto magnitude = [&](std::shared_ptr<awst::Expression> const& _x, std::shared_ptr<awst::Expression> const& _s) {
		return binop(flip(_x, _s), awst::UInt64BinaryOperator::Add, _s);
	};
	auto left = local("l", std::move(_left));
	auto right = local("r", std::move(_right));
	auto leftSign = local("ls", binop(left, awst::UInt64BinaryOperator::RShift, constant(63)));
	auto rightSign = local("rs", binop(right, awst::UInt64BinaryOperator::RShift, constant(63)));
	auto unsignedResult = local("m",
		binop(magnitude(left, leftSign), isMod ? awst::UInt64BinaryOperator::Mod : awst::UInt64BinaryOperator::FloorDiv,
			magnitude(right, rightSign)));
	auto negative = isMod ? leftSign : local("n", binop(leftSign, awst::UInt64BinaryOperator::BitXor, rightSign));
	if (!isMod && _checked)
		comma->expressions.push_back(awst::makeAssert(awst::makeBoolBinOp(
			awst::makeNumericCompare(unsignedResult, awst::NumericComparison::Lt, constant(uint64_t{1} << (_bits - 1)), _loc),
			awst::BinaryBooleanOperator::Or,
			awst::makeNumericCompare(negative, awst::NumericComparison::Ne, constant(0), _loc), _loc),
			_loc, "signed division overflow"));
	std::shared_ptr<awst::Expression> result = lowWord("addw", flip(unsignedResult, negative), negative, _loc);
	if (!isMod && !_checked && _bits < 64) result = IntCoercion::signExtendToUint64(std::move(result), _bits, _loc);
	comma->expressions.push_back(std::move(result));
	return comma;
}

/// Arithmetic `>>` of a 64-bit two's complement carrier: a negative value is inverted, shifted
/// logically and inverted back; an amount of 63 or more fills with the sign (uint64 `shr` rejects
/// 64 and above). Only foldable operations, so a constant operand folds away where Puya inlines the
/// call. Named locals, so both arms read values evaluated before the selection.
std::shared_ptr<awst::Expression> arithmeticShiftRight64Body(
	std::shared_ptr<awst::Expression> _value,
	std::shared_ptr<awst::Expression> _amount,
	awst::SourceLocation const& _loc)
{
	auto const* u64 = awst::WType::uint64Type();
	auto constant = [&](uint64_t _v) { return awst::makeIntegerConstant(_v, _loc); };
	auto binop = [&](std::shared_ptr<awst::Expression> _a, awst::UInt64BinaryOperator _o,
		std::shared_ptr<awst::Expression> _b) {
		return awst::makeUInt64BinOp(std::move(_a), _o, std::move(_b), _loc);
	};
	auto invert = [&](std::shared_ptr<awst::Expression> _v) {
		return awst::makeIntrinsicCall("~", u64, _loc, {}, {std::move(_v)});
	};
	auto comma = awst::makeCommaExpression(u64, _loc);
	std::string const id = std::to_string(awst::NameGen::next("BigUIntMath.arithmeticShiftRight64"));
	auto local = [&](char const* _name, std::shared_ptr<awst::Expression> _v) {
		auto var = awst::makeVarExpression(awst::generatedName("__sar64_") + _name + "_" + id, u64, _loc);
		comma->expressions.push_back(awst::makeAssignmentExpression(var, std::move(_v), _loc, u64));
		return var;
	};
	auto value = local("v", std::move(_value));
	_amount = awst::makeEvalOnce(std::move(_amount), _loc);
	auto amount = local("s", awst::makeConditional(
		awst::makeNumericCompare(_amount, awst::NumericComparison::Lt, constant(63), _loc), _amount, constant(63), u64, _loc));
	auto negative = awst::makeNumericCompare(binop(value, awst::UInt64BinaryOperator::RShift, constant(63)),
		awst::NumericComparison::Ne, constant(0), _loc);
	comma->expressions.push_back(awst::makeConditional(std::move(negative),
		invert(binop(invert(value), awst::UInt64BinaryOperator::RShift, amount)),
		binop(value, awst::UInt64BinaryOperator::RShift, amount), u64, _loc));
	return comma;
}
} // namespace

using Expr = std::shared_ptr<awst::Expression>;

Expr buildBigUIntShift(TypeMapper& _types, Expr _value, Expr _shiftAmt, bool _isLeftShift, awst::SourceLocation const& _loc)
{
	if (auto bytes = byteShift(_value, *_shiftAmt, _isLeftShift, _loc)) return bytes;
	Statements none;
	bool const shared = sharedShift(*_value, *_shiftAmt);
	return inlineOrKernel(_types, shared, _isLeftShift ? "shl" : "shr", {std::move(_value), std::move(_shiftAmt)},
		awst::WType::biguintType(), none, _loc,
		[&](Operands _k, auto&) { return shiftBody(std::move(_k[0]), std::move(_k[1]), _isLeftShift, _loc); });
}

Expr buildBigUIntArithmeticShiftRight(TypeMapper& _types, Expr _value, Expr _shiftAmt, awst::SourceLocation const& _loc)
{
	Statements none;
	bool const shared = sharedShift(*_value, *_shiftAmt);
	return inlineOrKernel(_types, shared, "sar", {std::move(_value), std::move(_shiftAmt)}, awst::WType::biguintType(), none, _loc,
		[&](Operands _k, auto&) { return arithmeticShiftRightBody(std::move(_k[0]), std::move(_k[1]), _loc); });
}

Expr buildBigUIntExp(TypeMapper& _types, bool _isUnchecked, Expr _base, Expr _exp, awst::SourceLocation const& _loc)
{
	auto* biguint = awst::WType::biguintType();
	// One body whatever the exponent (a constant one runs the same loop).
	return kernelCall(_types, _isUnchecked ? "exp_wrap" : "exp",
		{TypeCoercion::coerceScalar(std::move(_base), biguint, _loc), TypeCoercion::coerceScalar(std::move(_exp), biguint, _loc)},
		biguint, _loc, [&](Operands _k, auto& _body) {
			return expBody(_body, _isUnchecked, std::move(_k[0]), std::move(_k[1]), _loc); });
}

Expr buildSignedModDiv(TypeMapper& _types, Expr _left, Expr _right, BuilderBinaryOp _op, unsigned _resultBits, bool _checked,
	awst::SourceLocation const& _loc)
{
	auto* biguint = awst::WType::biguintType();
	Statements none;
	bool const shared = _left->wtype == biguint && _right->wtype == biguint;
	bool const mod = _op == BuilderBinaryOp::Mod;
	return inlineOrKernel(_types, shared, (mod ? "smod" : "sdiv") + std::to_string(_resultBits) + (_checked && !mod ? "_checked" : ""),
		{std::move(_left), std::move(_right)}, biguint, none, _loc,
		[&](Operands _k, auto&) { return signedModDivBody(std::move(_k[0]), std::move(_k[1]), _op, _resultBits, _checked, _loc); });
}

Expr buildSignedModDiv64(TypeMapper& _types, Expr _left, Expr _right, BuilderBinaryOp _op, unsigned _resultBits, bool _checked,
	awst::SourceLocation const& _loc)
{
	// One body whatever the right operand. Puya inlines a single use and folds a constant operand there; the
	// body built inline for a constant made programs larger (UniswapV3Pool +16 B, measured 2026-11-12).
	bool const mod = _op == BuilderBinaryOp::Mod;
	return kernelCall(_types, (mod ? "smod" : "sdiv") + std::to_string(_resultBits) + (_checked && !mod ? "_checked" : ""),
		{std::move(_left), std::move(_right)}, awst::WType::uint64Type(), _loc,
		[&](Operands _k, auto&) { return signedModDiv64Body(std::move(_k[0]), std::move(_k[1]), _op, _resultBits, _checked, _loc); });
}

Expr buildArithmeticShiftRight64(TypeMapper& _types, Expr _value, Expr _shiftAmt, awst::SourceLocation const& _loc)
{
	// One body whatever the amount, as buildSignedModDiv64.
	return kernelCall(_types, "sar64", {std::move(_value), std::move(_shiftAmt)}, awst::WType::uint64Type(), _loc,
		[&](Operands _k, auto&) { return arithmeticShiftRight64Body(std::move(_k[0]), std::move(_k[1]), _loc); });
}

Expr buildSignedArithmetic(ContractContext& _ctx, bool _isUnchecked, BuilderBinaryOp _op, Expr _left, Expr _right, unsigned _bits,
	awst::SourceLocation const& _loc)
{
	if (_bits <= 64 && (_op != BuilderBinaryOp::Mult || _bits <= 32))
		return buildSignedArithmetic64(_ctx, _isUnchecked, _op, std::move(_left), std::move(_right), _bits, _loc);
	// One body shared by the program's sites (Puya inlines a single use and folds a constant there), or the body in
	// place where a constant on either side changes the check: one comparison or none.
	auto const interval = operandInterval(_op, _bits, *_left, *_right);
	bool const shared = _isUnchecked || !interval || !cheapInterval(*interval, _bits);
	auto const name = std::string(_op == BuilderBinaryOp::Sub ? "ssub" : _op == BuilderBinaryOp::Mult ? "smul" : "sadd")
		+ std::to_string(_bits) + (_isUnchecked ? "" : "_checked");
	return inlineOrKernel(_ctx.typeMapper, shared, name, {promoteToBiguint(std::move(_left), _loc), promoteToBiguint(std::move(_right), _loc)},
		_bits > 64 ? awst::WType::biguintType() : awst::WType::uint64Type(), _ctx.preEffects(), _loc, [&](Operands _k, auto& _body) {
			return signedArithmeticBody(_body, _isUnchecked, _op, std::move(_k[0]), std::move(_k[1]), _bits, _loc);
		});
}

} // namespace puyasol::builder
