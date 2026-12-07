/// @file EvmSlotLowering.cpp
/// Resolve Solidity storage paths to EVM word addresses. Value reads/writes
/// live in EvmSlotValueLowering.cpp so address derivation and representation
/// policy can evolve independently.

#include "builder/storage/slot/EvmSlotLowering.h"
#include "builder/solc/NodeOrder.h"
#include "builder/solc/SolcFacts.h"
#include "builder/context/TranslationContext.h"
#include "builder/storage/StorageLayout.h"
#include "builder/storage/slot/SlotHandleAccess.h"
#include "builder/storage/slot/SlotWordCodec.h"
#include "builder/types/TypeCoercion.h"
#include "builder/types/ConversionPlan.h"
#include "builder/types/SolIntType.h"
#include "builder/solc/SolcTypes.h"
#include "Logger.h"

#include <libsolidity/ast/AST.h>
#include <libsolutil/Keccak256.h>
#include <libsolutil/CommonData.h>

#include <algorithm>

namespace puyasol::builder
{

using namespace solidity::frontend;

namespace
{

bool isPersistentStateVar(VariableDeclaration const* _vd)
{
	return _vd && _vd->isStateVariable() && !_vd->isConstant() && !_vd->immutable()
		&& _vd->referenceLocation() != VariableDeclaration::Location::Transient;
}

std::shared_ptr<awst::Expression> toBiguintIndex(
	std::shared_ptr<awst::Expression> _idx, awst::SourceLocation const& _loc)
{
	if (_idx->wtype == awst::WType::uint64Type())
		return awst::makeUInt64ToBiguint(std::move(_idx), _loc);
	if (_idx->wtype && _idx->wtype->kind() == awst::WTypeKind::ARC4UIntN)
		return awst::makeARC4Decode(std::move(_idx), awst::WType::biguintType(), _loc);
	return _idx;
}

/// slot (biguint) → its 32-byte big-endian word form; a constant folds.
std::shared_ptr<awst::Expression> slot32Bytes(
	std::shared_ptr<awst::Expression> _slot, awst::SourceLocation const& _loc)
{
	if (auto const* constant = dynamic_cast<awst::IntegerConstant const*>(_slot.get()))
		return awst::makeBytesConstant(solidity::toBigEndian(solidity::u256(solidity::bigint(constant->value)
			% (solidity::bigint(1) << 256))), _loc);
	return awst::makeWord32(std::move(_slot), _loc);
}

/// A storage-located local/param — the variable IS a slot handle (assigned
/// at declaration / by the call convention).
bool isSlotHandleLocal(VariableDeclaration const* _vd)
{
	return _vd && !_vd->isStateVariable()
		&& (_vd->isLocalVariable() || _vd->isCallableOrCatchParameter())
		&& _vd->referenceLocation() == VariableDeclaration::Location::Storage;
}

/// A non-identifier root (library call returning `T storage`, etc.) whose
/// TYPE designates storage — its built value is the slot handle.
bool isStorageTypedRoot(Expression const& _e)
{
	auto const* t = _e.annotation().type;
	if (!t)
		return false;
	if (typeAs<MappingType>(t))
		return true;
	auto const* rt = dynamic_cast<ReferenceType const*>(t);
	return rt && rt->dataStoredIn(DataLocation::Storage);
}
} // namespace

bool EvmSlotLowering::isStorageStateRef(Expression const& _e)
{
	Expression const* cur = &_e;
	for (;;)
	{
		cur = &SolcFacts::functionExpression(*cur);
		if (auto const* ia = SolcFacts::expressionAs<IndexAccess>(cur))
		{
			// `b[i]` of a bytesN (a state variable `bytes32 public root`, a struct
			// member) reads a byte of the VALUE, not a storage element: it is not a
			// storage reference, and the index applies to the loaded word.
			if (typeAs<FixedBytesType>(ia->baseExpression().annotation().type))
				return false;
			cur = &ia->baseExpression();
			continue;
		}
		if (auto const* ma = SolcFacts::expressionAs<MemberAccess>(cur))
		{
			// Contract-qualified state var (`C.x = g`): same slot as bare `x` —
			// resolveMemberAccess handles it, so the shape test must admit it.
			if (auto const* qvd = dynamic_cast<VariableDeclaration const*>(
					ma->annotation().referencedDeclaration);
				qvd && isPersistentStateVar(qvd))
				return true;
			// Only peel STRUCT member access — `.length`/`.push` etc. are not
			// storage lvalue layers.
			if (typeAs<StructType>(ma->expression().annotation().type))
			{
				cur = &ma->expression();
				continue;
			}
			return false;
		}
		break;
	}
	if (auto const* vd = SolcFacts::referencedVariable(cur))
		return isPersistentStateVar(vd) || isSlotHandleLocal(vd);
	// Non-identifier root: a storage-typed expression (e.g. a library call
	// returning `T storage`) builds to a slot handle.
	return isStorageTypedRoot(*cur);
}

std::shared_ptr<awst::Expression> EvmSlotLowering::dynDataBase(
	std::shared_ptr<awst::Expression> _slot, TargetProfile const& _profile, awst::SourceLocation const& _loc)
{
	// CONSTANT slot (every declared dynamic array): fold the hash in the
	// compiler, so it never runs on chain.
	if (auto const* ic = dynamic_cast<awst::IntegerConstant const*>(_slot.get()))
	{
		auto hash = SlotHandleAccess::foldSlotHash(solidity::toBigEndian(solidity::u256{ic->value}), _profile);
		return awst::makeIntegerConstant(solidity::fromBigEndian<solidity::u256>(hash).str(), _loc, awst::WType::biguintType());
	}
	auto hash = SlotHandleAccess::slotHash(slot32Bytes(std::move(_slot), _loc), _profile, _loc);
	return awst::makeAsBiguint(std::move(hash), _loc);
}

std::shared_ptr<awst::Expression> EvmSlotLowering::mappingEntrySlot(
	std::shared_ptr<awst::Expression> _base,
	std::shared_ptr<awst::Expression> _key,
	Type const* _keyType)
{
	// EVM: entry slot = keccak256(encodedKey ++ slot32). Value-type keys encode
	// as their 32-byte word; string/bytes keys contribute their raw bytes.
	std::shared_ptr<awst::Expression> keyBytes;
	auto const* keyArr = typeAs<ArrayType>(_keyType);
	bool isDynamicBytesKey = keyArr && keyArr->isByteArrayOrString();
	if (isDynamicBytesKey)
	{
		keyBytes = _key->wtype == awst::WType::stringType()
			? awst::makeAsBytes(std::move(_key), m_loc)
			: std::move(_key);
		keyBytes = awst::makeAsBytesIfNeeded(std::move(keyBytes), m_loc);
	}
	else
	{
		// Coerce to the mapped key carrier first (integer literals may build
		// narrower), then take the value's slot-word form.
		auto const* keyW = m_ctx.typeMapper.map(_keyType);
		if (keyW && _key->wtype != keyW
			&& (keyW == awst::WType::uint64Type() || keyW == awst::WType::biguintType()))
			_key = TypeCoercion::coerceScalar(std::move(_key), keyW, m_loc);
		if (auto it = SolIntType::fromSol(_keyType);
			it && it->isSigned && it->bits < 256)
			// Mapping integer keys are ABI words. Signed sub-word keys are
			// sign-extended to 256 bits before hashing, not zero-extended.
			_key = IntCoercion::signExtendToUint256(
				std::move(_key), it->bits, m_loc);
		// bytesN keys are LEFT-aligned in the key word (EVM right-pads), as in a slot.
		auto const* carrier = _key->wtype;
		keyBytes = SlotWordCodec::nativeToPackedBytes(std::move(_key), carrier, 32, m_loc);
	}

	auto preimage = awst::makeConcat(std::move(keyBytes), slot32Bytes(std::move(_base), m_loc), m_loc);
	auto hash = SlotHandleAccess::slotHash(std::move(preimage), m_ctx.typeMapper.profile(), m_loc);
	return awst::makeAsBiguint(std::move(hash), m_loc);
}

EvmSlotLowering::Addr EvmSlotLowering::leafOfType(std::shared_ptr<awst::Expression> _slot, Type const* _type)
{
	return makeLeafAddr(std::move(_slot), nullptr, _type ? _type->storageBytes() : 32, /*alone*/ true, _type);
}

EvmSlotLowering::Addr EvmSlotLowering::makeLeafAddr(
	std::shared_ptr<awst::Expression> _slot,
	std::shared_ptr<awst::Expression> _byteOffset,
	unsigned _size,
	bool _aloneInSlot,
	Type const* _solType)
{
	Addr a;
	a.slot = std::move(_slot);
	a.byteOffset = std::move(_byteOffset);
	a.size = _size;
	a.solType = _solType;
	// Address derivation uses solc slots/strides, not the size of a whole ARC4
	// value. A sparse element can be addressable when its parent array is not.
	a.wtype = m_ctx.typeMapper.tryMapStorageRepresentation(_solType);
	// ARC-4 profile: an address alone in its slot is the whole 32-byte account, so real addresses round-trip.
	// Under the EVM profile it is solc's 20-byte field: a read takes the low 160 bits and a write keeps the rest.
	if (a.wtype == awst::WType::accountType() && _aloneInSlot && !a.byteOffset
		&& m_ctx.typeMapper.profile().addressWidth() == AddressWidth::Account)
		a.size = 32;
	return a;
}

std::optional<EvmSlotLowering::Addr> EvmSlotLowering::resolveHeld(Expression const& _e)
{
	auto address = resolve(_e);
	if (address) address->slot = m_ctx.emitSequencedOperand({}, std::move(address->slot), true, m_loc);
	return address;
}

std::shared_ptr<awst::Expression> EvmSlotLowering::slotOf(Expression const& _e, bool _hold)
{
	auto address = _hold ? resolveHeld(_e) : resolve(_e);
	return address ? std::move(address->slot) : nullptr;
}

std::optional<EvmSlotLowering::Addr> EvmSlotLowering::resolve(Expression const& _e)
{
	auto const& expression = SolcFacts::functionExpression(_e);
	if (&expression != &_e) return resolve(expression);
	if (auto const* id = SolcFacts::expressionAs<Identifier>(&_e))
		return resolveIdentifier(*id);
	if (auto const* ia = SolcFacts::expressionAs<IndexAccess>(&_e))
		return resolveIndexAccess(*ia);
	if (auto const* ma = SolcFacts::expressionAs<MemberAccess>(&_e))
		return resolveMemberAccess(*ma);
	// Ternary of storage refs (`c ? a1 : a2`): resolve each arm in an isolated
	// effect frame and gate its address-derivation effects with the condition.
	// This is the same generic sequencing rule used by SolExpression::lowerConditional, and lets
	// indexed/mapped/member paths recurse here without evaluating the untaken
	// arm (or adding another shape-specific allowance).
	if (auto const* cond = SolcFacts::expressionAs<Conditional>(&_e))
	{
		auto select = m_ctx.lowerSelect(*cond, [&](Expression const& _arm) { return slotOf(_arm, false); }, m_loc);
		if (!select.condition || !select.whenTrue.value || !select.whenFalse.value) return std::nullopt;
		auto const* carrier = select.whenTrue.value->wtype;
		return leafOfType(m_ctx.emitConditional(std::move(select.condition), std::move(select.whenTrue),
			std::move(select.whenFalse), carrier, m_loc), _e.annotation().type);
	}
	// Type conversion over a storage ref (`bytes(a)` on a storage string):
	// same location, different label — peel it.
	if (auto const* fc = SolcFacts::expressionAs<FunctionCall>(&_e))
		if (fc->annotation().kind.set()
			&& *fc->annotation().kind == FunctionCallKind::TypeConversion
			&& !fc->arguments().empty() && isStorageTypedRoot(_e))
			return resolve(*fc->arguments()[0]);
	// Any other storage-typed root (library call returning `T storage`, ...):
	// its built value IS the slot handle.
	if (isStorageTypedRoot(_e))
	{
		// The handle is taken where the root is evaluated: a call that gives it runs once, there, and the place
		// is read through the handle whenever its consumer reads it.
		auto built = m_ctx.takeOperand(m_ctx.lower(_e), m_loc);
		if (built && built->wtype == awst::WType::biguintType())
			return leafOfType(std::move(built), _e.annotation().type);
		Logger::instance().error(
			"storage-typed expression did not lower to a "
			"slot handle", m_loc);
		return std::nullopt;
	}
	Logger::instance().error(
		"unsupported storage expression shape", m_loc);
	return std::nullopt;
}

std::optional<EvmSlotLowering::Addr> EvmSlotLowering::addrForStateVar(
	VariableDeclaration const& _vd)
{
	auto const* sv = m_ctx.storageLayout.getVarInfoById(_vd.id());
	if (!sv)
	{
		// A declaration owned by ANOTHER contract is not a layout bug: some
		// passes speculatively lower a foreign function body (taking
		// `Other.f.selector` registers f as a function-pointer target) and
		// DISCARD the result. Only
		// a variable that should be OURS (this contract or one of its bases)
		// means the layout walk really missed something.
		auto const* owner = dynamic_cast<solidity::frontend::ContractDefinition const*>(
			_vd.scope());
		auto const* self = m_ctx.storageLayout.contract();
		if (owner && self && owner != self && std::ranges::count(self->annotation().linearizedBaseContracts, owner) == 0)
		{
			Logger::instance().debug(
				"skipping foreign state variable '"
				+ _vd.name() + "' (declared in contract " + owner->name()
				+ ", compiling " + self->name() + ")", m_loc);
			return std::nullopt;
		}
		Logger::instance().error(
			"state variable '" + _vd.name() + "'"
			+ (owner ? " (declared in contract " + owner->name() + ")" : "")
			+ " missing from the storage layout", m_loc);
		return std::nullopt;
	}
	auto slot = awst::makeBiguintConstant(sv->slot.str(), m_loc);
	return makeLeafAddr(
		std::move(slot),
		sv->byteOffset
			? awst::makeIntegerConstant(static_cast<uint64_t>(sv->byteOffset), m_loc)
			: nullptr,
		sv->byteSize,
		sv->aloneInSlot, // a lone address is 20 bytes yet owns the whole slot
		_vd.type());
}

std::optional<EvmSlotLowering::Addr> EvmSlotLowering::resolveIdentifier(
	Identifier const& _id)
{
	auto const* vd = SolcFacts::referencedVariable(&_id);
	if (isSlotHandleLocal(vd))
	{
		// Storage-located local/param: the variable holds the slot handle
		// (bound at declaration / by the call convention / asm `.slot :=`).
		auto slot = m_scope.bindings.slotStorageRefs.get(vd->id());
		if (!slot || !dynamic_cast<awst::VarExpression const*>(slot.get()))
			slot = awst::makeVarExpression(
				m_scope.awstVarName(*vd), m_ctx.typeMapper.mapCarrier(*vd), m_loc);
		return leafOfType(std::move(slot), vd->type());
	}
	if (!isPersistentStateVar(vd))
	{
		Logger::instance().error(
			"cannot resolve '" + _id.name()
			+ "' to a storage slot (not a persistent state variable)", m_loc);
		return std::nullopt;
	}
	return addrForStateVar(*vd);
}

std::optional<EvmSlotLowering::Addr> EvmSlotLowering::resolveIndexAccess(
	IndexAccess const& _ia)
{
	auto const* baseType = _ia.baseExpression().annotation().type;
	if (!_ia.indexExpression())
		return std::nullopt;

	auto const* at = typeAs<ArrayType>(baseType);
	if (!typeAs<MappingType>(baseType) && !(at && at->dataStoredIn(DataLocation::Storage)))
	{
		Logger::instance().error(
			"unsupported index-access base in storage", m_loc);
		return std::nullopt;
	}
	if (at && at->isByteArrayOrString())
	{
		Logger::instance().error(
			"bytes/string element access not yet supported",
			m_loc);
		return std::nullopt;
	}
	auto base = resolve(_ia.baseExpression());
	if (!base)
		return std::nullopt;
	pinBeforeIndex(*base);
	auto index = m_ctx.takeOperand(m_ctx.lower(*_ia.indexExpression()), m_loc);
	if (!index)
		return std::nullopt;
	// solc converts a mapping key to the key type first (a hex literal to a
	// left-aligned bytesN, a narrower signed int sign-extended), then hashes.
	if (auto const* mapping = typeAs<MappingType>(baseType))
	{
		if (mapping->keyType()->isValueType())
			index = convertValue(_ia.indexExpression()->annotation().type, mapping->keyType(),
				m_ctx.typeMapper.map(mapping->keyType()), ConversionContext::Argument, std::move(index), m_loc, &m_ctx.preEffects());
		else // a storage string/bytes key hashes its content, not its handle
			index = materializeRefValue(m_ctx, m_scope, std::move(index), _ia.indexExpression()->annotation().type,
				m_ctx.typeMapper.map(mapping->keyType()), m_loc);
	}
	auto const hoisted = [&](NodeMap<Expression, std::string> const& _vars, awst::WType const* _type) {
		auto it = _vars.find(&_ia.baseExpression());
		return it == _vars.end() ? nullptr : awst::makeVarExpression(it->second, _type, m_loc);
	};
	return indexAddr(std::move(*base), std::move(index), baseType,
		hoisted(m_scope.bindings.loopDataBases, m_ctx.typeMapper.mapCarrier(baseType)),
		hoisted(m_scope.bindings.loopLengths, awst::WType::biguintType()));
}

void EvmSlotLowering::pinBeforeIndex(Addr& _base)
{
	if (dynamic_cast<awst::IntegerConstant const*>(_base.slot.get()))
		return;
	_base.slot = awst::makePinned(m_ctx.preEffects(), "__evm_base_", "EvmSlotLowering.base", std::move(_base.slot), m_loc);
}

std::optional<EvmSlotLowering::Addr> EvmSlotLowering::indexAddr(
	Addr _base, std::shared_ptr<awst::Expression> _index, Type const* _container,
	std::shared_ptr<awst::Expression> _dataBase, std::shared_ptr<awst::Expression> _length)
{
	if (auto const* mt = typeAs<MappingType>(_container))
		return leafOfType(mappingEntrySlot(std::move(_base.slot), std::move(_index), mt->keyType()), mt->valueType());

	auto const* at = typeAs<ArrayType>(_container);
	if (!at || at->isByteArrayOrString())
	{
		Logger::instance().error(
			"unsupported index-access base in storage", m_loc);
		return std::nullopt;
	}
	auto idx = toBiguintIndex(_index, m_loc);
	std::shared_ptr<awst::Expression> dataBase;
	if (at->isDynamicallySized())
	{
		// The length assertion and keccak data-base calculation are separate
		// statements.  A storage-returning call may produce the base slot, so
		// bind it to a real temp rather than sharing an EvalOnce node across
		// statement boundaries.
		_base.slot = awst::makePinnedUnlessTrivial(m_ctx.preEffects(), "__evm_base_", "EvmSlotLowering.base",
			std::move(_base.slot), m_loc);
		// Bounds: idx < length word (EVM Panic 0x32 shape). Pin the index —
		// the assert is a separate pre-statement.
		idx = awst::makePinnedUnlessTrivial(m_ctx.preEffects(), "__evm_idx_", "EvmSlotLowering.idx", std::move(idx), m_loc);
		auto len = _length ? std::move(_length) : SlotHandleAccess::readSlot(_base.slot, m_loc);
		auto cmp = awst::makeNumericCompare(
			idx, awst::NumericComparison::Lt, std::move(len), m_loc);
		m_ctx.preEffects().push_back(awst::makeAssertStatement(std::move(cmp), m_loc, "array index out of bounds"));
		dataBase = _dataBase ? std::move(_dataBase) : dynDataBase(_base.slot, m_ctx.typeMapper.profile(), m_loc);
	}
	else
	{
		idx = SlotHandleAccess::boundsCheckIndex(m_ctx.preEffects(), std::move(idx), at, m_loc);
		dataBase = std::move(_base.slot);
	}

	return elemAddr(std::move(dataBase), std::move(idx), at->baseType());
}

std::optional<EvmSlotLowering::Addr> EvmSlotLowering::resolveMemberAccess(
	MemberAccess const& _ma)
{
	// Contract-qualified state variable (`C.x`, `Base.y`, `super.z`): the base is
	// a contract/type expression, not a storage struct. It denotes exactly the
	// same slot as the bare identifier, so resolve the referenced declaration.
	if (auto const* qvd = dynamic_cast<VariableDeclaration const*>(
			_ma.annotation().referencedDeclaration);
		qvd && isPersistentStateVar(qvd))
		return addrForStateVar(*qvd);

	auto const* st = typeAs<StructType>(_ma.expression().annotation().type);
	if (!st || !st->dataStoredIn(DataLocation::Storage))
	{
		Logger::instance().error(
			"unsupported member-access base in storage", m_loc);
		return std::nullopt;
	}
	auto base = resolve(_ma.expression());
	if (!base)
		return std::nullopt;

	auto const* fieldType = _ma.annotation().type;
	return memberAddr(base->slot, st, _ma.memberName(), fieldType);
}

EvmSlotLowering::Addr EvmSlotLowering::elemAddr(
	std::shared_ptr<awst::Expression> _dataBase,
	std::shared_ptr<awst::Expression> _idx,
	Type const* _elemType)
{
	auto l = SlotHandleAccess::layoutFor(_elemType);
	// A biguint slot steps in biguint arithmetic.
	_idx = toBiguintIndex(std::move(_idx), m_loc);
	if (l.strideSlots > 1)
	{
		auto slot = awst::makeBigUIntBinOp(std::move(_dataBase),
			awst::BigUIntBinaryOperator::Add,
			awst::makeBigUIntBinOp(std::move(_idx), awst::BigUIntBinaryOperator::Mult,
				awst::makeBiguintConstant(l.strideSlots.str(), m_loc), m_loc),
			m_loc);
		return makeLeafAddr(std::move(slot), nullptr, 32, true, _elemType);
	}
	if (l.perSlot <= 1)
	{
		auto slot = awst::makeBigUIntBinOp(std::move(_dataBase),
			awst::BigUIntBinaryOperator::Add, std::move(_idx), m_loc);
		return makeLeafAddr(std::move(slot), nullptr, l.size, true, _elemType);
	}
	// Packed elements: slot = base + idx/perSlot, offset = (idx%perSlot)*size.
	auto idxOnce = awst::makeEvalOnce(std::move(_idx), m_loc);
	auto slot = awst::makeBigUIntBinOp(std::move(_dataBase),
		awst::BigUIntBinaryOperator::Add,
		awst::makeBigUIntBinOp(idxOnce, awst::BigUIntBinaryOperator::FloorDiv,
			awst::makeBiguintConstant(std::to_string(l.perSlot), m_loc), m_loc),
		m_loc);
	auto within = awst::makeBigUIntBinOp(idxOnce, awst::BigUIntBinaryOperator::Mod,
		awst::makeBiguintConstant(std::to_string(l.perSlot), m_loc), m_loc);
	auto off = awst::makeUInt64BinOp(awst::makeBiguintToUInt64(std::move(within), m_loc),
		awst::UInt64BinaryOperator::Mult,
		awst::makeIntegerConstant(static_cast<uint64_t>(l.size), m_loc), m_loc);
	return makeLeafAddr(std::move(slot), std::move(off), l.size, false, _elemType);
}

EvmSlotLowering::Addr EvmSlotLowering::memberAddr(
	std::shared_ptr<awst::Expression> _base,
	StructType const* _structType,
	std::string const& _memberName,
	Type const* _memberType)
{
	auto const& off = _structType->storageOffsetsOfMember(_memberName);
	auto const& members = _structType->structDefinition().members();
	bool const alone = !_memberType || m_ctx.typeMapper.tryMapStorageRepresentation(_memberType) != awst::WType::accountType()
		|| std::none_of(members.begin(), members.end(), [&](auto const& member) {
			return member && member->name() != _memberName && _structType->storageOffsetsOfMember(member->name()).first == off.first;
		});
	auto slot = SlotHandleAccess::advance(std::move(_base), awst::makeBiguintConstant(off.first.str(), m_loc), m_loc);
	return makeLeafAddr(std::move(slot),
		off.second
			? awst::makeIntegerConstant(static_cast<uint64_t>(off.second), m_loc)
			: nullptr,
		_memberType ? _memberType->storageBytes() : 32, alone, _memberType);
}

std::shared_ptr<awst::Expression> EvmSlotLowering::coerceToNative(
	std::shared_ptr<awst::Expression> _value, Addr const& _a)
{
	if (!_value || !_a.wtype || _value->wtype == _a.wtype)
		return _value;
	if (_value->wtype == awst::WType::arc4BoolType()
		&& _a.wtype == awst::WType::boolType())
		return awst::makeARC4Decode(std::move(_value), awst::WType::boolType(), m_loc);
	// ARC4 `address` (byte[32] alias) → native account: the backing bytes ARE
	// the address (struct address fields).
	if (_a.wtype == awst::WType::accountType())
		if (auto const* sa = wtypeAs<awst::ARC4StaticArray>(_value->wtype);
			sa && sa->arraySize() == 32)
			return awst::makeAsAccount(awst::makeAsBytes(std::move(_value), m_loc), m_loc);
	if (_a.wtype == awst::WType::boolType()
		&& (_value->wtype == awst::WType::uint64Type()
			|| _value->wtype == awst::WType::biguintType()))
	{
		// bool carried numerically (0/1): the word codec's ternary needs a
		// REAL bool condition (the backend rejects a numeric one).
		auto const* carrier = _value->wtype;
		return awst::makeNumericCompare(std::move(_value),
			awst::NumericComparison::Ne,
			awst::makeIntegerConstant("0", m_loc, carrier),
			m_loc);
	}
	if (_value->wtype && _value->wtype->kind() == awst::WTypeKind::ARC4UIntN)
		_value = awst::makeARC4Decode(std::move(_value), awst::WType::biguintType(), m_loc);
	bool valueNum = _value->wtype == awst::WType::uint64Type()
		|| _value->wtype == awst::WType::biguintType();
	bool targetNum = _a.wtype == awst::WType::uint64Type()
		|| _a.wtype == awst::WType::biguintType();
	if (valueNum && targetNum)
		return TypeCoercion::coerceScalar(std::move(_value), _a.wtype, m_loc);
	// `bytes32 role = keccak256("MINTER_ROLE")`: an UNSIZED bytes value already holds a sized
	// `bytesN` target's bytes, but puya rejects the differing types, so it is relabelled.
	if (auto const* bw = wtypeAs<awst::BytesWType>(_a.wtype);
		bw && bw->length().has_value())
		if (auto const* src = wtypeAs<awst::BytesWType>(_value->wtype); src && !src->length().has_value()
			&& !awst::structurallyEquivalent(_value->wtype, _a.wtype))
			return awst::makeReinterpretCast(std::move(_value), _a.wtype, m_loc);
	return _value;
}

} // namespace puyasol::builder
