#pragma once

#include "builder/ast/SolExpression.h"

#include <libsolidity/ast/AST.h>
#include <functional>

namespace puyasol::builder
{

/// A MemberAccess node: its base expression and member name, and one lowering
/// per member construct (lowerMemberAccess picks it).
class SolMemberAccess: public SolExpression
{
public:
	SolMemberAccess(
		ContractContext& _ctx,
		solidity::frontend::MemberAccess const& _node);

	/// Evaluate a function-value projection without discarding receiver, option,
	/// or branch effects. The leaf callback may project metadata directly.
	static std::shared_ptr<awst::Expression> projectFunctionValue(
		ContractContext& ctx, solidity::frontend::Expression const& source,
		awst::WType const* resultType, awst::SourceLocation const& loc,
		std::function<std::shared_ptr<awst::Expression>(solidity::frontend::Expression const&)> const& project);

	/// The member name being accessed.
	std::string const& memberName() const { return m_memberAccess.memberName(); }

	/// The base expression (what's before the dot).
	solidity::frontend::Expression const& baseExpression() const;

	/// msg.sender, block.timestamp, block.difficulty, block.prevrandao, etc.
	/// solc MagicType owns builtin identity. Non-exact environment values are
	/// explicitly classified and lowered through EvmFeaturePolicy.
	std::shared_ptr<awst::Expression> lowerIntrinsic();

	/// MyEnum.Value → integer constant (ordinal index).
	std::shared_ptr<awst::Expression> lowerEnumValue();

	/// Struct field access — ARC4Struct (with decode) and WTuple.
	std::shared_ptr<awst::Expression> lowerField();

	/// f.selector, Error.selector, and Event.selector. Compatibility mode exposes
	/// ARC-4/ARC-28 identities; --evm-selectors exposes Solidity keccak identities.
	std::shared_ptr<awst::Expression> lowerSelector();
	/// Project a selector while preserving receiver/options/branch effects.
	/// abi.encodeCall always requests the canonical Solidity selector.
	static std::shared_ptr<awst::Expression> selectorOf(
		ContractContext&, solidity::frontend::Expression const&, awst::WType const*,
		awst::SourceLocation const&, bool canonical = false);

	/// Library/contract constant inlining: Contract.CONSTANT → inline value.
	/// Also handles event member access placeholders (L.E → VoidConstant).
	/// A contract member none of these lowers is an error, never its name as bytes.
	std::shared_ptr<awst::Expression> lowerConstant();

	/// type(X).max, type(X).min, type(C).name, type(I).interfaceId.
	std::shared_ptr<awst::Expression> lowerMetaTypeMember();

	/// array.length, bytes.length — storage, memory, calldata and slice receivers.
	std::shared_ptr<awst::Expression> lowerLength();

	/// `.address` on an external function pointer value.
	/// Extracts the 8-byte appId prefix from either profile-selected fn-ptr layout
	/// and left-pads it to 32 bytes.
	std::shared_ptr<awst::Expression> lowerFunctionAddress();

	/// C.f used as a value: an internal or external function pointer to `_funcDef`,
	/// of the caller's function type when it is external.
	std::shared_ptr<awst::Expression> lowerFunctionPointer(
		solidity::frontend::FunctionDefinition const* _funcDef,
		solidity::frontend::FunctionType const* _callerFuncType = nullptr);

	/// address.code, address.balance, etc.
	std::shared_ptr<awst::Expression> lowerAddressProperty();
	enum class CodeProperty { Bytes, Size, Hash };
	/// Shared receiver evaluation and AVM adaptation for .code/.code.length/.codehash.
	static std::shared_ptr<awst::Expression> buildCodeMetadata(
		ContractContext& _ctx, Context& _scope,
		solidity::frontend::Expression const& _address, CodeProperty _property,
		awst::SourceLocation const& _loc);

protected:
	solidity::frontend::MemberAccess const& m_memberAccess;
};

} // namespace puyasol::builder
