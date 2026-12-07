/// @file SolArrayMethod.cpp
/// array.push(val), array.push(), and array.pop().
/// The solc storage location selects validity; physical carriers select emission.

#include "builder/solc/SourceAnalysis.h"
#include "builder/ast/calls/SolArrayMethod.h"
#include "Logger.h"
#include "builder/storage/slot/EvmSlotLowering.h"
#include "builder/ast/MemoryOperand.h"
#include "builder/ast/ResolvedOperand.h"
#include "builder/ast/ResolvedLValue.h"
#include "builder/solc/SolcFacts.h"
#include "builder/storage/slot/SlotHandleAccess.h"
#include "builder/types/TypeMapper.h"
#include "builder/types/TypeCoercion.h"
#include "builder/types/ConversionPlan.h"
#include "builder/ast/values/AssignmentHelper.h"
#include "builder/solc/SolcTypes.h"

#include <libsolidity/ast/AST.h>

#include <functional>

namespace puyasol::builder
{

using namespace solidity::frontend;

// `bytes(stringStateVar).push(...)/.pop()`: the base AST is
// FunctionCall(TypeConversion,[Identifier]), not a bare Identifier,
// so the state-var paths don't fire. Unwrap to the Identifier.
Expression const& SolArrayMethod::bytesBase(Expression const& baseExpr)
{
	auto const* castCall = SolcFacts::expressionAs<FunctionCall>(&baseExpr);
	if (!castCall || *castCall->annotation().kind != FunctionCallKind::TypeConversion
		|| castCall->arguments().size() != 1)
		return baseExpr;
	auto const* convArg = &SolcFacts::unparenthesized(*castCall->arguments()[0]);
	auto const* convDecl = SolcFacts::referencedVariable(convArg);
	auto const* convType = convDecl && convDecl->isStateVariable() ? typeAs<ArrayType>(convDecl->type()) : nullptr;
	return convType && convType->isByteArrayOrString() ? *convArg : baseExpr;
}

std::shared_ptr<awst::Expression> SolArrayMethod::takeAssignedPushValue(bool push)
{
	if (!push || !m_call.arguments().empty())
		return nullptr;
	return std::exchange(m_assigned, nullptr);
}

std::shared_ptr<awst::Expression> SolArrayMethod::buildPushValue(
	Type const* elementType, std::shared_ptr<awst::Expression> assigned)
{
	auto const* native = m_ctx.typeMapper.map(elementType);
	std::shared_ptr<awst::Expression> value;
	if (!m_call.arguments().empty())
	{
		auto const& argument = *m_call.arguments()[0];
		auto operand = m_ctx.lowerOperand([&] {
			return EvmSlotLowering::convertOperand(m_ctx, m_scope, m_ctx.buildExpr(argument),
				argument.annotation().type, elementType, native, ConversionContext::Argument, m_loc);
		});
		if (!operand.value) return nullptr;
		value = m_ctx.emitSequencedOperand(
			std::move(operand.effects), std::move(operand.value), true, m_loc);
	}
	else if (assigned)
		value = std::move(assigned);
	else
		return TypeCoercion::makeDefaultValue(native, m_loc);
	return AssignmentHelper::arc4EncodeForType(m_ctx, std::move(value), native, m_loc);
}

std::shared_ptr<awst::Expression> SolArrayMethod::buildBytesPushPop(
	bool push, Expression const& baseExpr, ArrayType const& array)
{
	auto assigned = takeAssignedPushValue(push);
	ResolvedLValue destination(m_ctx, bytesBase(baseExpr), m_loc);
	std::shared_ptr<awst::Expression> value;
	bool const withValue = push && (!m_call.arguments().empty() || assigned);
	if (withValue && !(value = buildPushValue(array.baseType(), std::move(assigned))))
		return nullptr; // already reported
	// Touch the slot word and one data word, not the whole value.
	auto address = destination.storageAddress();
	solAssert(address, "bytes push/pop outside storage");
	EvmSlotLowering low(m_ctx, m_scope, m_loc);
	auto& out = m_ctx.preEffects();
	if (!push)
		low.popBytesElement(*address, out);
	else if (!m_call.arguments().empty())
		low.pushBytesElement(*address, std::move(value), out);
	else if (!value)
		out.push_back(awst::makeExpressionStatement(low.pushEmptyBytesElement(*address), m_loc));
	else
	{
		// `push() = v` is solc's `push()` and then a write of the new element, which differ from `push(v)` in
		// the bytes after the new length.
		auto index = awst::makePinnedUnlessTrivial(out, "__evm_bytes_pushed_", "SolArrayMethod.bytesPushed",
			low.pushEmptyBytesElement(*address), m_loc);
		low.writeBytesElement(*address, std::move(index), std::move(value), out);
	}
	return awst::makeVoidConstant(m_loc);
}

std::optional<EvmSlotLowering::Addr> SolArrayMethod::takeNextElement(
	ContractContext& _ctx, EvmSlotLowering& _low, Expr const& _root,
	Type const* _elementType, awst::SourceLocation const& _loc,
	std::function<Expr(Expr)> const& _hold, std::function<bool(EvmSlotLowering::Addr&)> const& _write)
{
	auto length = _hold(SlotHandleAccess::readSlot(_root, _loc));
	auto dataBase = EvmSlotLowering::dynDataBase(_root, _ctx.typeMapper.profile(), _loc);
	// solc's IR pipeline panics (0x41) when the old length is not below 2^64
	// (storageArrayPushFunction, storageArrayPushZeroFunction); the legacy
	// pipeline increments without a check. `bitlen(len) <= 64` is the test.
	if (_ctx.viaIRSequencing())
		_ctx.queuePreEffect(awst::makeAssertStatement(awst::makeWordHighZero(length, 24, _loc), _loc,
			"storage array push past 2^64 - 1 elements (Panic 0x41)"));
	auto address = _low.elemAddr(dataBase, length, _elementType);
	// The length before the element, as solc stores them: a pushed value that contains the array (a recursive
	// struct) is copied at the new length. Without the IR pipeline's check the sum wraps at 2^256, as legacy
	// solc's does (a 33-byte value would be written over the next slot's first byte): its low 32 bytes are the
	// new length, as for the length word of storage bytes.
	auto const biguint = awst::WType::biguintType();
	std::shared_ptr<awst::Expression> newLength = awst::makeBigUIntBinOp(length,
		awst::BigUIntBinaryOperator::Add, awst::makeIntegerConstant("1", _loc, biguint), _loc);
	if (!_ctx.viaIRSequencing())
		newLength = awst::makeAsBiguint(awst::makeWord32(std::move(newLength), _loc), _loc);
	_ctx.queuePreEffect(builder::SlotHandleAccess::writeSlot(_root, std::move(newLength), _loc));
	if (_write && !_write(address)) return std::nullopt;
	return address;
}

/// Storage dynamic-array push/pop: length-word RMW at the root slot + element write at keccak256(slot32)+addressing.
std::shared_ptr<awst::Expression> SolArrayMethod::buildStorageArrayPushPop(
	bool push,
	Expression const& baseExpr,
	ArrayType const* arrT)
{
	auto const* elemType = arrT->baseType();
	bool const mappingElem = typeAs<MappingType>(elemType) != nullptr;
	auto assigned = takeAssignedPushValue(push);
	EvmSlotLowering low(m_ctx, m_scope, m_loc);
	auto base = low.resolve(baseExpr);
	if (!base)
		return nullptr;
	// Root slot and length feed several statements — pin to temps.
	auto pin = [&](std::shared_ptr<awst::Expression> e, char const* tag) {
		return awst::makePinnedUnlessTrivial(m_ctx.preEffects(), std::string("__evm_") + tag + "_",
			"SolArrayMethod.evmPin", std::move(e), m_loc);
	};
	auto rootSlot = m_ctx.emitSequencedOperand({}, base->slot, true, m_loc);
	std::shared_ptr<awst::Expression> value;
	// A pushed value that does not pass through one AVM value is copied into the new element, chosen as an
	// assignment chooses it (ResolvedOperand::copySource, EvmSlotLowering::copyFrom).
	std::optional<EvmSlotLowering::CopySource> copied;
	auto const* pushed = push && !m_call.arguments().empty() ? m_call.arguments()[0].get() : nullptr;
	auto const* pushedType = pushed ? pushed->annotation().type : nullptr;
	if (pushed) copied = ResolvedOperand(m_ctx, m_scope, *pushed, m_loc).copySource(elemType);
	if (push && !copied && (!arguments().empty() || assigned))
	{
		value = buildPushValue(elemType, std::move(assigned));
		if (!value) return nullptr;
	}

	if (push)
	{
		// Only push() is legal on an array of mappings: no value, nothing to
		// write — its content is addressed by keccak paths, exactly as EVM
		// leaves it. The result is the new element's slot.
		// The declared element type owns the dispatch. Scalars, structs,
		// bytes and arbitrarily nested arrays all enter the same recursive
		// writer used by ordinary assignment; push must not maintain a
		// second immediate-shape ladder.
		auto hold = [&](Expr _length) { return pin(std::move(_length), "len"); };
		auto addr = takeNextElement(m_ctx, low, rootSlot, elemType, m_loc, hold, [&](EvmSlotLowering::Addr& _addr) {
			std::vector<std::shared_ptr<awst::Statement>> writes;
			if (copied)
			{
				// solc's legacy pipeline stores a pushed value as it stores an assigned one, through the overlap
				// check of a recursive type; its via-IR pipeline stores it without the check.
				if (!(m_ctx.viaIRSequencing() ? low.copyFrom(_addr, *copied, elemType, pushedType, writes)
					: low.assignFrom(_addr, *copied, elemType, pushedType, writes)))
					return false;
			}
			else if (value && !low.writeAny(_addr, elemType, std::move(value), writes))
				return false;
			for (auto& st: writes)
				m_ctx.queuePreEffect(std::move(st));
			return true;
		});
		if (!addr) return nullptr;
		if (m_call.arguments().empty())
			return addr->slot;
		return awst::makeZero(m_loc, awst::WType::biguintType());
	}

	// pop
	auto len = pin(SlotHandleAccess::readSlot(rootSlot, m_loc), "len");
	auto dataBase = EvmSlotLowering::dynDataBase(rootSlot, m_ctx.typeMapper.profile(), m_loc);
	auto nonEmpty = awst::makeNumericCompare(len,
		awst::NumericComparison::Gt,
		awst::makeIntegerConstant("0", m_loc, awst::WType::biguintType()),
		m_loc);
	m_ctx.queuePreEffect(awst::makeAssertStatement(std::move(nonEmpty), m_loc, "pop from empty array"));
	// The last element's index, and the length word it becomes.
	auto lastIdx = pin(awst::makeBigUIntBinOp(len, awst::BigUIntBinaryOperator::Sub,
		awst::makeIntegerConstant("1", m_loc, awst::WType::biguintType()), m_loc), "last");
	auto newLen = lastIdx;
	// A popped mapping element's content becomes unreachable, which is what
	// EVM does too (it cannot clear a mapping element either).
	if (!mappingElem)
	{
		auto addr = low.elemAddr(dataBase, lastIdx, elemType);
		std::vector<std::shared_ptr<awst::Statement>> writes;
		if (!elemType->isValueType())
		{
			addr.solType = elemType;
			addr.wtype = m_ctx.typeMapper.map(elemType);
			if (!low.clearAggregate(addr, elemType, writes, EvmSlotLowering::ClearMode::Delete))
				return nullptr;
		}
		else
			low.writeValue(addr, TypeCoercion::makeDefaultValue(addr.wtype, m_loc), writes);
		for (auto& st: writes)
			m_ctx.queuePreEffect(std::move(st));
	}
	m_ctx.queuePreEffect(builder::SlotHandleAccess::writeSlot(rootSlot, newLen, m_loc));
	return awst::makeZero(m_loc, awst::WType::biguintType());
}

std::shared_ptr<awst::Expression> SolArrayMethod::toAwst()
{
	auto const& funcExpr = funcExpression();
	auto const* memberAccess = SolcFacts::expressionAs<MemberAccess>(&funcExpr);
	if (!memberAccess)
		return nullptr;

	bool const push = SolcFacts::isArrayPush(funcExpr);
	auto const& baseExpr = SolcFacts::unparenthesized(memberAccess->expression());
	auto const* array = typeAs<ArrayType>(baseExpr.annotation().type);
	solAssert(array && array->dataStoredIn(DataLocation::Storage), "push/pop on something that is not a storage array");
	if (array->isByteArrayOrString())
		return buildBytesPushPop(push, baseExpr, *array);

	// push/pop (ArrayPush/ArrayPop) exist only on dynamic storage arrays.
	solAssert(EvmSlotLowering::isStorageStateRef(baseExpr), "array push/pop outside a storage reference");
	return buildStorageArrayPushPop(push, baseExpr, array);
}


} // namespace puyasol::builder
