/// @file SolIdentifier.cpp — variable/constant/state variable resolution.

#include "builder/ast/exprs/SolIdentifier.h"
#include "builder/avm/ExecutionContext.h"
#include "builder/storage/slot/EvmSlotLowering.h"
#include "builder/memory/EvmMemoryCodec.h"
#include "builder/calls/FunctionPointerBuilder.h"
#include "builder/solc/SolcFacts.h"
#include "builder/yul/AssemblyBoundary.h"
#include "builder/memory/CalldataReference.h"
#include "builder/storage/StorageMapper.h"
#include "builder/storage/TransientStorage.h"
#include "builder/types/TypeMapper.h"
#include "builder/solc/SourceAnalysis.h"
#include "builder/solc/SolcTypes.h"

#include <libsolidity/ast/AST.h>

namespace puyasol::builder
{

using namespace solidity::frontend;

SolIdentifier::SolIdentifier(
	ContractContext& _ctx,
	Identifier const& _node)
	: SolExpression(_ctx, _node), m_ident(_node)
{
}

namespace
{

// Bare `this` is contract-typed (solc). Every contract value, `this` included, is
// the application's one Solidity address `bzero(24) ++ itob(appId)`, the same
// value as `address(this)` (ExecutionContext::thisAddress): external calls
// recover the app id from the last 8 bytes, and `.balance` or a payment resolves
// it to the escrow (ApplicationTarget::account).
std::shared_ptr<awst::Expression> buildThisValue(ProgramPlan const& program, awst::SourceLocation const& loc)
{
	return ExecutionContext::thisAddress(program, awst::WType::accountType(), loc);
}

// A storage-located local/param IS its biguint
// slot handle (bound at declaration / by the call convention).
bool isSlotStorageLocal(VariableDeclaration const& varDecl)
{
	return !varDecl.isStateVariable()
		&& (varDecl.isLocalVariable() || varDecl.isCallableOrCatchParameter())
		&& varDecl.referenceLocation() == VariableDeclaration::Location::Storage;
}

// Arena-backed aggregate: variable travels as a uint64 base offset into the
// memory arena (field/index access go through SolIndexAccess). A bare
// value-use reads the value out of the arena; the offset is the fallback when
// it cannot be materialised.
// (In assembly the AssemblyBuilder resolves it to the offset via
// arenaOffsetVars — this path is the OUTSIDE-asm value-use.)
std::shared_ptr<awst::Expression> tryArenaAggregateValue(
	ContractContext& ctx, Context& scope,
	VariableDeclaration const& varDecl, awst::SourceLocation const& loc)
{
	auto off = scope.bindings.arenaAggregates.get(varDecl.id());
	if (off.empty())
		return nullptr;
	auto const* vt = ctx.typeMapper.map(varDecl.type());
	if (auto value = builder::materializeEvmMemoryValue(
			ctx.typeMapper, varDecl.type(), vt, awst::makeVarExpression(off, awst::WType::uint64Type(), loc), loc))
		return value;
	return awst::makeVarExpression(
		off, awst::WType::uint64Type(), loc);
}

// State-variable read. Caller guards isStateVariable().
std::shared_ptr<awst::Expression> buildStateVarRead(
	ContractContext& ctx, Context& scope, Identifier const& ident,
	VariableDeclaration const& varDecl, awst::SourceLocation const& loc)
{
	auto* type = ctx.typeMapper.map(varDecl.type());

	if (!varDecl.isConstant() && !varDecl.immutable()
		&& varDecl.referenceLocation() != VariableDeclaration::Location::Transient)
		return EvmSlotLowering(ctx, scope, loc).readStateVariable(ident, varDecl);

	// Transient state vars: packed words in the transient boxes
	// (the words asm tload/tstore use).
	if (varDecl.referenceLocation() == VariableDeclaration::Location::Transient
		&& ctx.transientStorage && ctx.transientStorage->isTransient(varDecl))
	{
		if (auto read = ctx.transientStorage->buildRead(varDecl, loc))
			return read;
	}

	return ctx.storageMapper.createStateRead(ctx.storageMapper.immutableKey(varDecl), type, loc, !scope.isInConstructor());
}

// Regular local variable.
std::shared_ptr<awst::Expression> buildLocalVarExpression(
	ContractContext& ctx, Context& scope, Declaration const* decl,
	solidity::frontend::Type const* solType,
	awst::SourceLocation const& loc)
{
	// Only a variable has a value of its own. Any other declaration kind here
	// is a stray value (`L;`, `E;`, a struct name as a statement) or a use solc
	// already rejects: no value, never an unbound name.
	auto const* vd = dynamic_cast<VariableDeclaration const*>(decl);
	if (!vd)
		return awst::makeVoidConstant(loc);
	auto const* type = ctx.typeMapper.map(vd->type());
	if ((!type || type == awst::WType::voidType()) && solType)
		type = ctx.typeMapper.map(solType);
	return awst::makeVarExpression(scope.awstVarName(*vd), type, loc); // renamed for shadowing
}

} // anonymous namespace

std::shared_ptr<awst::Expression> SolIdentifier::toAwst()
{
	if (SolcFacts::isThis(m_ident))
		return buildThisValue(m_ctx.typeMapper.program(), m_loc);

	auto const* decl = m_ident.annotation().referencedDeclaration;
	if (auto const* library = dynamic_cast<ContractDefinition const*>(decl);
		library && library->isLibrary() && m_ctx.typeMapper.program().delegatable)
		return ExecutionContext::libraryAddress(m_ctx.typeMapper, library->name(), m_loc);
	if (auto const* variable = dynamic_cast<VariableDeclaration const*>(decl);
		variable && !m_ident.annotation().willBeWrittenTo)
		if (auto word = readAssemblyScalar(m_scope, m_ctx.typeMapper, *variable, m_loc, m_ctx.preEffects()))
			return word;
	// A calldata variable in a calldata frame (a modifier's parameter included) holds only its coordinates: its
	// value is the bytes they designate, as an assembly block may have repointed them (`x.offset := 1`).
	if (auto const* variable = dynamic_cast<VariableDeclaration const*>(decl))
		if (auto reference = CalldataReference::local(m_ctx.scope(), *variable, m_loc))
			return reference->read(m_ctx, m_loc);
	// Remaps: modifier parameters, narrowed loop counters
	if (decl)
		if (auto const* remap = m_scope.bindings.paramRemaps.find(decl->id()))
			return awst::makeVarExpression(remap->name, remap->type, m_loc);

	// Variable references
	if (auto const* varDecl = dynamic_cast<VariableDeclaration const*>(decl))
	{
		if (auto slot = m_scope.bindings.slotStorageRefs.get(varDecl->id()))
			return slot;
		if (isSlotStorageLocal(*varDecl))
		{
			return awst::makeVarExpression(
				m_scope.awstVarName(*varDecl), m_ctx.typeMapper.mapCarrier(*varDecl), m_loc);
		}

		if (auto arenaValue = tryArenaAggregateValue(m_ctx, m_scope, *varDecl, m_loc))
			return arenaValue;

		if (varDecl->isConstant() && varDecl->value())
			return buildConstantValue(*varDecl);

		if (varDecl->isStateVariable())
			return buildStateVarRead(m_ctx, m_scope, m_ident, *varDecl, m_loc);
	}

	// Function pointer reference (identifier used as a value, not a call target):
	// type annotation is FunctionType{Internal/External}.
	if (dynamic_cast<solidity::frontend::FunctionDefinition const*>(decl))
	{
		if (auto const* ft = typeAs<solidity::frontend::FunctionType>(m_solType))
			if (ft->kind() == solidity::frontend::FunctionType::Kind::Internal
				|| ft->kind() == solidity::frontend::FunctionType::Kind::External)
				return FunctionPointerBuilder::buildFunctionReference(m_ctx, SolcFacts::resolveFunction(m_ident, &m_ctx.currentContract), m_loc, ft);
		// Otherwise: function used as call target, fall through.
	}

	return buildLocalVarExpression(m_ctx, m_scope, decl, m_solType, m_loc);
}

} // namespace puyasol::builder
