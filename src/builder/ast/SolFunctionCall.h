#pragma once

#include "builder/ast/SolExpression.h"
#include "builder/calls/CallOperands.h"

#include <libsolidity/ast/AST.h>
#include <libsolidity/ast/Types.h>

namespace puyasol::builder
{

/// A FunctionCall node: the node, its arguments and call options, and one
/// lowering per call construct (lowerFunctionCall picks it). The calls with
/// state of their own (internal, external, `new`, abi.encode*, array methods)
/// derive from it.
class SolFunctionCall: public SolExpression
{
public:
	using Arguments = std::vector<std::shared_ptr<solidity::frontend::Expression const>>;

	SolFunctionCall(
		ContractContext& _ctx,
		solidity::frontend::FunctionCall const& _call);

	/// The function arguments. solc's FunctionCall::arguments() returns a vector
	/// by value, so cache that vector for the lifetime of this wrapper rather than
	/// returning a dangling reference to solc's temporary.
	Arguments const& arguments() const
	{
		return m_arguments;
	}

	/// The unwrapped function expression (strips FunctionCallOptions).
	solidity::frontend::Expression const& funcExpression() const;

	/// Extract {value: X} from FunctionCallOptions, or nullptr if not present.
	/// `narrow`: checked to uint64 here; else as evaluated (a self-call
	/// compares any width with the balance).
	std::shared_ptr<awst::Expression> extractCallValue(bool narrow = true);

	/// require(condition) / require(condition, message) / assert(condition)
	///
	/// Without a revert payload, an AssertExpression in AWST: assert(condition, "message").
	/// With one (a reason string, a custom error, assert's Panic), `if (!condition)` whose
	/// branch logs the encoded payload and fails; a custom error's name is the message.
	std::shared_ptr<awst::Expression> lowerRequireAssert();

	/// revert() / revert("message"); `revert CustomError()` is a RevertStatement.
	///
	/// Translates to assert(false, "message") in AWST; a reason is logged first as its encoded payload.
	std::shared_ptr<awst::Expression> lowerRevert();

	/// Built-in function calls: keccak256, sha256, ripemd160, addmod, mulmod,
	/// gasleft, selfdestruct, blockhash, blobhash, ecrecover, erc7201.
	///
	/// Uses solc-kind builtin dispatch for most and rejects blockhash/blobhash,
	/// whose EVM semantics cannot be represented faithfully on AVM.
	std::shared_ptr<awst::Expression> lowerBuiltin();

	/// abi.decode(data, (types...)): the ARC4 facade envelope, else the EVM ABI.
	std::shared_ptr<awst::Expression> lowerAbiDecode();

	/// address.call(data), address.staticcall(data), address.delegatecall(data),
	/// .call{value: X}("") for payment inner transactions, and address.transfer(amount)
	/// / address.send(amount): tryHandleAddressCall, on solc's call kind, emits the
	/// inner transaction.
	std::shared_ptr<awst::Expression> lowerBareCall(solidity::frontend::FunctionType::Kind _kind);

	/// Type conversion calls: uint256(x), address(y), bytes32(z), etc.
	///
	/// Integer conversions use source/target solc facts in convertValue; enum
	/// conversions remain checked. Other categories have one conversion owner.
	std::shared_ptr<awst::Expression> lowerTypeConversion();

	/// User-defined value type wrap/unwrap: Fr.wrap(x), Fr.unwrap(y).
	/// UDVT and underlying type map to the same WType; wrap converts its argument.
	std::shared_ptr<awst::Expression> lowerWrapUnwrap();

	/// Struct constructor call: MyStruct({field1: val1, field2: val2})
	/// or positional: MyStruct(val1, val2).
	///
	/// Produces a NewStruct using solc's member conversions and ARC4 field encoding.
	std::shared_ptr<awst::Expression> lowerStructConstruction();

protected:
	solidity::frontend::FunctionCall const& m_call;
	Arguments m_arguments;

private:
	/// Handle enum range check: assert(x < numMembers)
	std::shared_ptr<awst::Expression> handleEnumConversion();
};

} // namespace puyasol::builder
