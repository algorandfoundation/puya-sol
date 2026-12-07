/// @file SolTupleExpression.cpp — tuple/inline-array expression translation.

#include "builder/ast/exprs/SolTupleExpression.h"
#include "builder/abi/EvmValueCodec.h"
#include "builder/solc/SourceAnalysis.h"
#include "builder/ast/MemoryOperand.h"
#include "builder/ast/ResolvedOperand.h"
#include "builder/memory/MemoryReference.h"
#include "builder/ast/exprs/SolIndexAccess.h"
#include "builder/ast/calls/SolInternalCall.h"
#include "builder/solc/SolcFacts.h"
#include "builder/storage/slot/EvmSlotLowering.h"
#include "builder/ast/values/AssignmentHelper.h"
#include "builder/yul/AssemblyBoundary.h"
#include "builder/memory/CalldataReference.h"
#include "builder/types/TypeMapper.h"
#include "builder/types/ConversionPlan.h"
#include "builder/types/EncodedSize.h"
#include "builder/memory/EvmMemoryCodec.h"
#include "builder/solc/SolcTypes.h"
#include <algorithm>
#include <functional>
// Uses solc AST/Type definitions directly; the hub headers only
// forward-declare them.
#include <libsolidity/ast/AST.h>
#include <libsolidity/ast/ASTVisitor.h>
#include <libsolidity/ast/Types.h>

namespace puyasol::builder
{

namespace
{

/// True when `_expression` writes `_variable` itself (solc marks the reference), not an element of it.
bool rebinds(solidity::frontend::Expression const& _expression, solidity::frontend::Declaration const* _variable)
{
	using namespace solidity::frontend;
	struct Scan: ASTConstVisitor
	{
		Declaration const* variable = nullptr;
		bool found = false;
		bool visit(Identifier const& _identifier) override
		{
			found |= _identifier.annotation().willBeWrittenTo && _identifier.annotation().referencedDeclaration == variable;
			return !found;
		}
	} scan;
	scan.variable = _variable;
	_expression.accept(scan);
	return scan.found;
}

} // namespace

SolTupleExpression::SolTupleExpression(
	ContractContext& _ctx,
	solidity::frontend::TupleExpression const& _node)
	: SolExpression(_ctx, _node), m_tuple(_node)
{
}

std::shared_ptr<awst::Expression> SolTupleExpression::toAwst()
{
	if (m_tuple.isInlineArray())
	{
		if (auto offset = MemoryOperand::resolveArenaOffset(m_ctx, m_scope, m_tuple, m_loc))
			return MemoryReference::readArenaValue(m_ctx, std::move(offset), m_tuple.annotation().type, m_loc);
		auto const* solType = typeAs<solidity::frontend::ArrayType>(m_tuple.annotation().type);
		solAssert(solType, "an inline array without an array type");
		auto const* wtype = m_ctx.typeMapper.map(solType);
		auto const* elementType = awst::arrayElementType(wtype);
		auto const* nativeElement = m_ctx.typeMapper.map(solType->baseType());
		auto result = awst::makeNewArray(wtype, m_loc);
		for (auto const& component: m_tuple.components())
		{
			solAssert(component, "an inline array with an empty component");
			auto lowered = m_ctx.lowerOperand([&] {
				// `[p, q]` of storage pointers is an array of copies (solc converts each element to memory).
				auto value = EvmSlotLowering::convertOperand(m_ctx, m_scope, m_ctx.buildExpr(*component),
					component->annotation().type, solType->baseType(), nativeElement, ConversionContext::Initialization, m_loc);
				return AssignmentHelper::arc4EncodeForType(
					m_ctx, std::move(value), elementType, m_loc);
			});
			// Solc evaluates array elements in source order. Finish each value and
			// its write-backs before a later element can change what it reads.
			result->values.push_back(m_ctx.emitSequencedOperand(
				std::move(lowered.effects), std::move(lowered.value), true, m_loc));
		}
		return result;
	}

	// Single-element tuple is parenthesization
	if (m_tuple.components().size() == 1 && m_tuple.components()[0])
		return m_ctx.buildExpr(*m_tuple.components()[0]);
	return buildTuple({});
}

std::shared_ptr<awst::Expression> SolTupleExpression::buildBindingRhs(
	ContractContext& ctx, solidity::frontend::Expression const& expression,
	std::vector<solidity::frontend::VariableDeclaration const*> const& bindings)
{
	auto const& value = SolcFacts::functionExpression(expression);
	if (auto const* conditional = SolcFacts::expressionAs<solidity::frontend::Conditional>(&value))
	{
		auto const* tuple = typeAs<solidity::frontend::TupleType>(value.annotation().type);
		// A component at any depth: a tuple inside the tuple carries its references the same way.
		std::function<bool(solidity::frontend::Type const*)> reference = [&](solidity::frontend::Type const* type) {
			if (auto const* inner = typeAs<solidity::frontend::TupleType>(type))
				return std::any_of(inner->components().begin(), inner->components().end(), reference);
			// A storage component selects its handle too (the generic conditional reads the value).
			return type && (type->dataStoredIn(solidity::frontend::DataLocation::Memory)
				|| type->dataStoredIn(solidity::frontend::DataLocation::CallData)
				|| type->dataStoredIn(solidity::frontend::DataLocation::Storage));
		};
		// A binding that keeps the Yul word of a component of the conditional's own type.
		auto const keepsWord = [&](size_t i) {
			return tuple && i < bindings.size() && bindings[i] && i < tuple->components().size()
				&& tuple->components()[i] && ctx.scope().bindings.assemblyWords.find(bindings[i]->id())
				&& *tuple->components()[i] == *bindings[i]->type();
		};
		bool words = false;
		for (size_t i = 0; i < bindings.size(); ++i) words |= keepsWord(i);
		if (!tuple || (!reference(tuple) && !words)) return ctx.buildExpr(expression);
		auto loc = ctx.makeLoc(value.location());
		auto select = ctx.lowerSelect(*conditional, [&](solidity::frontend::Expression const& branch) {
			// via-IR converts a branch of another tuple type as a whole, cleaning every component; legacy converts
			// it component by component (the binding's own check: a component of another type is cleaned).
			bool const converted = ctx.typeMapper.profile().viaIRSequencing
				&& *branch.annotation().type != *value.annotation().type;
			auto selected = buildBindingRhs(ctx, branch,
				converted ? std::vector<solidity::frontend::VariableDeclaration const*>{} : bindings);
			// A branch's storage component whose common type is memory (`c ? (p, 1) : (m, 2)`)
			// is copied here, inside its branch: after the branch's own effects, never for the untaken one.
			auto const* branchTuple = typeAs<solidity::frontend::TupleType>(branch.annotation().type);
			if (!selected || !branchTuple || !wtypeAs<awst::WTuple>(selected->wtype)
				|| branchTuple->components().size() != tuple->components().size())
				return selected;
			bool copies = false;
			for (size_t i = 0; i < tuple->components().size(); ++i)
				copies |= branchTuple->components()[i] && tuple->components()[i]
					&& branchTuple->components()[i]->dataStoredIn(solidity::frontend::DataLocation::Storage)
					&& !tuple->components()[i]->dataStoredIn(solidity::frontend::DataLocation::Storage);
			if (!copies) return selected;
			auto items = awst::tupleItems(std::move(selected), loc, &ctx.preEffects());
			for (size_t i = 0; i < items.size(); ++i)
				if (auto const* common = tuple->components()[i]; common
					&& !common->dataStoredIn(solidity::frontend::DataLocation::Storage))
					items[i] = EvmSlotLowering::materializeRefValue(ctx, ctx.scope(), std::move(items[i]),
						branchTuple->components()[i], ctx.typeMapper.map(common), loc);
			return std::shared_ptr<awst::Expression>(ctx.typeMapper.makeTuple(std::move(items), loc));
		}, loc);
		auto& yes = select.whenTrue;
		auto& no = select.whenFalse;
		// The carrier both branches agree on, component by component and tuple by tuple.
		std::function<awst::WType const*(solidity::frontend::Type const*, awst::WType const*, awst::WType const*)> carrier =
			[&](solidity::frontend::Type const* type, awst::WType const* yesType, awst::WType const* noType) -> awst::WType const* {
			if (auto const* inner = typeAs<solidity::frontend::TupleType>(type))
			{
				auto const* yesInner = wtypeAs<awst::WTuple>(yesType);
				auto const* noInner = wtypeAs<awst::WTuple>(noType);
				std::vector<awst::WType const*> types;
				for (size_t i = 0; i < inner->components().size(); ++i)
					types.push_back(carrier(inner->components()[i], yesInner->types().at(i), noInner->types().at(i)));
				return ctx.typeMapper.createType<awst::WTuple>(std::move(types));
			}
			// A Yul word from either branch: the other gives its clean word.
			if (isAssemblyScalarCopy(yesType)) return yesType;
			if (isAssemblyScalarCopy(noType)) return noType;
			bool const pointer = type->dataStoredIn(solidity::frontend::DataLocation::Memory)
				&& (yesType == awst::WType::uint64Type() || noType == awst::WType::uint64Type());
			// A calldata component is a reference where the function keeps calldata coordinates; elsewhere its
			// calldata is decoded and both branches hold a value.
			if (isCalldataReferenceType(yesType) != isCalldataReferenceType(noType))
				throw std::runtime_error("Conditional tuple: a calldata component is a reference in one branch only");
			return pointer ? awst::WType::uint64Type()
				: isCalldataReferenceType(yesType) ? calldataReferenceType(ctx.typeMapper.program().narrowCalldata)
				// A storage component is the program's one handle carrier, whichever branch built it.
				: type->dataStoredIn(solidity::frontend::DataLocation::Storage) ? ctx.typeMapper.mapCarrier(type)
				: ctx.typeMapper.map(type);
		};
		auto const* resultType = wtypeAs<awst::WTuple>(carrier(tuple, yes.value->wtype, no.value->wtype));
		std::function<std::shared_ptr<awst::Expression>(std::shared_ptr<awst::Expression>, solidity::frontend::Type const*,
			solidity::frontend::Type const*, awst::WType const*, std::vector<std::shared_ptr<awst::Statement>>&)> adapt =
			[&](std::shared_ptr<awst::Expression> item, solidity::frontend::Type const* sourceType,
				solidity::frontend::Type const* type, awst::WType const* target,
				std::vector<std::shared_ptr<awst::Statement>>& effects) -> std::shared_ptr<awst::Expression> {
			if (auto const* inner = typeAs<solidity::frontend::TupleType>(type))
			{
				auto const* sourceInner = typeAs<solidity::frontend::TupleType>(sourceType);
				auto const* targetInner = wtypeAs<awst::WTuple>(target);
				auto items = awst::tupleItems(std::move(item), loc, &effects);
				auto result = awst::makeTupleExpression(targetInner, loc);
				for (size_t i = 0; i < items.size(); ++i)
					result->items.push_back(adapt(std::move(items[i]), sourceInner->components()[i],
						inner->components()[i], targetInner->types().at(i), effects));
				return result;
			}
			if (isAssemblyScalarCopy(target))
				return isAssemblyScalarCopy(item->wtype) ? std::move(item)
					: asAssemblyScalarCopy(awst::makeAsBiguint(valueToEvmWord(ctx.typeMapper, type,
						convertValue(sourceType, type, ctx.typeMapper.map(type), ConversionContext::Initialization,
							std::move(item), loc, &effects), loc), loc), loc);
			if (type->dataStoredIn(solidity::frontend::DataLocation::Memory)
				&& target == awst::WType::uint64Type() && item->wtype != awst::WType::uint64Type())
			{
				// The other branch gave a pointer; this one built a value (a component that may not fit is
				// resolved as a reference by the component lowering below).
				item = convertValue(sourceType, type, ctx.typeMapper.map(type), ConversionContext::Initialization,
					std::move(item), loc, &effects);
				item = spillValueItem(ctx.typeMapper, type, type, std::move(item),
					awst::NameGen::local("__tuple_reference_", "SolTupleExpression.reference"), loc, effects);
				if (!item) throw SizeError("Cannot preserve conditional tuple reference");
			}
			return isCalldataReferenceType(target) ? std::move(item)
				: convertValue(sourceType, type, target, ConversionContext::Initialization, std::move(item), loc, &effects);
		};
		yes.value = adapt(std::move(yes.value), conditional->trueExpression().annotation().type, tuple, resultType, yes.effects.pre);
		no.value = adapt(std::move(no.value), conditional->falseExpression().annotation().type, tuple, resultType, no.effects.pre);
		return ctx.emitConditional(std::move(select.condition), std::move(yes), std::move(no), resultType, loc);
	}
	if (auto const* call = SolcFacts::expressionAs<solidity::frontend::FunctionCall>(&value))
		// A result that crosses the call as the whole Yul word stays that word for a binding that keeps it.
		if (auto words = ctx.assemblyWordResults(*call, bindings)) return words;
	if (auto const* call = SolcFacts::expressionAs<solidity::frontend::FunctionCall>(&value);
		call && SolInternalCall::hasReferenceReturns(*call, ctx.typeMapper))
		return SolInternalCall(ctx, *call).toReferenceAwst();
	if (auto const* tuple = SolcFacts::expressionAs<solidity::frontend::TupleExpression>(&value);
		tuple && !tuple->isInlineArray())
		return SolTupleExpression(ctx, *tuple).buildTuple(bindings, true);
	return ctx.buildExpr(expression);
}

std::shared_ptr<awst::Expression> SolTupleExpression::buildTuple(
	std::vector<solidity::frontend::VariableDeclaration const*> const& bindings,
	bool storageReferences)
{
	size_t const count = m_tuple.components().size();
	// A memory reference holds its object: its contents are read when the tuple
	// completes, but a later component may point the variable (or, through any
	// code, the member or element) elsewhere first, or write the object. Such a
	// component keeps its pointer from now, whether it is a variable or another
	// expression that yields one (a call's result, a conditional, an assignment).
	auto heldReference = [&](size_t i) {
		auto const& comp = m_tuple.components()[i];
		auto const* target = i < bindings.size() ? bindings[i] : nullptr;
		if (storageReferences || (target && target->referenceLocation() == solidity::frontend::VariableDeclaration::Location::Memory)
			|| !comp || !comp->annotation().type->dataStoredIn(solidity::frontend::DataLocation::Memory)
			|| comp->annotation().type->isValueType())
			return false;
		auto const* identifier = SolcFacts::expressionAs<solidity::frontend::Identifier>(&SolcFacts::unparenthesized(*comp));
		for (size_t j = i + 1; j < count; ++j)
			if (auto const& later = m_tuple.components()[j]; later && (identifier
				? rebinds(*later, identifier->annotation().referencedDeclaration) : SolcFacts::mayRunCode(*later)))
				return true;
		return false;
	};
	std::vector<bool> held(count, false);
	auto buildComponent = [&](size_t i) -> std::shared_ptr<awst::Expression> {
		auto const& comp = m_tuple.components()[i];
		auto const* target = i < bindings.size() ? bindings[i] : nullptr;
		if (heldReference(i))
			if (auto object = ResolvedOperand(m_ctx, m_scope, *comp, m_loc).sameObject())
			{
				held[i] = true;
				return object->offset;
			}
		std::shared_ptr<awst::Expression> value;
		if (comp && target) value = assemblyScalarCopy(m_ctx, *target, *comp, m_loc);
		if (comp && comp->annotation().type->dataStoredIn(solidity::frontend::DataLocation::CallData)
			&& (storageReferences || (target && target->referenceLocation() == solidity::frontend::VariableDeclaration::Location::CallData)))
			// Its coordinates, held from here: a later component can repoint a calldata variable.
			if (auto reference = ResolvedOperand(m_ctx, m_scope, *comp, m_loc).coordinates())
				value = m_ctx.emitSequencedOperand({}, reference->pack(m_loc), true, m_loc);
		if (comp && storageReferences)
		{
			auto const& source = SolcFacts::unparenthesized(*comp);
			// A component that stands for several values (a tuple, a call's results, a conditional between
			// them) carries its references as the outer tuple does.
			if (typeAs<solidity::frontend::TupleType>(source.annotation().type))
				value = buildBindingRhs(m_ctx, source, {});
			else if (ResolvedOperand::namesStorageAggregate(source))
			{
				// Solc tuples carry storage references, not aggregate snapshots.
				// Capture the address now; copy the value at its eventual store.
				value = ResolvedOperand(m_ctx, m_scope, source, m_loc).slot(true);
				if (!value) throw std::runtime_error("Cannot resolve tuple storage reference");
			}
		}
		if ((storageReferences || (target && target->referenceLocation() == solidity::frontend::VariableDeclaration::Location::Memory))
			&& comp && comp->annotation().type
			&& comp->annotation().type->dataStoredIn(solidity::frontend::DataLocation::Memory)
			&& !comp->annotation().type->isValueType())
			if (auto object = ResolvedOperand(m_ctx, m_scope, *comp, m_loc).sameObject())
				value = std::move(object->offset);
		if (!value) value = comp ? m_ctx.buildExpr(*comp)
			// Missing LHS components are represented by empty-name placeholders.
			: awst::makeVarExpression("", awst::WType::uint64Type(), m_loc);
		return value;
	};

	// Solc evaluates components left to right, and each one is taken where it
	// is evaluated (ContractContext::takeOperands). A reference-typed lvalue
	// stays a reference, as in solc: storage and memory are read when the tuple
	// completes, through a pointer held from the component when a later one
	// may repoint it (heldReference).
	std::vector<ContractContext::Operand> operands(count);
	for (size_t i = 0; i < count; ++i)
		operands[i].lowered = m_ctx.lowerOperand([&] { return buildComponent(i); });
	for (size_t i = 0; i < count; ++i)
	{
		auto const& comp = m_tuple.components()[i];
		// An omitted component is a placeholder. A reference-typed lvalue held as a value that a later
		// component repoints has no pointer to keep: its value is taken as it is here.
		operands[i].asLowered = !comp || (!comp->annotation().type->isValueType()
			&& *SolcFacts::unparenthesized(*comp).annotation().isLValue && (held[i] || !heldReference(i)));
	}

	auto values = m_ctx.takeOperands(std::move(operands), m_loc);
	for (size_t i = 0; i < count; ++i)
		if (held[i])
			values[i] = MemoryReference::readArenaValue(m_ctx, std::move(values[i]),
				m_tuple.components()[i]->annotation().type, m_loc);
	return m_ctx.typeMapper.makeTuple(std::move(values), m_loc);
}

} // namespace puyasol::builder
