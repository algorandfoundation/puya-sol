#pragma once

#include "builder/context/ContractContext.h"
#include "builder/avm/BuilderOps.h"
#include "awst/Node.h"

#include <libsolidity/ast/Types.h>

#include <memory>

namespace puyasol::builder
{

/// The Solidity types whose operators are built here: integers, bool, address and contract, function
/// pointers, enums, bytesN.
bool hasBuiltinOperators(solidity::frontend::Type const* _type);

/// `left {cmp} right`; null when the two types have no such comparison.
///   integers: all six, signed ordering through the sign bit; enums: all six, range-checked;
///   bool and function pointers (uint64 id or bytes): == and !=;
///   address, contract and bytesN: bytes comparison (bytesN padded to the common width).
std::shared_ptr<awst::Expression> compareValues(ContractContext& _ctx,
	solidity::frontend::Type const* _leftType, std::shared_ptr<awst::Expression> _left,
	solidity::frontend::Type const* _rightType, std::shared_ptr<awst::Expression> _right,
	BuilderComparisonOp _op, awst::SourceLocation const& _loc);

/// `left {op} right` for integers and bytesN; null when the two types have no such operation.
std::shared_ptr<awst::Expression> binaryOperation(ContractContext& _ctx,
	solidity::frontend::Type const* _leftType, std::shared_ptr<awst::Expression> _left,
	solidity::frontend::Type const* _rightType, std::shared_ptr<awst::Expression> _right,
	BuilderBinaryOp _op, awst::SourceLocation const& _loc);

/// The right operand of a shift or an exponentiation keeps its own type, a literal its mobile type: only the left
/// operand takes the type of the operation (`_operation`). Carries `_value` in that type and returns the type.
solidity::frontend::Type const* ownTypedRightOperand(ContractContext& _ctx,
	solidity::frontend::Type const* _operation, solidity::frontend::Type const* _type,
	std::shared_ptr<awst::Expression>& _value, awst::SourceLocation const& _loc);

/// `{op} operand` for Token::Not (bool), Token::Sub and Token::BitNot (integers); null otherwise.
std::shared_ptr<awst::Expression> unaryOperation(ContractContext& _ctx,
	solidity::frontend::Type const* _type, std::shared_ptr<awst::Expression> _operand,
	Token _op, awst::SourceLocation const& _loc);

/// `arr[i]` for a typed array (not bytes/string): the bounds-checked element, decoded if
/// needed; a read (not `_place`) also validates enums and sign-extends. Null without an element type.
std::shared_ptr<awst::Expression> indexArray(ContractContext& _ctx, solidity::frontend::ArrayType const* _arrayType,
	std::shared_ptr<awst::Expression> _base, std::shared_ptr<awst::Expression> _index,
	awst::SourceLocation const& _loc, bool _place);

} // namespace puyasol::builder
