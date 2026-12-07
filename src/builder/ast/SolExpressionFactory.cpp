/// @file SolExpressionFactory.cpp
/// Picks the lowering of a FunctionCall or MemberAccess node from solc's
/// annotations: FunctionCallKind + FunctionType::Kind for calls, the referenced
/// declaration and the base type for members.

#include "builder/ast/SolExpression.h"
#include "builder/ast/SolMemberAccess.h"
#include "builder/ast/SolFunctionCall.h"
#include "builder/solc/CallPlan.h"
#include "builder/avm/EvmFeaturePolicy.h"
#include "builder/types/ApplicationTarget.h"
#include "builder/calls/Arc4Stdlib.h"
#include "builder/calls/AsaIntrinsics.h"
#include "builder/calls/FunctionPointerBuilder.h"
#include "builder/calls/CallResolver.h"
#include "builder/types/TypeMapper.h"
#include "builder/ast/calls/SolAbiEncode.h"
#include "builder/ast/calls/SolArrayMethod.h"
#include "builder/ast/calls/SolInternalCall.h"
#include "builder/ast/calls/SolExternalCall.h"
#include "builder/ast/calls/InnerCallHandlers.h"
#include "builder/solc/SolcFacts.h"
#include "builder/ast/calls/SolNewExpression.h"
#include "builder/solc/SolcTypes.h"
#include "Logger.h"

#include <libsolidity/ast/ASTAnnotations.h>

namespace puyasol::builder
{

std::shared_ptr<awst::Expression> lowerFunctionCall(ContractContext& _ctx,
	solidity::frontend::FunctionCall const& _node)
{
	using FunctionCallKind = solidity::frontend::FunctionCallKind;
	using Kind = solidity::frontend::FunctionType::Kind;

	auto callKind = *_node.annotation().kind;

	// High-level classification
	switch (callKind)
	{
	case FunctionCallKind::TypeConversion:
		return SolFunctionCall(_ctx, _node).lowerTypeConversion();

	case FunctionCallKind::StructConstructorCall:
		return SolFunctionCall(_ctx, _node).lowerStructConstruction();

	case FunctionCallKind::FunctionCall:
		break; // fall through to FunctionType::Kind dispatch below
	}

	auto const unhandled = [&] {
		auto loc = _ctx.makeLoc(_node.location());
		Logger::instance().error("unhandled function call kind", loc);
		return awst::makeVoidConstant(loc);
	};

	// Get the resolved function type for detailed dispatch
	auto const* funcType = typeAs<solidity::frontend::FunctionType>(
		_node.expression().annotation().type);
	if (!funcType)
		return unhandled();

	// Solc's resolved call kind and mutability cover direct calls, getters,
	// call options, and external function pointers without syntax heuristics.
	// A static call to a precompile at a constant address runs in this program: no inner call goes unenforced.
	auto const staticPrecompile = [&] {
		auto const* member = SolcFacts::expressionAs<solidity::frontend::MemberAccess>(
			&SolcFacts::functionExpression(_node.expression()));
		return member && detectPrecompileAddress(member->expression()).has_value();
	};
	if ((funcType->kind() == Kind::BareStaticCall && !staticPrecompile())
		|| (funcType->kind() == Kind::External
			&& funcType->stateMutability() <= solidity::frontend::StateMutability::View))
		EvmFeaturePolicy::report(EvmFeature::StaticCall, _ctx.typeMapper.profile(),
			_ctx.makeLoc(_node.location()));

	switch (funcType->kind())
	{
	// ── Builtins ──
	case Kind::Require:
	case Kind::Assert:
		return SolFunctionCall(_ctx, _node).lowerRequireAssert();

	case Kind::Revert:
		return SolFunctionCall(_ctx, _node).lowerRevert();

	case Kind::KECCAK256:
	case Kind::SHA256:
	case Kind::AddMod:
	case Kind::MulMod:
	case Kind::GasLeft:
	case Kind::Selfdestruct:
	case Kind::BlockHash:
	case Kind::ECRecover:
	case Kind::ERC7201:
	// blobhash(n) — EIP-4844; AVM has no blobs → hard error (lowerBuiltin).
	case Kind::BlobHash:
	// No AVM RIPEMD-160 opcode; lowerBuiltin synthesizes via Ripemd160Builder.
	case Kind::RIPEMD160:
		return SolFunctionCall(_ctx, _node).lowerBuiltin();

	// ── ABI ──
	case Kind::ABIEncode:
	case Kind::ABIEncodePacked:
	case Kind::ABIEncodeWithSelector:
	case Kind::ABIEncodeCall:
	case Kind::ABIEncodeWithSignature:
		return SolAbiEncode(_ctx, _node).toAwst();

	case Kind::ABIDecode:
		return SolFunctionCall(_ctx, _node).lowerAbiDecode();

	// ── Address calls ──
	case Kind::BareCall:
	case Kind::BareCallCode:
	case Kind::BareStaticCall:
	case Kind::BareDelegateCall:
	case Kind::Transfer:
	case Kind::Send:
		return SolFunctionCall(_ctx, _node).lowerBareCall(funcType->kind());

	// ── Array methods ──
	case Kind::ArrayPush:
	case Kind::ArrayPop:
		return SolArrayMethod(_ctx, _node).toAwst();

	// ── Type operations ──
	case Kind::Wrap:
	case Kind::Unwrap:
		return SolFunctionCall(_ctx, _node).lowerWrapUnwrap();

	case Kind::ObjectCreation:
		return SolNewExpression(_ctx, _node).toAwst();

	case Kind::Event:
		// Events are handled as statements in SolEmitStatement.cpp.
		// Kind::Event FunctionCalls are not reached in practice.
		return unhandled();

	// An error's call is the operand of `revert` or of `require`, which lower it themselves.
	case Kind::Error:
		return unhandled();

	// type(X): a void placeholder; the member access that follows (lowerMetaTypeMember) resolves it.
	case Kind::MetaType:
		return awst::makeVoidConstant(_ctx.makeLoc(_node.location()));

	// ── Regular calls ──
	case Kind::Internal:
		return SolInternalCall(_ctx, _node).toAwst();

	case Kind::External:
	case Kind::DelegateCall:
	{
		// Self-calls included: a real CALL through a copy of this program.
		// A linked library's public/external function: a DELEGATECALL to its app.
		if (funcType->kind() == Kind::DelegateCall && SolExternalCall::linkedLibrary(_ctx.typeMapper.profile(), _node))
			return SolExternalCall(_ctx, _node).toAwst();
		// A library function (solc's DELEGATECALL kind) or a function pointer is an internal call.
		if (auto const plan = planCall(_node); plan.isFunctionPointer
			|| (plan.declaration && plan.declaration->annotation().contract
				&& plan.declaration->annotation().contract->isLibrary()))
			return SolInternalCall(_ctx, _node).toAwst();
		return SolExternalCall(_ctx, _node).toAwst();
	}

	case Kind::Creation:
		// Contract creation via new Contract(args) — inner app create
		return SolNewExpression(_ctx, _node).toAwst();

	// `f.gas(g)` / `f.value(v)` were removed in 0.7, and a declaration is never called.
	case Kind::SetGas:
	case Kind::SetValue:
	case Kind::Declaration:
		solAssert(false, "unreachable function-call kind");
		break;

	// ── Misc ──
	case Kind::BytesConcat:
	case Kind::StringConcat:
		return SolAbiEncode(_ctx, _node).toAwst();
	}

	return unhandled();
}

std::shared_ptr<awst::Expression> lowerMemberAccess(ContractContext& _ctx,
	solidity::frontend::MemberAccess const& _node)
{
	using namespace solidity::frontend;

	std::string member = _node.memberName();
	auto const& baseExpr = _node.expression();
	auto const* baseType = baseExpr.annotation().type;

	// solc owns builtin identity; local variables may legally shadow these names.
	if (auto const* magic = typeAs<MagicType>(baseType);
		magic && (magic->kind() == MagicType::Kind::Block
			|| magic->kind() == MagicType::Kind::Message
			|| magic->kind() == MagicType::Kind::Transaction))
		return SolMemberAccess(_ctx, _node).lowerIntrinsic();

	// 2. Enum value: MyEnum.Value
	if (dynamic_cast<EnumValue const*>(_node.annotation().referencedDeclaration))
		return SolMemberAccess(_ctx, _node).lowerEnumValue();

	// Struct fields are declarations, even when their names match built-ins.
	if (typeAs<StructType>(baseType))
		if (dynamic_cast<VariableDeclaration const*>(_node.annotation().referencedDeclaration))
			return SolMemberAccess(_ctx, _node).lowerField();

	// 3. Selector: f.selector, E.selector
	auto const* selectorType = baseType;
	if (auto const* meta = typeAs<TypeType>(selectorType))
		selectorType = meta->actualType();
	if (member == "selector" && typeAs<FunctionType>(selectorType))
		return SolMemberAccess(_ctx, _node).lowerSelector();

	// 4. Event member access, constant inlining, a state variable via its contract name (`C.x`), and a
	//    module-aliased contract ref (`import "x" as M; M.L`): as a VALUE (`address(M.L)`) the --delegatable
	//    library address, else a hard error; `M.L.f(...)` calls dispatch through SolInternalCall's resolver.
	auto const* declaration = _node.annotation().referencedDeclaration;
	if (auto const* variable = dynamic_cast<VariableDeclaration const*>(declaration);
		(variable && ((variable->isConstant() && variable->value()) || variable->isStateVariable()))
		|| dynamic_cast<EventDefinition const*>(declaration) || dynamic_cast<ContractDefinition const*>(declaration))
		return SolMemberAccess(_ctx, _node).lowerConstant();

	// 5. type(X).max / type(X).min / type(C).name / type(I).interfaceId
	//    type(C).creationCode / type(C).runtimeCode (hard error: EVM bytecode
	//    has no AVM meaning; routed here so the policy diagnostic fires)
	//    The base decides, not the member's name: a library or contract may declare a function called
	//    `max` or `name` (`Math.max`), and solc gives `type(X)` no other members than these.
	if (auto const* magic = typeAs<MagicType>(baseType); magic && magic->kind() == MagicType::Kind::MetaType)
		return SolMemberAccess(_ctx, _node).lowerMetaTypeMember();

	// 6. .length on arrays/bytes
	if (member == "length" && (typeAs<ArrayType>(baseType)
		|| typeAs<ArraySliceType>(baseType) || typeAs<FixedBytesType>(baseType)))
		return SolMemberAccess(_ctx, _node).lowerLength();

	// 6b. .address on external function pointer values
	if (auto const* bft = typeAs<FunctionType>(baseType);
		member == "address" && bft && bft->kind() == FunctionType::Kind::External)
		return SolMemberAccess(_ctx, _node).lowerFunctionAddress();

	// 7. Function pointer via contract: C.f used as a value
	if (auto const* refDecl = _node.annotation().referencedDeclaration)
	{
		if (auto const* funcDef = dynamic_cast<FunctionDefinition const*>(refDecl))
		{
			auto const* exprType = _node.annotation().type;
			if (auto const* ft = typeAs<FunctionType>(exprType))
			{
				// A bound function (`x.f`, not called) is no pointer: no variable can hold it.
				if (ft->hasBoundFirstArgument())
					return nullptr;
				if (ft->kind() == FunctionType::Kind::Internal
					|| ft->kind() == FunctionType::Kind::External)
					return SolMemberAccess(_ctx, _node).lowerFunctionPointer(funcDef, ft);
			}
		}
	}

	// 8. Contract member name (token.transfer in abi.encodeCall)
	if (baseType && baseType->category() == Type::Category::Contract)
		return SolMemberAccess(_ctx, _node).lowerConstant();

	// 9. Address properties (.code, .balance)
	if (baseType && baseType->category() == Type::Category::Address)
		return SolMemberAccess(_ctx, _node).lowerAddressProperty();

	// A member that names a struct, enum or user-defined value type (`M.L.S;`) has no value, and its base (a
	// module, a contract or a library) nothing to evaluate. A contract-typed member (`M.L`) is lowered above.
	if (auto const* meta = typeAs<TypeType>(_node.annotation().type);
		meta && !typeAs<ContractType>(meta->actualType()))
		return nullptr;

	// 10. Struct field access (lowerField builds base first to check ARC4Struct).
	return SolMemberAccess(_ctx, _node).lowerField();
}

} // namespace puyasol::builder
