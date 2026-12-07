/// @file MemoryOperand.cpp

#include "builder/ast/MemoryOperand.h"
#include "builder/ast/ResolvedOperand.h"
#include "builder/memory/MemoryReference.h"
#include "builder/types/EncodedSize.h"
#include "builder/types/Arc4Defaults.h"
#include "builder/solc/SolcConstFold.h"
#include "builder/ast/exprs/SolIndexAccess.h"
#include "builder/ast/calls/SolInternalCall.h"
#include "builder/ast/calls/SolAbiEncode.h"
#include "builder/ast/SolExpression.h"
#include "builder/solc/SolcFacts.h"
#include "builder/ast/exprs/SolAssignment.h"
#include "builder/memory/CalldataReference.h"
#include "builder/calls/CallOperands.h"
#include "builder/memory/StorageMemoryCopy.h"
#include "builder/abi/EvmValueCodec.h"
#include "builder/storage/slot/EvmSlotLowering.h"
#include "awst/NameGen.h"
#include "builder/memory/MemoryLayout.h"
#include "builder/storage/slot/SlotHandleAccess.h"
#include "builder/types/TypeMapper.h"
#include "builder/types/TypeCoercion.h"
#include "builder/types/ConversionPlan.h"
#include "builder/memory/EvmMemoryAccess.h"
#include "builder/memory/EvmMemoryCodec.h"
#include "builder/solc/SolcTypes.h"
#include "awst/WType.h"
#include "AvmLimits.h"

#include <libsolidity/ast/AST.h>
#include <libsolidity/ast/TypeProvider.h>

#include <set>

namespace puyasol::builder
{

using namespace solidity::frontend;

std::optional<ContractContext::LoweredExpression> MemoryOperand::resolveArenaReference(
	ContractContext& ctx, Context& scope, solidity::frontend::Expression const& node,
	awst::SourceLocation const& loc)
{
	auto result = ctx.lowerOperand([&] { return resolveArenaOffset(ctx, scope, node, loc); });
	if (!result.value) return std::nullopt;
	return result;
}

std::shared_ptr<awst::Expression> MemoryOperand::holdReference(
	ContractContext& ctx, Context& scope, solidity::frontend::Expression const& node,
	awst::SourceLocation const& loc)
{
	auto reference = resolveArenaReference(ctx, scope, node, loc);
	if (!reference) return nullptr;
	return ctx.emitSequencedOperand(std::move(reference->effects), std::move(reference->value), true, loc);
}

Expression const& MemoryOperand::unconverted(Expression const& _value)
{
	auto const* node = &SolcFacts::unparenthesized(_value);
	while (auto const* call = SolcFacts::expressionAs<FunctionCall>(node))
	{
		if (!call->annotation().kind.set() || *call->annotation().kind != FunctionCallKind::TypeConversion
			|| call->arguments().size() != 1 || node->annotation().type->isValueType())
			break;
		node = &SolcFacts::unparenthesized(*call->arguments()[0]);
	}
	return *node;
}

namespace
{

/// A struct constructor or an inline array is built in the arena where it stands when it keeps a memory argument
/// or may not fit one AVM value (mayExceedOneValue: the rule the analysis plans its destination with).
bool constructedInArena(ContractContext& ctx, Expression const& source)
{
	auto const* call = SolcFacts::expressionAs<FunctionCall>(&source);
	auto const* tuple = SolcFacts::expressionAs<TupleExpression>(&source);
	bool const constructor = (call && call->annotation().kind.set()
		&& *call->annotation().kind == FunctionCallKind::StructConstructorCall)
		|| (tuple && tuple->isInlineArray());
	return constructor && (ctx.preserveMemoryObjects() || mayExceedOneValue(ctx.typeMapper, source));
}

/// The construction constructedInArena names, built: its offset.
std::shared_ptr<awst::Expression> buildMemoryConstruction(
	ContractContext& ctx, Context& scope, Expression const& source,
	awst::SourceLocation const& loc)
{
	auto const* structure = typeAs<StructType>(source.annotation().type);
	auto const* array = typeAs<ArrayType>(source.annotation().type);
	auto const* call = SolcFacts::expressionAs<FunctionCall>(&source);
	auto const* tuple = SolcFacts::expressionAs<TupleExpression>(&source);
	bool const operandsFirst = call && ctx.viaIRSequencing();
	int id = awst::NameGen::next("SolIndexAccess.construction");
	auto name = awst::generatedName("__memory_construction_") + std::to_string(id);
	auto base = awst::makeVarExpression(name, awst::WType::uint64Type(), loc);
	auto allocate = [&] {
		uint64_t const size = MemoryLayout::headSize(*source.annotation().type);
		for (auto& statement: EvmMemoryAccess::emitMemoryAlloc(ctx.typeMapper,
			awst::makeIntegerConstant(size, loc), name, loc))
			ctx.queuePreEffect(std::move(statement));
	};
	auto write = [&](size_t i, std::shared_ptr<awst::Expression> word) {
		uint64_t const offset = structure
			? MemoryLayout::memberOffset(*structure, structure->constructorType()->parameterNames()[i])
			: static_cast<uint64_t>(i) * MemoryLayout::stride(*array);
		EvmMemoryAccess::writeMemWordDirect(ctx.typeMapper,
			awst::makeUInt64BinOp(base, awst::UInt64BinaryOperator::Add,
				awst::makeIntegerConstant(offset, loc), loc), std::move(word), loc, ctx.preEffects());
	};
	// Under `operandsFirst` a storage argument is the slot it names until every operand ran (CallOperands).
	std::set<size_t> held;
	auto lower = [&](Expression const& argument, size_t i) {
		auto const* type = structure ? structure->constructorType()->parameterTypes()[i] : array->baseType();
		std::shared_ptr<awst::Expression> word;
		if (!type->isValueType())
		{
			if (operandsFirst)
				if (auto slot = ResolvedOperand(ctx, scope, argument, loc).heldSlot())
				{
					held.insert(i);
					return slot;
				}
			word = awst::makeUInt64Word(ResolvedOperand(ctx, scope, argument, loc).address(type).offset, loc);
		}
		else
		{
			auto value = ctx.pinIfWriteBacks(ctx.lower(argument), loc);
			value = convertValue(argument.annotation().type, type, ctx.typeMapper.map(type),
				ConversionContext::Initialization, std::move(value), loc, &ctx.preEffects());
			word = valueToEvmWord(ctx.typeMapper, type, std::move(value), loc, AddressWord::Account);
		}
		word = ctx.emitSequencedOperand({}, std::move(word), true, loc);
		if (!operandsFirst) write(i, word);
		return word;
	};
	// IR struct calls visit operands first; legacy structs and both inline-array
	// backends allocate the head first. Reference children always stay shared.
	if (!operandsFirst) allocate();
	std::vector<std::shared_ptr<awst::Expression>> words;
	if (call) words = CallOperands::build(ctx, *call, loc, lower);
	else
		for (size_t i = 0; i < tuple->components().size(); ++i)
			words.push_back(lower(*tuple->components()[i], i));
	if (operandsFirst)
	{
		allocate();
		auto const arguments = call->sortedArguments();
		for (size_t i = 0; i < words.size(); ++i)
		{
			if (held.contains(i))
				words[i] = awst::makeUInt64Word(MemoryReference::copyFromStorage(ctx, scope, std::move(words[i]),
					arguments[i]->annotation().type, structure->constructorType()->parameterTypes()[i], loc), loc);
			write(i, std::move(words[i]));
		}
	}
	return base;
}

/// The call of `new T[](n)` (under conversions between reference types) that gives an array of `_type`.
FunctionCall const* newArrayCall(solidity::frontend::Expression const& _node, solidity::frontend::Type const* _type)
{
	auto const* call = SolcFacts::expressionAs<FunctionCall>(&MemoryOperand::unconverted(_node));
	return call && SolcFacts::expressionAs<NewExpression>(&SolcFacts::functionExpression(call->expression()))
		&& typeAs<ArrayType>(_type) ? call : nullptr;
}

/// `new T[](n)` as an EVM memory array (newArrayCall), else nullptr.
std::shared_ptr<awst::Expression> newArrayAllocation(ContractContext& _ctx,
	solidity::frontend::Expression const& _node, solidity::frontend::Type const* _type, awst::SourceLocation const& _loc)
{
	auto const* call = newArrayCall(_node, _type);
	if (!call) return nullptr;
	auto const* array = typeAs<ArrayType>(_type);
	auto count = IntCoercion::checkedAllocationSizeToUint64(_ctx.preEffects(),
		CallOperands::evaluate(_ctx, *call->arguments().front(), _loc), _loc);
	return allocateEvmMemoryArray(_ctx.typeMapper, array, std::move(count), _loc, _ctx.preEffects());
}

/// A string literal created in the arena where it stands: its length word, then its bytes in pieces of at most
/// 4,096 (one bytes constant each, the most an AVM value holds), the last one padded with zeros to a word as solc
/// stores a literal. The way to build one that does not fit one AVM value.
std::shared_ptr<awst::Expression> literalObject(ContractContext& _ctx, std::string const& _bytes,
	awst::SourceLocation const& _loc)
{
	constexpr size_t piece = avm::maxAvmBytesSize;
	int const id = awst::NameGen::next("MemoryOperand.literal");
	auto const name = awst::generatedName("__memory_literal_") + std::to_string(id);
	for (auto& statement: EvmMemoryAccess::emitBytesArenaAlloc(_ctx.typeMapper,
		awst::makeIntegerConstant(static_cast<uint64_t>(_bytes.size()), _loc), name, id, _loc))
		_ctx.queuePreEffect(std::move(statement));
	auto base = awst::makeVarExpression(name, awst::WType::uint64Type(), _loc);
	for (size_t at = 0; at < _bytes.size(); at += piece)
	{
		auto const text = _bytes.substr(at, piece);
		std::vector<uint8_t> part(text.begin(), text.end());
		part.resize((part.size() + MemoryLayout::word - 1) / MemoryLayout::word * MemoryLayout::word, 0);
		auto offset = awst::makeUInt64BinOp(base, awst::UInt64BinaryOperator::Add,
			awst::makeIntegerConstant(static_cast<uint64_t>(MemoryLayout::word + at), _loc), _loc);
		EvmMemoryAccess::writeMemFixedDirect(_ctx.typeMapper, std::move(offset),
			awst::makeBytesConstant(std::move(part), _loc), _loc, _ctx.preEffects());
	}
	return base;
}

} // namespace

bool MemoryOperand::constructsObject(ContractContext& ctx, Expression const& source)
{
	auto const* call = SolcFacts::expressionAs<FunctionCall>(&SolcFacts::unparenthesized(source));
	return call && call->annotation().kind.set() && *call->annotation().kind == FunctionCallKind::StructConstructorCall
		&& (ctx.preserveMemoryObjects() || mayExceedOneValue(ctx.typeMapper, *call));
}

namespace
{
/// A conversion between reference types: it refers to what its operand refers to.
FunctionCall const* referenceConversion(Expression const& _node)
{
	auto const* call = SolcFacts::expressionAs<FunctionCall>(&_node);
	return call && call->annotation().kind.set() && *call->annotation().kind == FunctionCallKind::TypeConversion
		&& call->arguments().size() == 1 && !_node.annotation().type->isValueType() ? call : nullptr;
}

/// A call whose memory result its function may return as a reference.
FunctionCall const* referenceCall(ContractContext& _ctx, Expression const& _node)
{
	auto const* call = SolcFacts::expressionAs<FunctionCall>(&_node);
	return call && SolInternalCall::hasReferenceReturns(*call, _ctx.typeMapper)
		&& _node.annotation().type->dataStoredIn(DataLocation::Memory) ? call : nullptr;
}

/// A conditional with a branch that does not refer to an object is still a reference when its type is one in
/// memory and a branch refers to an object or the value may not fit one AVM value: the other branch's object is
/// created in the arena, inside its branch.
bool spillsBranches(ContractContext& _ctx, Expression const& _node, bool _yes, bool _no)
{
	auto const* type = dynamic_cast<ReferenceType const*>(_node.annotation().type);
	return (_yes || _no || mayExceedOneValue(_ctx.typeMapper, _node)) && type && type->location() == DataLocation::Memory;
}
}

bool MemoryOperand::refersToObject(ContractContext& _ctx, Context& _scope, Expression const& _source)
{
	// The cases of objectOffset, in its order.
	auto const& node = SolcFacts::unparenthesized(_source);
	if (auto const* call = SolcFacts::expressionAs<FunctionCall>(&node); call && SolcFacts::isMemoryEncoding(*call))
		return _ctx.preserveMemoryObjects()
			|| !SolcFacts::isBoundedMemoryEncoding(*call);
	if (constructedInArena(_ctx, node)) return true;
	if ((_ctx.preserveMemoryObjects() || mayExceedOneValue(_ctx.typeMapper, node))
		&& newArrayCall(node, node.annotation().type))
		return true;
	if (auto const* call = referenceCall(_ctx, node))
		return SolInternalCall(_ctx, *call).resultCarrier() == awst::WType::uint64Type();
	if (auto const* call = referenceConversion(node)) return refersToObject(_ctx, _scope, *call->arguments()[0]);
	if (auto const* assignment = SolcFacts::expressionAs<Assignment>(&node);
		assignment && assignment->assignmentOperator() == Token::Assign)
		return SolAssignment(_ctx, *assignment).yieldsReference();
	if (auto const* conditional = SolcFacts::expressionAs<Conditional>(&node))
	{
		bool const yes = refersToObject(_ctx, _scope, conditional->trueExpression());
		bool const no = refersToObject(_ctx, _scope, conditional->falseExpression());
		return (yes && no) || spillsBranches(_ctx, node, yes, no);
	}
	if (SolcFacts::expressionAs<Identifier>(&node))
	{
		auto const* variable = SolcFacts::referencedVariable(&node);
		return variable && !_scope.bindings.arenaAggregates.get(variable->id()).empty();
	}
	if (auto const* index = SolcFacts::expressionAs<IndexAccess>(&node))
		return index->indexExpression() && typeAs<ArrayType>(index->baseExpression().annotation().type)
			&& refersToObject(_ctx, _scope, index->baseExpression());
	if (auto const* member = SolcFacts::expressionAs<MemberAccess>(&node))
		return typeAs<StructType>(member->expression().annotation().type)
			&& refersToObject(_ctx, _scope, member->expression());
	return false;
}

std::shared_ptr<awst::Expression> MemoryOperand::resolveArenaOffset(
	ContractContext& _ctx, Context& _scope,
	solidity::frontend::Expression const& _source, awst::SourceLocation const& _loc,
	bool _followReference)
{
	if (!refersToObject(_ctx, _scope, _source)) return nullptr;
	return objectOffset(_ctx, _scope, _source, _loc, _followReference);
}

std::shared_ptr<awst::Expression> MemoryOperand::objectOffset(
	ContractContext& _ctx, Context& _scope,
	solidity::frontend::Expression const& _source, awst::SourceLocation const& _loc,
	bool _followReference)
{
	using namespace solidity::frontend;

	// Each case is one refersToObject accepted: what is lowered here is used.
	auto const& _node = SolcFacts::unparenthesized(_source);
	if (auto const* call = SolcFacts::expressionAs<FunctionCall>(&_node);
		call && SolcFacts::isMemoryEncoding(*call))
	{
		solAssert(_ctx.preserveMemoryObjects()
			|| !SolcFacts::isBoundedMemoryEncoding(*call),
			"a bounded encoding is resolved as a memory object");
		return SolAbiEncode(_ctx, *call).toReferenceAwst();
	}
	if (constructedInArena(_ctx, _node)) return buildMemoryConstruction(_ctx, _scope, _node, _loc);
	// An allocation that may not fit one AVM value is built in the arena wherever it stands: as a modifier's
	// argument, a branch of a conditional, a tuple component, the base of `.length` or of an index.
	if (_ctx.preserveMemoryObjects() || mayExceedOneValue(_ctx.typeMapper, _node))
		if (auto allocation = newArrayAllocation(_ctx, _node, _node.annotation().type, _loc)) return allocation;
	// A reference result, and `a = b` consumed as a reference (the pointer the assignment bound): lowered once,
	// here. nullptr only after a reported error.
	auto const lowered = [&](std::function<std::shared_ptr<awst::Expression>()> const& _build) -> std::shared_ptr<awst::Expression> {
		auto result = _ctx.lowerOperand(_build);
		if (!result.value) return nullptr;
		solAssert(result.value->wtype == awst::WType::uint64Type(), "an expression that refers to a memory object did not give its offset");
		return _ctx.emitSequencedOperand(std::move(result.effects), std::move(result.value), true, _loc);
	};
	if (auto const* call = referenceCall(_ctx, _node))
		return lowered([&] { return SolInternalCall(_ctx, *call).toReferenceAwst(); });
	if (auto const* call = referenceConversion(_node)) return objectOffset(_ctx, _scope, *call->arguments()[0], _loc);
	if (auto const* assignment = SolcFacts::expressionAs<Assignment>(&_node);
		assignment && assignment->assignmentOperator() == Token::Assign)
		return lowered([&] { return SolAssignment(_ctx, *assignment).asReference().toAwst(); });
	if (auto const* conditional = SolcFacts::expressionAs<Conditional>(&_node))
	{
		// A fresh branch must not force an existing reference into the value
		// model: that would copy its object and lose alias identity. Allocate
		// only the fresh branch, inside its conditional effect region.
		// The same when the object of a branch may not fit one value (an allocation without a bound, a storage
		// copy that streams): it is created in the arena inside its branch.
		auto const* referenceType = dynamic_cast<ReferenceType const*>(_node.annotation().type);
		auto branch = [&](Expression const& expression) {
			bool const object = refersToObject(_ctx, _scope, expression);
			return std::pair{object, _ctx.lowerOperand([&]() -> std::shared_ptr<awst::Expression> {
				return object ? objectOffset(_ctx, _scope, expression, _loc)
					: buildMemoryReference(_ctx, _scope, expression, referenceType, _loc);
			})};
		};
		auto [yesObject, yes] = branch(conditional->trueExpression());
		auto [noObject, no] = branch(conditional->falseExpression());
		solAssert((yesObject && noObject) || spillsBranches(_ctx, _node, yesObject, noObject),
			"a conditional that refers to no memory object is resolved as one");
		if (!yes.value || !no.value) return nullptr; // already reported
		auto condition = _ctx.takeOperand(_ctx.lower(conditional->condition()), _loc);
		auto pointer = awst::Local::fresh("__ref_select_", "SolIndexAccess.pointerSelect", awst::WType::uint64Type()).at(_loc);
		auto yesBlock = ContractContext::makeScopedResultBlock(std::move(yes.effects.pre),
			pointer, std::move(yes.value), _loc, std::move(yes.effects.post));
		auto noBlock = ContractContext::makeScopedResultBlock(std::move(no.effects.pre),
			pointer, std::move(no.value), _loc, std::move(no.effects.post));
		_ctx.preEffects().push_back(awst::makeIfElse(std::move(condition), std::move(yesBlock), std::move(noBlock), _loc));
		return pointer;
	}

	// Root: Identifier referencing an arena-backed aggregate local → its base offset.
	if (SolcFacts::expressionAs<Identifier>(&_node))
	{
		auto const* vd = SolcFacts::referencedVariable(&_node);
		solAssert(vd, "an identifier that names no variable is resolved as a memory object");
		std::string offVar = _scope.bindings.arenaAggregates.get(vd->id());
		solAssert(!offVar.empty(), "a memory variable without an offset is resolved as a memory object");
		return awst::makeVarExpression(offVar, awst::WType::uint64Type(), _loc);
	}

	// A reference element or field holds a pointer: read it when following.
	auto follow = [&](std::shared_ptr<awst::Expression> slot, Type const* type) -> std::shared_ptr<awst::Expression> {
		return typeAs<ArrayType>(type) || typeAs<StructType>(type) ? builder::readEvmMemoryWord(_ctx.typeMapper, std::move(slot), _loc) : slot;
	};
	// `base[i]` → the element's EVM-memory address.  solc owns the stride;
	// reference elements occupy pointer slots which are followed recursively.
	if (auto const* ia = SolcFacts::expressionAs<IndexAccess>(&_node))
	{
		auto const* baseArr = typeAs<ArrayType>(ia->baseExpression().annotation().type);
		solAssert(ia->indexExpression() && baseArr, "an index access that is not an array element is resolved as a memory object");
		auto parent = objectOffset(_ctx, _scope, ia->baseExpression(), _loc);
		if (!parent) return nullptr; // already reported
		// The base can be a call: capture it before evaluating the index and
		// before reusing it for both the logical length and element address.
		parent = _ctx.emitSequencedOperand({}, std::move(parent), true, _loc);
		auto idx = _ctx.takeOperand(_ctx.lower(*ia->indexExpression()), _loc);
		std::shared_ptr<awst::Expression> slot;
		if (baseArr->isDynamicallySized())
		{
			// The length read, bound and slot arithmetic live in one shared helper.
			idx = IntCoercion::checkedIndexToUint64(_ctx.preEffects(), std::move(idx), _loc, nullptr);
			slot = builder::evmMemoryElementOffset(_ctx.typeMapper, *baseArr, std::move(parent), std::move(idx), _loc);
		}
		else
		{
			idx = IntCoercion::checkedIndexToUint64(_ctx.preEffects(), std::move(idx), _loc,
				awst::makeIntegerConstant(static_cast<uint64_t>(baseArr->length()), _loc));
			uint64_t stride = MemoryLayout::stride(*baseArr);
			slot = awst::makeUInt64BinOp(std::move(parent), awst::UInt64BinaryOperator::Add,
				awst::makeUInt64BinOp(std::move(idx), awst::UInt64BinaryOperator::Mult,
					awst::makeIntegerConstant(stride, _loc), _loc), _loc);
		}
		return _followReference && !baseArr->isByteArrayOrString() ? follow(std::move(slot), ia->annotation().type) : slot;
	}

	// `base.field` → parentOffset + solc's EVM-memory member offset.
	if (auto const* ma = SolcFacts::expressionAs<MemberAccess>(&_node))
	{
		auto const* structType = typeAs<StructType>(
			ma->expression().annotation().type);
		solAssert(structType, "a member access that is not a struct member is resolved as a memory object");
		auto parent = objectOffset(_ctx, _scope, ma->expression(), _loc);
		if (!parent) return nullptr; // already reported
		uint64_t fieldOff = MemoryLayout::memberOffset(*structType, ma->memberName());
		auto slot = fieldOff == 0 ? std::move(parent)
			: awst::makeUInt64BinOp(std::move(parent), awst::UInt64BinaryOperator::Add,
				awst::makeIntegerConstant(fieldOff, _loc), _loc);
		return _followReference ? follow(std::move(slot), ma->annotation().type) : slot;
	}

	solAssert(false, "an expression that refers to no memory object is resolved as one");
	return nullptr;
}

std::shared_ptr<awst::Expression> MemoryOperand::buildMemoryReference(
	ContractContext& ctx, Context& scope, Expression const& source,
	solidity::frontend::Type const* type, awst::SourceLocation const& loc, bool copy,
	std::shared_ptr<awst::Expression>* freshValue)
{
	if (auto pointer = holdReference(ctx, scope, source, loc))
		// An ABI boundary gives the callee an object of its own: the caller's is copied, memory to memory.
		return copy
			? MemoryReference::copyFromMemory(ctx, std::move(pointer), source.annotation().type, type, loc)
			: pointer;
	if (auto allocation = newArrayAllocation(ctx, source, type, loc)) return allocation;
	// A constant is its initializer wherever it is read; a string literal that may not fit one AVM value is
	// written into the arena a piece at a time (mayExceedOneValue counts its bytes).
	if (mayExceedOneValue(ctx.typeMapper, source))
	{
		auto const& value = unconverted(source);
		if (auto const* initializer = SolcFacts::constantInitializer(value))
			return buildMemoryReference(ctx, scope, *initializer, type, loc, copy, freshValue);
		if (auto const* literal = SolcFacts::expressionAs<Literal>(&value))
			return literalObject(ctx, literal->value(), loc);
	}
	auto const* native = ctx.typeMapper.map(type);
	// Lower a fresh value once, then give it its arena allocation. Calling
	// buildValue here would re-enter the all-scratch materialization boundary.
	// A storage array that may not fit one value streams into the arena.
	if ((typeAs<ArrayType>(type) || typeAs<StructType>(type)) && storageCopyStreams(ctx.typeMapper, source.annotation().type)
		&& EvmSlotLowering::isStorageStateRef(source))
	{
		EvmSlotLowering low(ctx, scope, loc);
		auto address = low.resolve(source);
		if (!address) return awst::makeIntegerConstant(0, loc); // already reported
		return MemoryReference::copyFromStorage(ctx, scope, std::move(address->slot), source.annotation().type, type, loc);
	}
	auto value = ctx.pinIfWriteBacks(ctx.lowerOperand([&] { return buildExpression(ctx, source); }), loc);
	value = EvmSlotLowering::convertOperand(ctx, scope, std::move(value), source.annotation().type, type, native,
		ConversionContext::Initialization, loc);
	if (!value) return awst::makeIntegerConstant(0, loc); // already reported
	auto id = awst::NameGen::next("SolIndexAccess.memoryReference");
	auto name = awst::generatedName("__memory_reference_") + std::to_string(id);
	if (auto const* array = typeAs<ArrayType>(type);
		freshValue && array && array->isByteArrayOrString())
	{
		// Only this fresh, fully evaluated value can bypass an immediate read.
		// Existing aliases and reference-returning calls took the paths above.
		auto saved = awst::makeVarExpression(name + "_value", value->wtype, loc);
		ctx.queuePreEffect(awst::makeAssignmentStatement(saved, std::move(value), loc));
		value = *freshValue = std::move(saved);
	}
	auto const* call = SolcFacts::expressionAs<FunctionCall>(&source);
	auto const* function = call ? typeAs<FunctionType>(call->expression().annotation().type) : nullptr;
	bool const abiCopy = source.annotation().type->dataStoredIn(DataLocation::CallData)
		|| (function && function->kind() == FunctionType::Kind::ABIDecode);
	// A value built from a source expression is copied into memory: the source has a proven bound (an object
	// that lives in memory took the path above).
	if (!spillEvmMemoryValue(ctx.typeMapper, type, std::move(value), name, loc, ctx.preEffects(),
		OneValue::builtFrom(ctx.typeMapper, source), abiCopy))
		throw SizeError("Cannot preserve returned memory reference");
	return awst::makeVarExpression(name, awst::WType::uint64Type(), loc);
}

} // namespace puyasol::builder
