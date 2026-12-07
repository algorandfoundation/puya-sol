#pragma once

/// @file BigUIntMathHelpers.h
/// EVM-compatible 256-bit biguint math helpers: setbit-based shifts,
/// square-and-multiply exp, wrapping subtraction, mod-2^256, signed mod/div.
/// Free functions, so any builder can reuse them without SolIntegerBuilder
/// instance state. Stateful helpers take ContractContext& to
/// append pre-pending statements; isUnchecked is a bool to avoid scope threading.

#include "awst/Node.h"
#include "builder/avm/BuilderOps.h"
#include "builder/context/ContractContext.h"

#include <memory>
#include <string_view>

namespace puyasol::builder
{
class TypeMapper;
}

namespace puyasol::builder
{

/// Shared arithmetic kernels: dynamic-operand shifts, `**`, signed div/mod and
/// wide signed add/sub/mul lower to one program helper per policy (a constant
/// right operand stays inline). Their bodies touch no storage: StorageWordCache keeps its cached words across a
/// call of one, and checks each kernel's body against that.
inline constexpr char kMathKernelPrefix[] = "__puyasol_math_";
/// Whether the subroutine `_id` is a kernel: kernelCall alone makes their ids.
inline bool isMathKernel(std::string_view _id) { return _id.starts_with(kMathKernelPrefix); }

/// The low word of a 128-bit `addw`/`mulw` result: the sum or product mod 2^64.
std::shared_ptr<awst::Expression> lowWord(char const* _op, std::shared_ptr<awst::Expression> _lhs,
	std::shared_ptr<awst::Expression> _rhs, awst::SourceLocation const& _loc);

/// Wrap a biguint expression mod 2^256 (the EVM word boundary).
std::shared_ptr<awst::Expression> wrapMod256(
	std::shared_ptr<awst::Expression> _expr,
	awst::SourceLocation const& _loc);

/// Promote a scalar expression to biguint — THE canonical value-domain promotion.
/// Integer constants become biguint constants directly (avoids itob chains);
/// account/bytes reinterpret through bytes→biguint (itob takes only a
/// uint64); uint64 goes itob→biguint. Already-biguint returns
/// unchanged. AssemblyBuilder::ensureBiguint adds bool, arc4.uintN and the
/// strict-assembly aggregate-pointer error on top of this.
std::shared_ptr<awst::Expression> promoteToBiguint(
	std::shared_ptr<awst::Expression> _expr,
	awst::SourceLocation const& _loc);

/// Coerce a SHIFT AMOUNT to uint64 without truncating huge biguint amounts.
/// coerceScalar(biguint→uint64) extracts the LOW 64 BITS — safe for
/// values known < 2^64, but a shift amount is user data: `x >> 2^128` would take
/// amount mod 2^64 = 0 and shift by nothing, where EVM saturates for ANY
/// amount >= 256 (shl/shr → 0, sar → 0/-1). Clamp at the biguint level:
/// amount >= 256 → 256, which every downstream shift helper saturates on;
/// amount < 256 → the low-64 extract is exact. uint64-typed amounts pass
/// through unchanged (downstream >=256 guards already handle them).
std::shared_ptr<awst::Expression> shiftAmountToUint64(
	std::shared_ptr<awst::Expression> _amount,
	awst::SourceLocation const& _loc);

/// Build biguint shift: `value * 2^n` (left) or `value / 2^n` (right),
/// using the setbit(bzero(32), 255-n, 1) trick for the power.
std::shared_ptr<awst::Expression> buildBigUIntShift(
	TypeMapper& _types,
	std::shared_ptr<awst::Expression> _value,
	std::shared_ptr<awst::Expression> _shiftAmt,
	bool _isLeftShift,
	awst::SourceLocation const& _loc);

/// Arithmetic shift right (SAR) for 256-bit two's-complement: fills sign bit,
/// clamps shift to 255 (saturates to 0 / all-ones). Logical >> (buildBigUIntShift)
/// would zero-fill negatives. `_value` must be canonical 256-bit two's complement.
std::shared_ptr<awst::Expression> buildBigUIntArithmeticShiftRight(
	TypeMapper& _types,
	std::shared_ptr<awst::Expression> _value,
	std::shared_ptr<awst::Expression> _shiftAmt,
	awst::SourceLocation const& _loc);

/// 2^n as a 32-byte word, for an exponent (uint64) below 256: bit 255 - n of a zero word is set.
std::shared_ptr<awst::Expression> buildPowerOfTwoWord(
	std::shared_ptr<awst::Expression> _exponent,
	awst::SourceLocation const& _loc);

/// Square-and-multiply exponentiation: a call of the program's shared kernel.
/// Unchecked mode wraps intermediate products mod 2^256.
std::shared_ptr<awst::Expression> buildBigUIntExp(
	TypeMapper& _types,
	bool _isUnchecked,
	std::shared_ptr<awst::Expression> _base,
	std::shared_ptr<awst::Expression> _exp,
	awst::SourceLocation const& _loc);

/// `(a + 2^256 - b) % 2^256`. In checked mode also prepends `assert(a >= b)`.
std::shared_ptr<awst::Expression> buildWrappingSubtract(
	ContractContext& _ctx,
	bool _isUnchecked,
	std::shared_ptr<awst::Expression> _left,
	std::shared_ptr<awst::Expression> _right,
	awst::SourceLocation const& _loc);

/// Signed intN div/mod — the SINGLE implementation shared by direct `a/b`
/// (SolBinaryOperation) and compound `x/=b` (SolIntegerBuilder). Computes on the
/// absolute values then re-applies the sign (dividend sign for mod, XOR of signs
/// for div), emits the `intN.min / -1` overflow guard (div + checked only), and
/// narrows the result to the result type's native width. Self-contained: the
/// guard rides in a comma expression, so it composes anywhere (no pre-effect).
///
/// PRECONDITION: `_left` / `_right` are canonical 256-bit two's-complement biguint
/// values — callers sign-extend each operand from ITS OWN width first
/// (`IntCoercion::signExtendToUint256`). `_resultBits` is the result type width
/// (the guard's INT_MIN boundary + the final narrow: <=64 → uint64, else biguint).
/// `_checked` gates the div-overflow guard (division by zero always traps in the
/// biguint FloorDiv/Mod opcode, matching EVM, so it needs no explicit assert).
/// Signed intN div/mod for N <= 64 on 64-bit two's complement uint64 carriers (each
/// operand sign-extended from its own width): the same results, guard and narrowing as
/// buildSignedModDiv, in uint64 arithmetic. One shared body per (operation, width, checked),
/// also for a constant right operand.
std::shared_ptr<awst::Expression> buildSignedModDiv64(
	TypeMapper& _types,
	std::shared_ptr<awst::Expression> _left,
	std::shared_ptr<awst::Expression> _right,
	BuilderBinaryOp _op,
	unsigned _resultBits,
	bool _checked,
	awst::SourceLocation const& _loc);

/// Signed `>>` of a 64-bit two's complement uint64 carrier by a uint64 amount (any value:
/// 63 and above fill with the sign); the result stays canonical. One shared body, also for a
/// constant amount.
std::shared_ptr<awst::Expression> buildArithmeticShiftRight64(
	TypeMapper& _types,
	std::shared_ptr<awst::Expression> _value,
	std::shared_ptr<awst::Expression> _shiftAmt,
	awst::SourceLocation const& _loc);

std::shared_ptr<awst::Expression> buildSignedModDiv(
	TypeMapper& _types,
	std::shared_ptr<awst::Expression> _left,
	std::shared_ptr<awst::Expression> _right,
	BuilderBinaryOp _op,
	unsigned _resultBits,
	bool _checked,
	awst::SourceLocation const& _loc);

/// Signed integer add/sub/mul (_op ∈ {Add,Sub,Mult}): mod-2^N two's-complement result +
/// (checked) the signed-overflow assert + sub-256 canonicalisation to 256-bit two's complement
/// (≤64-bit results truncate to uint64). The signed counterpart of the raw biguint ops — shared by
/// SolBinaryOperation (`a+b`) and the compound path (`x+=d`, via SolIntegerBuilder::binary_op).
std::shared_ptr<awst::Expression> buildSignedArithmetic(
	ContractContext& _ctx,
	bool _isUnchecked,
	BuilderBinaryOp _op,
	std::shared_ptr<awst::Expression> _left,
	std::shared_ptr<awst::Expression> _right,
	unsigned _bits,
	awst::SourceLocation const& _loc);

} // namespace puyasol::builder
