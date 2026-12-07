/// @file SolVariableDeclaration.cpp

#include "builder/ast/stmts/SolVariableDeclaration.h"
#include "builder/types/EncodedSize.h"
#include "builder/solc/SourceAnalysis.h"
#include "builder/storage/slot/SlotHandleAccess.h"
#include "builder/ast/MemoryOperand.h"
#include "builder/ast/ResolvedOperand.h"
#include "builder/memory/MemoryReference.h"
#include "builder/ast/exprs/SolIndexAccess.h"
#include "builder/ast/exprs/SolTupleExpression.h"
#include "builder/solc/SolcFacts.h"
#include "builder/yul/AssemblyBoundary.h"
#include "builder/memory/CalldataReference.h"
#include "builder/storage/slot/EvmSlotLowering.h"
#include "builder/context/ContractContext.h"
#include "builder/types/TypeMapper.h"
#include "builder/memory/EvmMemoryCodec.h"
#include "builder/types/TypeCoercion.h"
#include "builder/types/ConversionPlan.h"
#include "builder/solc/SolcTypes.h"
#include <libsolutil/Assertions.h>

namespace puyasol::builder
{

using namespace solidity::frontend;

bool bindMemoryValue(BlockContext& _blk, VariableDeclaration const& _decl, std::shared_ptr<awst::Expression> _value,
	awst::SourceLocation const& _loc, std::vector<std::shared_ptr<awst::Statement>>& _out)
{
	if (!_blk.typeMapper().program().memoryRepresentation.usesPointer(_decl)) return false;
	if (_value->wtype == awst::WType::uint64Type())
	{
		_blk.scope.bindMemory(_decl, std::move(_value), _loc, _out);
		return true;
	}
	auto name = awst::generatedName("__blobagg_off_") + std::to_string(_decl.id());
	// A value bound to a variable held by reference: a call's result or a tuple component that is a value. An
	// initial value that may not fit comes as its pointer (MemoryOperand::buildMemoryReference) or as its
	// storage slot (copyFromStorage), not as a value.
	if (!spillEvmMemoryValue(_blk.typeMapper(), _decl.type(), std::move(_value), name, _loc, _out, OneValue::held()))
		throw SizeError("Cannot preserve local memory reference");
	_blk.scope.bindings.arenaAggregates.set(_decl.id(), std::move(name));
	return true;
}

// ── toAwst binding rungs: each handles one declaration shape and returns
// true when it consumed the declaration (including error early-outs). ──────

bool SolVariableDeclaration::tryCalldataReferenceBinding(
	VariableDeclaration const& decl,
	Expression const* initialValue,
	std::vector<std::shared_ptr<awst::Statement>>& result)
{
	if (decl.referenceLocation() != VariableDeclaration::Location::CallData || !m_blk.fn.hasCalldataFrame) return false;
	auto reference = initialValue ? ResolvedOperand(m_blk.builderCtx(), m_blk.scope, *initialValue, m_loc).coordinates()
		: CalldataReference::unpack(decl.type(), TypeCoercion::makeDefaultValue(calldataReferenceType(m_blk.typeMapper().program().narrowCalldata), m_loc), m_loc);
	if (!reference) throw SizeError("calldata reference initializer has no preserved input coordinates");
	reference->bind(m_blk.builderCtx(), decl, m_loc);
	m_blk.builderCtx().appendEffectsTo(result);
	return true;
}

bool SolVariableDeclaration::tryStorageLocalPointer(
	VariableDeclaration const& decl,
	Expression const* initialValue,
	std::vector<std::shared_ptr<awst::Statement>>& result)
{
	// A storage-pointer local IS a biguint slot.
	// Resolve the initializer's slot on the AST (building the aggregate
	// value would be wrong/rejected) and bind `name = slot`.
	if (decl.referenceLocation() != VariableDeclaration::Location::Storage)
		return false;
	auto loc = m_blk.makeLoc(decl.location());
	EvmSlotLowering low(m_blk.builderCtx(), m_blk.scope, loc);
	auto addr = initialValue ? ResolvedOperand(m_blk.builderCtx(), m_blk.scope, *initialValue, loc).place(/*_held=*/false)
		: std::nullopt;
	if (initialValue && !addr)
		return true;   // error already logged
	auto target = awst::makeVarExpression(
		m_blk.scope.awstVarName(decl), m_blk.typeMapper().mapCarrier(decl), loc);
	m_blk.scope.bindings.slotStorageRefs.set(decl.id(), target);
	auto binding = awst::makeAssignmentStatement(std::move(target),
		addr ? addr->slot : std::shared_ptr<awst::Expression>(awst::makeBiguintConstant("0", loc)), loc);
	// pre-statements (bounds asserts, key pins) BEFORE the binding
	awst::appendAll(result, m_blk.builderCtx().takePreEffects());
	result.push_back(std::move(binding));
	awst::appendAll(result, m_blk.builderCtx().takePostEffects());
	return true;
}

/// Lower once using the declared solc type, including for array literals.
std::shared_ptr<awst::Expression> SolVariableDeclaration::buildInitValue(
	VariableDeclaration const& decl,
	Expression const* initialValue,
	awst::WType const*& type)
{
	auto& ctx = m_blk.builderCtx();
	if (!initialValue)
		return defaultDeclarationValue(m_blk.typeMapper(), decl, m_loc, ctx.preEffects());
	if (auto copy = assemblyScalarCopy(ctx, decl, *initialValue, m_loc)) return copy;
	return convertInitValue(decl, ctx.pinIfWriteBacks(ctx.lower(*initialValue), m_loc),
		initialValue->annotation().type, type);
}

/// Both scalar and destructured initializers use solc's source/destination
/// types, with physical storage handles materialized only for value bindings.
std::shared_ptr<awst::Expression> SolVariableDeclaration::convertInitValue(
	VariableDeclaration const& decl, std::shared_ptr<awst::Expression> value,
	solidity::frontend::Type const* sourceType, awst::WType const* type)
{
	if (isAssemblyScalarCopy(value->wtype)) return value;
	if (auto const* tuple = typeAs<TupleType>(sourceType);
		tuple && tuple->components().size() == 1) sourceType = tuple->components().front();
	if (auto reference = CalldataReference::unpack(sourceType, value, m_loc))
		value = reference->read(m_blk.builderCtx(), m_loc);
	if (decl.referenceLocation() != VariableDeclaration::Location::Storage)
		value = EvmSlotLowering::materializeRefValue(
			m_blk.builderCtx(), m_blk.scope, std::move(value), sourceType, type, m_loc);
	return convertValue(sourceType, decl.type(), type, ConversionContext::Initialization,
		std::move(value), m_loc, &m_blk.builderCtx().preEffects());
}

void SolVariableDeclaration::bindValue(
	VariableDeclaration const& decl, std::shared_ptr<awst::Expression> value, awst::WType const* type,
	std::vector<std::shared_ptr<awst::Statement>>& result)
{
	if (!value) return; // lowering already reported the error
	m_blk.builderCtx().appendEffectsTo(result);
	if (auto store = writeAssemblyScalar(m_blk.scope, m_blk.typeMapper(), decl, value, m_loc))
	{
		result.push_back(std::move(store));
		return;
	}
	if (bindMemoryValue(m_blk, decl, value, m_loc, result)) return;
	result.push_back(awst::makeAssignmentStatement(
		awst::makeVarExpression(m_blk.scope.awstVarName(decl), type, m_blk.makeLoc(decl.location())),
		std::move(value), m_loc));
}

/// Tuple destructuring `(a, b) = expr;`: the RHS evaluates once into a temp; each binding reads its item.
void SolVariableDeclaration::buildTupleDestructuring(
	Expression const* initialValue,
	std::vector<std::shared_ptr<awst::Statement>>& result)
{
	auto const& declarations = m_node.declarations();
	std::vector<VariableDeclaration const*> bindings;
	for (auto const& declaration: declarations) bindings.push_back(declaration.get());
	auto& ctx = m_blk.builderCtx();
	auto rhsExpr = ctx.pinIfWriteBacks(ctx.lowerOperand([&] {
		return SolTupleExpression::buildBindingRhs(ctx, *initialValue, bindings);
	}), m_loc);
	if (!rhsExpr) return;
	m_blk.builderCtx().appendEffectsTo(result);

	auto const* tupleType = rhsExpr->wtype;
	std::string tempName = awst::generatedName("__tuple_destruct_") + std::to_string(m_node.id());
	auto tempTarget = awst::makeVarExpression(tempName, tupleType, m_loc);
	result.push_back(awst::makeAssignmentStatement(
		std::move(tempTarget), std::move(rhsExpr), m_loc));

	// Per-element SOURCE Solidity types (RHS tuple / multi-return call),
	// for signed sub-word widening below.
	auto const* rhsSolTuple = typeAs<solidity::frontend::TupleType>(
		initialValue->annotation().type);
	auto const* wtupleType = wtypeAs<awst::WTuple>(tupleType);
	solAssert(rhsSolTuple && rhsSolTuple->components().size() == declarations.size()
		&& wtupleType && wtupleType->types().size() == declarations.size(),
		"tuple initializer shape changed during lowering");

	for (size_t i = 0; i < declarations.size(); ++i)
	{
		if (!declarations[i]) continue;
		auto const& decl = *declarations[i];
		// A STORAGE-located destructured var is its slot handle (the RHS
		// component already is one).
		auto* type = m_blk.typeMapper().mapCarrier(decl);
		if (decl.referenceLocation() == solidity::frontend::VariableDeclaration::Location::Storage)
			m_blk.scope.bindings.slotStorageRefs.set(decl.id(), awst::makeVarExpression(
				m_blk.scope.awstVarName(decl), type,
				m_blk.makeLoc(decl.location())));

		// Extract with the slot's ACTUAL wtype (the RHS element type), then
		// coerce to the declared type. Extracting with the declared type
		// would mislabel the slot and skip all coercion — `(int128 a,) =
		// (int8Val,)` would bind the raw uint64-backed 0xFF as +255 instead of
		// sign-extending to -1.
		auto const* slotType = wtupleType->types()[i];
		auto baseRef = awst::makeVarExpression(tempName, tupleType, m_loc);
		std::shared_ptr<awst::Expression> itemExpr = awst::makeTupleItem(
			std::move(baseRef), static_cast<int>(i), slotType, m_loc);

		auto const* sourceType = rhsSolTuple->components().at(i);
		if (auto reference = CalldataReference::unpack(decl.type(), itemExpr, m_loc);
			reference && decl.referenceLocation() == VariableDeclaration::Location::CallData)
		{
			reference->bind(ctx, decl, m_loc);
			ctx.appendEffectsTo(result);
			continue;
		}
		if (m_blk.fn.hasCalldataFrame && decl.referenceLocation() == VariableDeclaration::Location::CallData)
			throw SizeError("calldata reference initializer has no preserved input coordinates");
		if (m_blk.typeMapper().program().memoryRepresentation.usesPointer(decl)
			&& slotType == awst::WType::uint64Type())
		{
			m_blk.scope.bindMemory(decl, std::move(itemExpr), m_loc, result);
			continue;
		}
		// A storage component is its slot: its copy goes to the arena (streamed when it may not fit one value).
		if (m_blk.typeMapper().program().memoryRepresentation.usesPointer(decl) && sourceType
			&& !sourceType->isValueType() && sourceType->dataStoredIn(DataLocation::Storage)
			&& decl.type()->dataStoredIn(DataLocation::Memory))
		{
			auto offset = MemoryReference::copyFromStorage(ctx, m_blk.scope, std::move(itemExpr), sourceType,
				decl.type(), m_loc);
			ctx.appendEffectsTo(result);
			m_blk.scope.bindMemory(decl, std::move(offset), m_loc, result);
			continue;
		}
		itemExpr = convertInitValue(decl, std::move(itemExpr), sourceType, type);
		bindValue(decl, std::move(itemExpr), type, result);
	}
}

std::vector<std::shared_ptr<awst::Statement>> SolVariableDeclaration::toAwst()
{
	std::vector<std::shared_ptr<awst::Statement>> result;
	auto const& declarations = m_node.declarations();
	auto const* initialValue = m_node.initialValue();
	if (initialValue) initialValue = &SolcFacts::unparenthesized(*initialValue);

	if (declarations.size() == 1 && declarations[0])
	{
		auto const& decl = *declarations[0];
		auto* type = m_blk.typeMapper().mapCarrier(decl);

		if (tryCalldataReferenceBinding(decl, initialValue, result))
			return result;

		if (tryStorageLocalPointer(decl, initialValue, result))
			return result;

		if (m_blk.typeMapper().program().memoryRepresentation.usesPointer(decl))
		{
			auto& ctx = m_blk.builderCtx();
			auto offset = initialValue
				? ResolvedOperand(ctx, m_blk.scope, *initialValue, m_loc).address(decl.type()).offset
				: defaultDeclarationValue(m_blk.typeMapper(), decl, m_loc, ctx.preEffects());
			ctx.appendEffectsTo(result);
			m_blk.scope.bindMemory(decl, std::move(offset), m_loc, result);
			return result;
		}
		auto value = buildInitValue(decl, initialValue, type);
		bindValue(decl, std::move(value), type, result);
	}
	else if (declarations.size() > 1 && initialValue)
		buildTupleDestructuring(initialValue, result);

	return result;
}

} // namespace puyasol::builder
