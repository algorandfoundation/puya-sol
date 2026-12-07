#pragma once

#include "builder/context/ContractContext.h"
#include "builder/avm/BuilderOps.h"
#include "awst/Node.h"

#include <libsolidity/ast/Types.h>

namespace puyasol::builder
{

/// `lhs {op} rhs` at a fixed-size bytes type (bytes1..bytes32): `|`, `^`, `&` as a BytesBinaryOperation,
/// `<<` and `>>` by a number of bits. Null for another operator, or a bitwise operand that is not bytes.
std::shared_ptr<awst::Expression> buildFixedBytesBinaryOp(
	ContractContext& _ctx,
	solidity::frontend::FixedBytesType const* _bytesType,
	std::shared_ptr<awst::Expression> lhs,
	std::shared_ptr<awst::Expression> rhs,
	BuilderBinaryOp _op,
	awst::SourceLocation const& _loc);

/// EVM bytesN compares 32-byte LEFT-ALIGNED words: bytes3("abc")==bytes4("abc")
/// is true and "b" > "aa" (0x62.. > 0x6161..). AVM operands are N raw bytes, so
/// right-pad the shorter side to the common declared width — constants fold at
/// compile time (BytesConstant, or the bare 2-byte StringConstant a string
/// literal arrives as); RUNTIME operands pad too, since solc legally widens
/// bytesM→bytesN (`bytes2 a == bytes4 b`). No-op unless a side has a declared
/// width.
void padBytesOperandsToCommonWidth(
	ContractContext& _ctx,
	std::shared_ptr<awst::Expression>& _lhs,
	std::shared_ptr<awst::Expression>& _rhs);

/// Compare byte-backed values after any Solidity fixed-width alignment.
std::shared_ptr<awst::Expression> buildBytesComparison(
	awst::NumericComparison _op,
	std::shared_ptr<awst::Expression> _left,
	std::shared_ptr<awst::Expression> _right,
	awst::SourceLocation const& _loc);

} // namespace puyasol::builder
