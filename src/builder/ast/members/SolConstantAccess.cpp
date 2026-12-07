/// @file SolConstantAccess.cpp
/// Contract/library constant inlining, event member access, contract member names.

#include "builder/ast/SolMemberAccess.h"
#include "Logger.h"
#include "builder/avm/ExecutionContext.h"
#include "builder/solc/SourceAnalysis.h"

#include "builder/avm/EvmFeaturePolicy.h"
#include "builder/storage/slot/EvmSlotLowering.h"
#include "builder/storage/TransientStorage.h"
#include "builder/storage/StorageMapper.h"
#include "builder/calls/FunctionPointerBuilder.h"
#include "builder/solc/SolcTypes.h"
#include <libsolidity/ast/AST.h>

namespace puyasol::builder
{

using namespace solidity::frontend;

std::shared_ptr<awst::Expression> SolMemberAccess::lowerConstant()
{
	auto const* refDecl = m_memberAccess.annotation().referencedDeclaration;

	// Event member access: L.E → VoidConstant placeholder (for .selector)
	if (dynamic_cast<EventDefinition const*>(refDecl))
		return awst::makeVoidConstant(m_loc);

	// Constant inlining: Contract.CONSTANT → inline initializer
	if (auto const* varDecl = dynamic_cast<VariableDeclaration const*>(refDecl))
	{
		if (varDecl->isConstant() && varDecl->value())
			return buildConstantValue(*varDecl);

		// Non-constant state variable: Contract.stateVar → read from storage
		if (varDecl->isStateVariable() && !varDecl->isConstant())
		{
			// Through a contract instance (`this.x`, `c.x`) the member is the public
			// getter as an external function value, not the variable.
			if (auto const* getter = typeAs<FunctionType>(m_memberAccess.annotation().type);
				getter && !typeAs<TypeType>(baseExpression().annotation().type))
				return FunctionPointerBuilder::buildGetterReference(m_ctx, *varDecl, *getter, m_loc,
					FunctionPointerBuilder::receiverAddress(m_ctx, m_memberAccess));
			// `C.x` denotes the same slot as the bare `x`, for every declared type:
			// only immutables keep a named cell.
			if (!varDecl->immutable()
				&& varDecl->referenceLocation()
					!= VariableDeclaration::Location::Transient)
				return EvmSlotLowering(m_ctx, m_scope, m_loc).readStateVariable(m_memberAccess, *varDecl);
			if (m_ctx.transientStorage && m_ctx.transientStorage->isTransient(*varDecl))
				return m_ctx.transientStorage->buildRead(*varDecl, m_loc);
			return m_ctx.storageMapper.createStateRead(m_ctx.storageMapper.immutableKey(*varDecl),
				m_ctx.typeMapper.map(varDecl->type()), m_loc, !m_scope.isInConstructor());
		}
	}

	// A contract member the rungs above do not lower has no value here: an error, never its name as bytes.
	auto const* baseType = baseExpression().annotation().type;
	if (baseType && baseType->category() == Type::Category::Contract)
	{
		Logger::instance().error("contract member '" + memberName() + "' cannot be used as a value here", m_loc);
		return nullptr;
	}

	// Module-aliased contract/library ref (`import "x" as M; M.L`).
	// As a CALL receiver, SolInternalCall dispatches by FunctionDefinition
	// (this value unused). As a VALUE (`address(M.L)`) it is the library's app
	// under --delegatable; otherwise there is no honest AVM identity.
	if (auto const* contractDef = dynamic_cast<ContractDefinition const*>(refDecl);
		contractDef && contractDef->isLibrary() && m_ctx.typeMapper.program().delegatable)
	{
		(void) m_ctx.buildExpr(baseExpression());
		return builder::ExecutionContext::libraryAddress(m_ctx.typeMapper, contractDef->name(), m_loc);
	}
	if (dynamic_cast<ContractDefinition const*>(refDecl))
	{
		builder::EvmFeaturePolicy::report(
			builder::EvmFeature::LibraryAddress,
			m_ctx.typeMapper.profile(), m_loc);

		// Evaluate base for side effects (e.g. `((flag=true) ? M : M).D`).
		(void) m_ctx.buildExpr(baseExpression());

		// Type-correct poison value; policy error prevents output.
		std::vector<unsigned char> zeros(32, 0);
		auto bc = awst::makeBytesConstant(std::move(zeros), m_loc);
		return awst::makeAsAccount(std::move(bc), m_loc);
	}

	return nullptr;
}

} // namespace puyasol::builder
