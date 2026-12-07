/// @file EvmSlotValueLowering.cpp
/// Reading, materialising, writing, and clearing values after
/// EvmSlotLowering has resolved their storage word addresses.

#include "builder/storage/slot/EvmSlotLowering.h"
#include "builder/avm/BuildArtifacts.h"
#include "builder/abi/EvmValueCodec.h"
#include "builder/storage/slot/SlotHandleAccess.h"
#include "builder/storage/slot/runtime/EvmSlotCodec.h"
#include "builder/storage/StorageLayout.h"
#include "builder/storage/slot/SlotWordCodec.h"
#include "builder/types/TypeCoercion.h"
#include "builder/types/ConversionPlan.h"
#include "builder/types/Arc4Defaults.h"
#include "builder/solc/SolcTypes.h"
#include "awst/NameGen.h"
#include "AvmLimits.h"
#include "Logger.h"

#include <libsolutil/Keccak256.h>
// Uses solc AST/Type definitions directly; the hub headers only
// forward-declare them.
#include <libsolidity/ast/AST.h>
#include <libsolidity/ast/Types.h>

#include <algorithm>
#include <functional>
#include <limits>
#include <map>
#include <set>

namespace puyasol::builder
{

using namespace solidity::frontend;

namespace
{
/// ARC4Decode target for a bytes-like leaf: puya type-checks the decode, so a
/// Solidity `string` (arc4 len+utf8[]) must decode to `string`, not `bytes`.
awst::WType const* bytesLikeDecodeTarget(solidity::frontend::Type const* _t)
{
	if (auto const* at = typeAs<solidity::frontend::ArrayType>(_t))
		if (at->isString())
			return awst::WType::stringType();
	return awst::WType::bytesType();
}
} // namespace

bool EvmSlotLowering::isBytesLike(Type const* _t)
{
	auto const* at = typeAs<ArrayType>(_t);
	return at && at->isByteArrayOrString();
}

std::shared_ptr<awst::Expression> EvmSlotLowering::bytesDataBase(std::shared_ptr<awst::Expression> const& _slot)
{
	auto const* constant = dynamic_cast<awst::IntegerConstant const*>(_slot.get());
	if (!constant) return awst::makeBytesConstant({}, m_loc);
	return awst::makeBytesConstant(SlotHandleAccess::foldSlotHash(
		solidity::toBigEndian(solidity::u256(constant->value)), m_ctx.typeMapper.profile()), m_loc);
}

namespace
{
std::shared_ptr<awst::SubroutineCallExpression> bytesRuntimeCall(StorageRoutine _routine, awst::WType const* _ret,
	EvmSlotLowering::Addr const& _a, std::shared_ptr<awst::Expression> _base, awst::SourceLocation const& _loc,
	std::vector<std::pair<char const*, std::shared_ptr<awst::Expression>>> _extra = {})
{
	auto args = SlotHandleAccess::slotArgs(_a.slot, _loc);
	if (_base) awst::pushCallArg(args, kBytesBaseParam, std::move(_base));
	for (auto& [name, value]: _extra) awst::pushCallArg(args, name, std::move(value));
	return awst::makeSubroutineCall(awst::SubroutineID{storageRoutineId(_routine)}, _ret, _loc, std::move(args));
}
} // namespace

std::shared_ptr<awst::Expression> EvmSlotLowering::readBytesValue(Addr const& _a)
{
	auto call = bytesRuntimeCall(StorageRoutine::BytesRead, awst::WType::bytesType(), _a, bytesDataBase(_a.slot),
		m_loc);
	auto const* at = typeAs<ArrayType>(_a.solType);
	if (at && at->isString())
		return awst::makeReinterpretCast(
			std::move(call), awst::WType::stringType(), m_loc);
	return call;
}

std::shared_ptr<awst::Expression> EvmSlotLowering::bytesLength(Addr const& _a)
{
	return bytesRuntimeCall(StorageRoutine::BytesLength, awst::WType::biguintType(), _a, nullptr, m_loc);
}

std::shared_ptr<awst::Expression> EvmSlotLowering::bytesIndex(std::shared_ptr<awst::Expression> _index,
	awst::SourceLocation const& _loc)
{
	return _index && _index->wtype == awst::WType::uint64Type() ? awst::makeUInt64ToBiguint(std::move(_index), _loc) : _index;
}

std::shared_ptr<awst::Expression> EvmSlotLowering::bytesElement(Addr const& _a, std::shared_ptr<awst::Expression> _index)
{
	return bytesRuntimeCall(StorageRoutine::BytesGet, awst::WType::bytesType(), _a, bytesDataBase(_a.slot), m_loc,
		{{"__i", bytesIndex(std::move(_index), m_loc)}});
}

void EvmSlotLowering::writeBytesElement(Addr const& _a, std::shared_ptr<awst::Expression> _index,
	std::shared_ptr<awst::Expression> _byte, std::vector<std::shared_ptr<awst::Statement>>& _out)
{
	_out.push_back(awst::makeExpressionStatement(bytesRuntimeCall(StorageRoutine::BytesSet, awst::WType::voidType(), _a,
		bytesDataBase(_a.slot), m_loc,
		{{"__i", bytesIndex(std::move(_index), m_loc)}, {"__b", awst::makeAsBytes(std::move(_byte), m_loc)}}), m_loc));
}

void EvmSlotLowering::pushBytesElement(Addr const& _a, std::shared_ptr<awst::Expression> _byte,
	std::vector<std::shared_ptr<awst::Statement>>& _out)
{
	_out.push_back(awst::makeExpressionStatement(bytesRuntimeCall(StorageRoutine::BytesPush, awst::WType::voidType(),
		_a, bytesDataBase(_a.slot), m_loc, {{"__b", awst::makeAsBytes(std::move(_byte), m_loc)}}), m_loc));
}

std::shared_ptr<awst::Expression> EvmSlotLowering::pushEmptyBytesElement(Addr const& _a)
{
	return bytesRuntimeCall(StorageRoutine::BytesPushEmpty, awst::WType::biguintType(), _a, bytesDataBase(_a.slot),
		m_loc);
}

void EvmSlotLowering::popBytesElement(Addr const& _a, std::vector<std::shared_ptr<awst::Statement>>& _out)
{
	_out.push_back(awst::makeExpressionStatement(
		bytesRuntimeCall(StorageRoutine::BytesPop, awst::WType::voidType(), _a, bytesDataBase(_a.slot), m_loc), m_loc));
}

void EvmSlotLowering::writeBytesValue(
	Addr const& _a,
	std::shared_ptr<awst::Expression> _value,
	std::vector<std::shared_ptr<awst::Statement>>& _out)
{
	if (_value)
		_value = awst::makeAsBytesIfNeeded(std::move(_value), m_loc);
	_out.push_back(awst::makeExpressionStatement(bytesRuntimeCall(StorageRoutine::BytesWrite, awst::WType::voidType(),
		_a, bytesDataBase(_a.slot), m_loc, {{"__val", std::move(_value)}}), m_loc));
}

std::shared_ptr<awst::Expression> EvmSlotLowering::materializeRefValue(
	ContractContext& _ctx,
	Context& _scope,
	std::shared_ptr<awst::Expression> _value,
	solidity::frontend::Type const* _srcSolType,
	awst::WType const* _targetW,
	awst::SourceLocation const& _loc)
{
	if (!_value || !_targetW || _value->wtype != awst::WType::biguintType())
		return _value;
	auto k = _targetW->kind();
	if (k != awst::WTypeKind::ARC4Struct
		&& k != awst::WTypeKind::ARC4StaticArray
		&& k != awst::WTypeKind::ARC4DynamicArray
		&& !(isBytesLike(_srcSolType)
			&& (k == awst::WTypeKind::Bytes || _targetW == awst::WType::stringType())))
		return _value;
	if (!_srcSolType
		|| !_srcSolType->dataStoredIn(solidity::frontend::DataLocation::Storage)
		|| (!typeAs<StructType>(_srcSolType) && !typeAs<ArrayType>(_srcSolType)))
		return _value;
	Addr a;
	a.slot = std::move(_value);
	a.wtype = _targetW;
	return EvmSlotLowering(_ctx, _scope, _loc).readAny(a, _srcSolType);
}

std::shared_ptr<awst::Expression> EvmSlotLowering::materializeRefValue(
	ContractContext& _ctx,
	std::shared_ptr<awst::Expression> _value,
	solidity::frontend::Type const* _srcSolType,
	awst::WType const* _targetW,
	awst::SourceLocation const& _loc)
{
	if (!_ctx.currentScope)
		return _value;
	return materializeRefValue(
		_ctx, *_ctx.currentScope, std::move(_value), _srcSolType, _targetW, _loc);
}

std::shared_ptr<awst::Expression> EvmSlotLowering::convertOperand(
	ContractContext& _ctx,
	Context& _scope,
	std::shared_ptr<awst::Expression> _value,
	solidity::frontend::Type const* _source,
	solidity::frontend::Type const* _target,
	awst::WType const* _targetW,
	ConversionContext _context,
	awst::SourceLocation const& _loc)
{
	if (!_value) return _value;
	// Per component, as convertValue converts a tuple: each storage component
	// is copied where its target is a value, and stays a handle where it is one.
	auto const* sourceTuple = typeAs<TupleType>(_source);
	auto const* targetTuple = typeAs<TupleType>(_target);
	auto const* targetW = wtypeAs<awst::WTuple>(_targetW);
	if (sourceTuple && targetTuple && targetW && wtypeAs<awst::WTuple>(_value->wtype)
		&& !targetTuple->components().empty()
		&& sourceTuple->components().size() == targetTuple->components().size()
		&& targetW->types().size() == targetTuple->components().size()
		&& std::any_of(sourceTuple->components().begin(), sourceTuple->components().end(), [](auto const* type) {
			return type && type->dataStoredIn(DataLocation::Storage); }))
	{
		auto items = awst::tupleItems(std::move(_value), _loc, &_ctx.preEffects());
		auto result = awst::makeTupleExpression(targetW, _loc);
		for (size_t i = 0; i < items.size(); ++i)
			result->items.push_back(convertOperand(_ctx, _scope, std::move(items[i]), sourceTuple->components()[i],
				targetTuple->components()[i], targetW->types()[i], _context, _loc));
		return result;
	}
	_value = materializeRefValue(_ctx, _scope, std::move(_value), _source, _targetW, _loc);
	return convertValue(_source, _target, _targetW, _context, std::move(_value), _loc, &_ctx.preEffects());
}

bool EvmSlotLowering::lowerStructValue(Addr const& _a, ValueDir& _d)
{
	auto const* st = typeAs<StructType>(_a.solType);
	auto const* structW = st
		? wtypeAs<awst::ARC4Struct>(m_ctx.typeMapper.map(st)) : nullptr;
	if (!st || !structW || (_d.write && !_d.value))
	{
		Logger::instance().error(_d.write
			? "unsupported whole-struct storage write"
			: "cannot materialise non-struct storage "
				"aggregate as a value", m_loc);
		return false;
	}

	if (_d.write && !awst::structurallyEquivalent(_d.value->wtype, structW))
		return lowerStructMembers(_a, _d, true);
	// The slot runtime is unit-wide, just like recursive aggregate clearing.
	// Key by solc's located type, not a struct name or a particular state root.
	// Bytes are value snapshots; neither reads nor writes share mutable args.
	auto& arts = m_ctx.typeMapper.artifacts();
	auto const* bytes = awst::WType::bytesType();
	auto const* returnType = _d.write ? awst::WType::voidType() : bytes;
	// The helper takes the handle in the program's representation.
	auto [args, handle] = SlotHandleAccess::handleParams("", m_loc);
	if (_d.write) args.emplace_back("value", bytes, m_loc);
	bool built = true;
	auto const id = outlinedHelper(arts, std::string(_d.write ? "storage-write:" : "storage-read:") + st->identifier(), [&] {
		return std::string(_d.write ? "__puyasol_storage_encode_" : "__puyasol_storage_decode_")
			+ std::to_string(arts.bufferSubroutines.size());
	}, std::move(args), returnType, false, m_loc, [&](awst::Block& _body) {
		// Nested reads queue their temporaries into the active effect frame.
		// Capture them inside the helper, never into its first caller's body.
		auto lowered = m_ctx.lowerOperand([&]() {
			Addr address;
			address.slot = handle;
			address.solType = st;
			address.wtype = structW;
			ValueDir direction{_d.write, _d.write ? awst::makeReinterpretCast(
				awst::makeVarExpression("value", bytes, m_loc), structW, m_loc) : nullptr, m_ctx.preEffects()};
			if (!lowerStructMembers(address, direction)) return false;
			direction.out.push_back(awst::makeReturnStatement(
				_d.write ? nullptr : awst::makeAsBytes(std::move(direction.value), m_loc), m_loc));
			return true;
		});
		built = lowered.value;
		if (!built) return;
		solAssert(lowered.effects.post.empty(), "an array element's lowering left statements to run after it");
		_body.body = std::move(lowered.effects.pre);
	});
	if (!built) return false;
	auto call = awst::makeSubroutineCall(awst::SubroutineID{id}, returnType, m_loc,
		SlotHandleAccess::slotArgs(_a.slot, m_loc, false));
	if (_d.write)
	{
		awst::pushCallArg(call->args, awst::makeAsBytes(std::move(_d.value), m_loc));
		_d.out.push_back(awst::makeExpressionStatement(std::move(call), m_loc));
	}
	else
		_d.value = awst::makeReinterpretCast(std::move(call), structW, m_loc);
	return true;
}

bool EvmSlotLowering::lowerStructMembers(Addr const& _a, ValueDir& _d, bool _userFrame)
{
	auto const* st = typeAs<StructType>(_a.solType);
	auto const* structW = wtypeAs<awst::ARC4Struct>(m_ctx.typeMapper.map(st));
	// pin the base once — members read in separate sub-expressions / write
	// in separate statements
	std::string bs = (_d.write ? "__evm_stw_" : "__evm_stv_")
		+ std::to_string(awst::NameGen::next(
			_d.write ? "EvmSlotLowering.structW" : "EvmSlotLowering.structVal"));
	if (_userFrame) bs = awst::generatedName(bs);
	auto const* handleW = _a.slot->wtype;
	_d.out.push_back(awst::makeAssignmentStatement(awst::makeVarExpression(bs, handleW, m_loc), _a.slot, m_loc));
	auto baseVar = [&]() { return awst::makeVarExpression(bs, handleW, m_loc); };
	// a write pins the struct value too; a read collects into a NewStruct
	std::string vs = bs + "_v";
	awst::WType const* valW = nullptr;
	std::shared_ptr<awst::NewStruct> ns;
	if (_d.write)
	{
		valW = _d.value->wtype ? _d.value->wtype
			: static_cast<awst::WType const*>(structW);
		_d.out.push_back(awst::makeAssignmentStatement(
			awst::makeVarExpression(vs, valW, m_loc), std::move(_d.value), m_loc));
	}
	else
		ns = awst::makeNewStruct(structW, m_loc);
	auto valVar = [&]() {
		return awst::makeVarExpression(vs, valW, m_loc);
	};
	// Value members' words move as spans, a run of words at a time (wordRuns):
	// one read (and one write) instead of a read-modify-write per member.
	// Packed addresses keep their typed leaf.
	bool packedAddress = false;
	for (auto const& m: st->structDefinition().members())
		if (m && m->type()->isValueType())
			packedAddress |= memberAddr(baseVar(), st, m->name(), m->type()).size == 20
				&& m_ctx.typeMapper.map(m->type()) == awst::WType::accountType();
	std::vector<WordRun> runs;
	if (!packedAddress)
		for (auto const& run: wordRuns(st, false))
			if (_d.write ? run.spansWrite() : run.spansRead()) runs.push_back(run);
	auto runOf = [&](std::string const& _member) -> WordRun const* {
		auto const word = st->storageOffsetsOfMember(_member).first;
		for (auto const& run: runs)
			if (run.holds(word)) return &run;
		return nullptr;
	};
	auto spanVar = [&](WordRun const& _run) {
		return awst::makeVarExpression(bs + "_span_" + _run.first.str(), awst::WType::bytesType(), m_loc);
	};
	auto spanSlot = [&](WordRun const& _run) -> std::shared_ptr<awst::Expression> {
		return SlotHandleAccess::advance(baseVar(), awst::makeBiguintConstant(_run.first.str(), m_loc), m_loc);
	};
	// A run of whole-word members alone is rebuilt from them; any other is read first.
	for (auto const& run: runs)
		_d.out.push_back(awst::makeAssignmentStatement(spanVar(run), _d.write && run.rebuilt()
			? awst::makeBzero(static_cast<int>(run.count * 32), m_loc)
			: SlotHandleAccess::readSpan(spanSlot(run), awst::makeIntegerConstant(run.count, m_loc), m_loc), m_loc));
	std::map<solidity::u256, std::shared_ptr<awst::Expression>> words;
	// A bool field read as `getbit` off the struct bytes (uint64 0/1): the field access would
	// re-pack the bit as an arc4.bool for the slot codec to unpack again (9 ops where 5 suffice).
	auto boolFieldBit = [&](std::string const& name, awst::WType const* fieldW, auto& fa)
		-> std::shared_ptr<awst::Expression> {
		auto bit = fieldW == awst::WType::arc4BoolType() ? arc4BoolFieldBit(structW, name) : std::nullopt;
		if (!bit) return nullptr;
		fa.wtype = awst::WType::uint64Type();
		return awst::makeGetbit(valVar(), awst::makeIntegerConstant(*bit, m_loc), m_loc);
	};
	// Members copied: mapping content lives at keccak-derived slots and is never
	// copied (Solidity skips mapping members on whole-struct assignment too).
	auto copied = [&](auto const& _m) { return _m && !typeAs<MappingType>(_m->type()); };
	// ARC4 struct fields carry ARC4 wtypes.
	auto field = [&](auto const& _m) {
		awst::WType const* fieldW = awst::structFieldType(structW, _m->name());
		return fieldW ? fieldW : m_ctx.typeMapper.map(_m->type());
	};
	// A spanned write packs the value members into their span and stores it before
	// the other members, which may live in the span's gaps and are rewritten afterwards.
	if (_d.write && !runs.empty())
	{
		for (auto const& m: st->structDefinition().members())
		{
			if (!copied(m) || !m->type()->isValueType())
				continue;
			auto const* run = runOf(m->name());
			if (!run)
				continue;
			auto fa = memberAddr(baseVar(), st, m->name(), m->type());
			fa.solType = m->type();
			if (!fa.wtype) fa.wtype = m_ctx.typeMapper.map(m->type());
			auto nat = boolFieldBit(m->name(), awst::structFieldType(structW, m->name()), fa);
			if (!nat)
				nat = coerceToNative(awst::makeFieldExpression(valVar(), m->name(), field(m), m_loc), fa);
			if (!nat) return false;
			if (nat->wtype != fa.wtype && nat->wtype != awst::WType::biguintType())
				nat = TypeCoercion::coerceForAssignment(std::move(nat), fa.wtype, m_loc);
			auto packed = nat->wtype == awst::WType::biguintType() && fa.size == 32
				? awst::makeFittingWord32(std::move(nat), m_loc)
				: SlotWordCodec::nativeToPackedBytes(std::move(nat), fa.wtype, fa.size, m_loc);
			auto const offsets = st->storageOffsetsOfMember(m->name());
			uint64_t const at = static_cast<uint64_t>(offsets.first - run->first) * 32 + 32 - fa.size - offsets.second;
			_d.out.push_back(awst::makeAssignmentStatement(spanVar(*run), awst::makeReplace3(spanVar(*run),
				awst::makeIntegerConstant(at, m_loc), std::move(packed), m_loc), m_loc));
		}
		for (auto const& run: runs)
			_d.out.push_back(SlotHandleAccess::writeSpan(spanSlot(run), spanVar(run), m_loc));
	}
	for (auto const& m: st->structDefinition().members())
	{
		if (!copied(m) || (_d.write && m->type()->isValueType() && runOf(m->name())))
			continue;
		auto fa = memberAddr(baseVar(), st, m->name(), m->type());
		awst::WType const* fieldW = awst::structFieldType(structW, m->name());
		if (_d.write)
		{
			auto value = boolFieldBit(m->name(), fieldW, fa);
			if (!value)
				value = awst::makeFieldExpression(valVar(), m->name(), field(m), m_loc);
			if (!writeAny(fa, m->type(), std::move(value), _d.out))
				return false;
			continue;
		}
		std::shared_ptr<awst::Expression> v;
		if (m->type()->isValueType())
		{
			// One main-word read per occupied slot. Decoding still uses the
			// same declared-type leaf policy as a direct field/element read.
			auto offset = st->storageOffsetsOfMember(m->name()).first;
			auto& word = words[offset];
			if (!word)
			{
				auto const* run = runOf(m->name());
				word = awst::makeVarExpression(bs + "_word_" + offset.str(), awst::WType::biguintType(), m_loc);
				_d.out.push_back(awst::makeAssignmentStatement(word, run
					? awst::makeAsBiguint(awst::makeExtract(spanVar(*run), static_cast<int>((offset - run->first) * 32), 32,
						m_loc), m_loc)
					: SlotHandleAccess::readSlot(fa.slot, m_loc), m_loc));
			}
			v = readValue(fa, word);
		}
		else v = readAny(fa, m->type());
		if (!v) return false;
		v = valueToArc4(m->type(), std::move(v), fieldW, m_loc);
		ns->values[m->name()] = std::move(v);
	}
	if (!_d.write)
		_d.value = ns;
	return true;
}

namespace
{
/// (storage bytes, ARC4 bytes, elements-per-slot) for a dynamic array element.
/// ARC4 width differs from storage width for `address` (20 stored, 32 encoded)
/// and for sub-word ints only when the ARC4 alias rounds up — both are read
/// straight off the mapped element wtype so the two never drift.
struct DynElemMetrics
{
	unsigned size = 32;
	unsigned arc4Width = 32;
	unsigned perSlot = 1;
	unsigned lanesPerElem = 1;   // fixed-array / uniform-struct elements: the
	                             // element is this many LANES, identical in
	                             // slot layout and ARC4 concatenation order
	bool bitPacked = false;       // fixed bool[N]: byte lanes in EVM storage,
	                              // MSB-first bits in each ARC4 element
	bool ok = false;
	/// Every lane is a whole storage word that its ARC4 bytes spell: the element's bytes are its storage words.
	bool wholeWords() const { return ok && size == 32 && arc4Width == 32 && !bitPacked; }
};

DynElemMetrics dynElemMetrics(
	solidity::frontend::Type const* _elemType, awst::WType const* _elemW, AddressWidth _addresses)
{
	DynElemMetrics m;
	if (!_elemType || !_elemW)
		return m;
	// FIXED-array element (uint256[2], uint24[3]): lanes are the inner
	// scalars. A scalar base is accepted when its lanes are full words or the
	// element packs into ONE slot; an aggregate base keeps its own slots.
	if (auto const* fat = typeAs<solidity::frontend::ArrayType>(_elemType);
		fat && !fat->isDynamicallySized() && !fat->isByteArrayOrString())
	{
		auto const* sa = wtypeAs<awst::ARC4StaticArray>(_elemW);
		if (!sa)
			return m;
		// Solidity gives every bool one storage byte, while ARC4 packs a
		// bool[N] into ceil(N/8) bytes, MSB-first. A fixed array used as a
		// dynamic-array element starts on a fresh EVM slot, so support the
		// one-slot form here and let the runtime codec reset its ARC4 bit
		// cursor at every outer-element boundary.
		if (typeAs<solidity::frontend::BoolType>(fat->baseType())
			&& sa->elementType() == awst::WType::arc4BoolType())
		{
			auto lanesU = fat->length();
			if (lanesU == 0 || lanesU > 32)
				return m;
			unsigned lanes = static_cast<unsigned>(lanesU);
			return {1, (lanes + 7u) / 8u, lanes, lanes, true, true};
		}
		auto inner = dynElemMetrics(fat->baseType(), sa->elementType(), _addresses);
		if (!inner.ok || inner.bitPacked)
			return m;
		auto lanesU = fat->length();
		if (lanesU == 0 || lanesU > 64
			|| inner.lanesPerElem > 64 / static_cast<unsigned>(lanesU))
			return m;
		unsigned lanes = static_cast<unsigned>(lanesU);
		// uint8[1] is one lane too, but each inner array starts its own slot.
		bool const scalarBase = !typeAs<solidity::frontend::ArrayType>(fat->baseType())
			&& !typeAs<solidity::frontend::StructType>(fat->baseType());
		if (scalarBase && inner.size != 32 && lanes * inner.size > 32)
			return m;
		// A nested fixed array starts on the same storage alignment as its
		// immediate child. Preserve that child's lanes-per-slot and multiply
		// only the logical lanes in one outer element. This recursively flattens
		// uint8[2][3][4] (and full-word equivalents) without assuming a rank.
		return {inner.size, inner.arc4Width, scalarBase ? (inner.size == 32 ? 1u : lanes) : inner.perSlot,
			lanes * inner.lanesPerElem, false, true};
	}
	// Uniform STRUCT element (struct S { uint256 a; uint256 b; }): every
	// member a full-slot 32-byte value whose ARC4 encoding is its canonical
	// word — the element is a plain word concatenation.
	if (auto const* st = typeAs<solidity::frontend::StructType>(_elemType))
	{
		auto const* sw = wtypeAs<awst::ARC4Struct>(_elemW);
		if (!sw)
			return m;
		unsigned lanes = 0;
		for (auto const& mem: st->structDefinition().members())
		{
			if (!mem || !mem->type())
				return m;
			auto const* mt = mem->type();
			if (!mt->isValueType() || mt->storageBytes() != 32)
				return m;
			if (typeAs<solidity::frontend::FixedBytesType>(mt) == nullptr
				&& mt->category() != solidity::frontend::Type::Category::Integer)
				return m;
			++lanes;
		}
		if (lanes == 0 || lanes > 64)
			return m;
		return {32, 32, 1, lanes, false, true};
	}
	if (_elemType->isDynamicallySized()
		|| !_elemType->isValueType())
		return m;
	m.size = puyasol::builder::SlotHandleAccess::layoutFor(_elemType).size;
	if (m.size == 0 || m.size > 32)
		return m;
	bool const isAddress = _elemW == awst::WType::accountType() || awst::isArc4Address(_elemW);
	// An address ELEMENT of a dynamic array occupies a whole slot on its own
	// (20 bytes packs 1-per-slot either way), and the writer stores the full
	// 32-byte Algorand account there. Slicing the EVM 20-byte width back out
	// would drop the account's high 12 bytes, so the aggregate read would
	// disagree with the element-wise read of the SAME storage. Addresses are
	// Algorand accounts here, so take the whole word.
	//
	// Deliberately scoped to the alone-in-a-slot case — the same rule the
	// packed-slot-address getter uses. An address PACKED beside other fields
	// keeps its 20-byte EVM width, so struct layouts stay asm-compatible.
	// ARC-4 profile only: under the EVM profile the element is solc's 20-byte field.
	if (isAddress && m.size == 20 && _addresses == AddressWidth::Account)
		m.size = 32;
	m.perSlot = 32u / m.size;
	if (auto const* ui = wtypeAs<awst::ARC4UIntN>(_elemW))
		m.arc4Width = static_cast<unsigned>(ui->n()) / 8u;
	else if (isAddress)
		m.arc4Width = 32;
	else if (auto const* sa = wtypeAs<awst::ARC4StaticArray>(_elemW))
		m.arc4Width = static_cast<unsigned>(sa->arraySize());
	else if (_elemW == awst::WType::arc4BoolType())
		return m;   // ARC4 bool is BIT-packed — not a byte-width element
	else
		m.arc4Width = m.size;
	if (m.arc4Width < m.size)
		return m;
	m.ok = true;
	return m;
}

/// The dynamic-array codec instance for an element shape: its subroutine id,
/// recorded so the storage dispatch emits that instance (metrics baked in).
std::string dynArrayCodecId(BuildArtifacts& _arts, DynElemMetrics const& _m, bool _write)
{
	BuildArtifacts::DynArrayShape const shape{_m.size, _m.arc4Width, _m.perSlot, _m.lanesPerElem, unsigned{_m.bitPacked}};
	_arts.noteDynArrayShape(shape);
	return EvmSlotCodec::dynArrayCodecId(_write, shape);
}

/// The value's first byte in its big-endian word: 32 - byteOffset - size.
std::shared_ptr<awst::Expression> windowStart(EvmSlotLowering::Addr const& _a, awst::SourceLocation const& _loc)
{
	std::shared_ptr<awst::Expression> start = awst::makeIntegerConstant(static_cast<uint64_t>(32 - _a.size), _loc);
	if (_a.byteOffset)
		start = awst::makeUInt64BinOp(std::move(start), awst::UInt64BinaryOperator::Sub, _a.byteOffset, _loc);
	return start;
}
} // namespace

bool EvmSlotLowering::lowerArrayValue(
	Addr const& _a, ArrayType const* _at, ValueDir& _d)
{
	if (!_at)
		return false;
	if (!_at->isDynamicallySized())
		return lowerFixedArray(_a, _at, _d);
	// T[] of a leaf element uses the shared codec; nesting (T[][]) and mixed
	// trees take the type-directed loop, whose T[] children reach the codec.
	auto const* arrW = m_ctx.typeMapper.map(_at);
	auto const* arrDyn = wtypeAs<awst::ARC4DynamicArray>(arrW);
	auto const* nested = typeAs<ArrayType>(_at->baseType());
	auto metrics = arrDyn && !(nested && nested->isDynamicallySized() && !nested->isByteArrayOrString())
		? dynElemMetrics(_at->baseType(), arrDyn->elementType(), m_ctx.typeMapper.profile().addressWidth())
		: DynElemMetrics{};
	// both codecs consume the written value as raw ARC4 bytes
	if (_d.write && _d.value->wtype != awst::WType::bytesType())
		_d.value = awst::makeReinterpretCast(
			std::move(_d.value), awst::WType::bytesType(), m_loc);
	if (!metrics.ok)
		return lowerDynArrayGeneric(_a, _at, arrW, _d);
	// Elements that are whole words: the value's bytes are the storage words, written and read as spans.
	if (metrics.wholeWords())
	{
		auto& artifacts = m_ctx.typeMapper.artifacts();
		_d.write ? artifacts.noteWordArrayStore(metrics.lanesPerElem) : artifacts.noteWordArrayLoad(metrics.lanesPerElem);
		auto call = awst::makeSubroutineCall(awst::SubroutineID{_d.write
			? EvmSlotCodec::wordArrayStoreId(metrics.lanesPerElem)
			: EvmSlotCodec::wordArrayLoadId(metrics.lanesPerElem)},
			_d.write ? awst::WType::voidType() : awst::WType::bytesType(), m_loc, SlotHandleAccess::slotArgs(_a.slot, m_loc));
		if (!_d.write)
		{
			_d.value = awst::makeReinterpretCast(std::move(call), arrW, m_loc);
			return true;
		}
		awst::pushCallArg(call->args, "__val", std::move(_d.value));
		_d.out.push_back(awst::makeExpressionStatement(std::move(call), m_loc));
		return true;
	}
	auto call = awst::makeSubroutineCall(awst::SubroutineID{dynArrayCodecId(m_ctx.typeMapper.artifacts(), metrics, _d.write)},
		_d.write ? awst::WType::voidType() : awst::WType::bytesType(), m_loc, SlotHandleAccess::slotArgs(_a.slot, m_loc));
	if (_d.write)
	{
		awst::pushCallArg(call->args, "__val", std::move(_d.value));
		_d.out.push_back(awst::makeExpressionStatement(std::move(call), m_loc));
	}
	else
		_d.value = awst::makeReinterpretCast(std::move(call), arrW, m_loc);
	return true;
}

/// The shape and names a general array traversal shares between its read and write.
struct EvmSlotLowering::GenericArray
{
	using Expr = std::shared_ptr<awst::Expression>;
	solidity::frontend::Type const* elemType;
	bool dynamic;
	unsigned headerBytes;
	unsigned sourceCount;
	awst::WType const* elemArc4;
	bool elemDynamic;
	bool bitPacked;
	int elemSize;
	awst::WType const* handleW;
	std::string prefix;
	int uid;
	awst::SourceLocation loc;

	std::string name(char const* _tag) const { return prefix + _tag + "_" + std::to_string(uid); }
	Expr hv(std::string const& _n) const { return awst::makeVarExpression(_n, handleW, loc); }
	Expr uv(std::string const& _n) const { return awst::makeVarExpression(_n, awst::WType::uint64Type(), loc); }
	Expr xv(std::string const& _n) const { return awst::makeVarExpression(_n, awst::WType::bytesType(), loc); }
	Expr u64c(uint64_t _v) const { return awst::makeIntegerConstant(_v, loc); }
	std::shared_ptr<awst::Statement> set(Expr _t, Expr _v) const { return awst::makeAssignmentStatement(std::move(_t), std::move(_v), loc); }
	Expr add(Expr _a, Expr _b) const { return awst::makeUInt64BinOp(std::move(_a), awst::UInt64BinaryOperator::Add, std::move(_b), loc); }
	Expr mul(Expr _a, Expr _b) const { return awst::makeUInt64BinOp(std::move(_a), awst::UInt64BinaryOperator::Mult, std::move(_b), loc); }
	Expr sub(Expr _a, Expr _b) const { return awst::makeUInt64BinOp(std::move(_a), awst::UInt64BinaryOperator::Sub, std::move(_b), loc); }
	Expr lt(Expr _a, Expr _b) const { return awst::makeNumericCompare(std::move(_a), awst::NumericComparison::Lt, std::move(_b), loc); }
	std::shared_ptr<awst::Statement> loop(std::shared_ptr<awst::Block> _body, std::string const& _bound) const
	{
		return awst::makeCountedWhile(uv(name("i")), uv(_bound), std::move(_body), loc);
	}
};

EvmSlotLowering::Addr EvmSlotLowering::genericChild(GenericArray const& _g)
{
	Addr child = elemAddr(_g.hv(_g.name("base")), awst::makeUInt64ToBiguint(_g.uv(_g.name("i")), m_loc), _g.elemType);
	child.solType = _g.elemType;
	child.wtype = m_ctx.typeMapper.map(_g.elemType);
	return child;
}

bool EvmSlotLowering::lowerDynArrayGeneric(
	Addr const& _a, ArrayType const* _at, awst::WType const* _arrW, ValueDir& _d)
{
	// Mixed aggregate tree (e.g. T[][2][], string[], or struct-with-
	// array[]): emit the type-directed loop here. The homogeneous
	// dynamic-chain codec remains the compact fast path, while this
	// fallback recursively delegates each child to readAny/writeAny.
	auto const* elemType = _at->baseType();
	bool const dynamic = _at->isDynamicallySized();
	if (!dynamic && _at->length() > std::numeric_limits<unsigned>::max())
	{
		Logger::instance().error("fixed array of " + _at->length().str() + " elements cannot be read or written as one value", m_loc);
		return false;
	}
	unsigned const declared = dynamic ? 0 : static_cast<unsigned>(_at->length());
	unsigned sourceCount = declared;
	// A fixed array of whole-word elements read as one value: its storage words are the value's bytes.
	if (!_d.write && !dynamic)
		if (auto const metrics = dynElemMetrics(elemType, m_ctx.typeMapper.mapSolTypeToARC4(elemType),
				m_ctx.typeMapper.profile().addressWidth()); metrics.wholeWords())
		{
			_d.value = awst::makeReinterpretCast(SlotHandleAccess::readSpan(_a.slot,
				awst::makeIntegerConstant(uint64_t(declared) * metrics.lanesPerElem, m_loc), m_loc), _arrW, m_loc);
			return true;
		}
	if (_d.write && !dynamic)
	{
		if (auto const* fixed = wtypeAs<awst::ARC4StaticArray>(_d.value->wtype))
			sourceCount = static_cast<unsigned>(fixed->arraySize());
		_d.value = awst::makeAsBytes(std::move(_d.value), m_loc);
		// A value of the destination's length whose elements are whole words: its bytes are the storage words.
		if (sourceCount == declared && dynElemMetrics(elemType, m_ctx.typeMapper.mapSolTypeToARC4(elemType),
				m_ctx.typeMapper.profile().addressWidth()).wholeWords())
		{
			_d.out.push_back(SlotHandleAccess::writeSpan(_a.slot, std::move(_d.value), m_loc));
			return true;
		}
	}
	if (typeAs<MappingType>(elemType))
	{
		Logger::instance().error(_d.write
			? "whole assignment of mapping-element arrays "
				"is not defined"
			: "mappings cannot be materialised as array values",
			m_loc);
		return false;
	}
	auto const* elemArc4 = m_ctx.typeMapper.mapSolTypeToARC4(elemType);
	bool const elemDynamic = arc4IsDynamic(elemArc4);
	bool const bitPacked = elemArc4 == awst::WType::arc4BoolType();
	int const elemSize = computeEncodedElementSize(elemArc4).fixedBytes<int>().value_or(0);
	if (!elemArc4 || (!elemDynamic && !bitPacked && elemSize <= 0))
	{
		Logger::instance().error(
			"array element has no representable ARC4 encoding",
			m_loc);
		return false;
	}

	int uid = awst::NameGen::next(_d.write
		? "EvmSlotLowering.genericArrayWrite" : "EvmSlotLowering.genericArrayRead");
	GenericArray const g{elemType, dynamic, dynamic ? 2u : 0u, sourceCount, elemArc4, elemDynamic, bitPacked, elemSize,
		_a.slot->wtype, awst::generatedName(_d.write ? "__evm_gaw_" : "__evm_gar_"), uid, m_loc};
	_d.out.push_back(g.set(g.hv(g.name("slot")), _a.slot));
	return _d.write ? writeGenericArray(g, declared, _d) : readGenericArray(g, _arrW, _d);
}

bool EvmSlotLowering::readGenericArray(GenericArray const& _g, awst::WType const* _arrW, ValueDir& _d)
{
	using Expr = GenericArray::Expr;
	auto& out = _d.out;
	std::string const slotN = _g.name("slot"), dataN = _g.name("base"), nN = _g.name("n"), iN = _g.name("i");
	std::string headsN = _g.name("heads"), tailsN = _g.name("tails"),
		offN = _g.name("off"), innerN = _g.name("inner"), resultN = _g.name("result");
	auto u16 = [&](Expr v) { return awst::makeExtract(awst::makeItob(std::move(v), m_loc), 6, 2, m_loc); };
	out.push_back(_g.set(_g.uv(nN), _g.dynamic
		? IntCoercion::checkedIndexToUint64(out, SlotHandleAccess::readSlot(_g.hv(slotN), m_loc), m_loc)
		: _g.u64c(_g.sourceCount)));
	// Check the materialized head before traversal, including bit-packed
	// bools. Dynamic tails remain bounded by AVM's checked concatenation.
	unsigned const capacity = _g.bitPacked ? (avm::maxAvmBytesSize - _g.headerBytes) * 8
		: (avm::maxAvmBytesSize - _g.headerBytes) / (_g.elemDynamic ? 2 : _g.elemSize);
	out.push_back(awst::makeAssertStatement(awst::makeNumericCompare(_g.uv(nN), awst::NumericComparison::Lte,
			_g.u64c(capacity), m_loc), m_loc, "storage array exceeds AVM value capacity"));
	out.push_back(_g.set(_g.hv(dataN), _g.dynamic ? dynDataBase(_g.hv(slotN), m_ctx.typeMapper.profile(), m_loc) : _g.hv(slotN)));
	out.push_back(_g.set(_g.uv(iN), _g.u64c(0)));
	auto prefix = [&]() -> Expr { return _g.dynamic ? u16(_g.uv(nN)) : Expr(awst::makeBytesConstant({}, m_loc)); };
	if (_g.elemDynamic)
	{
		out.push_back(_g.set(_g.xv(headsN), awst::makeBytesConstant({}, m_loc)));
		out.push_back(_g.set(_g.xv(tailsN), awst::makeBytesConstant({}, m_loc)));
		out.push_back(_g.set(_g.uv(offN), _g.mul(_g.u64c(2), _g.uv(nN))));
	}
	else if (_g.bitPacked)
		out.push_back(_g.set(_g.xv(resultN), awst::makeConcat(prefix(), awst::makeBzero(awst::makeUInt64BinOp(
			_g.add(_g.uv(nN), _g.u64c(7)), awst::UInt64BinaryOperator::FloorDiv, _g.u64c(8), m_loc), m_loc), m_loc)));
	else
		out.push_back(_g.set(_g.xv(resultN), prefix()));

	auto loop = awst::makeBlock(m_loc);
	Addr child = genericChild(_g);
	auto lowered = m_ctx.lowerOperand([&]() { return readAny(child, _g.elemType); });
	awst::appendAll(loop->body, lowered.effects.pre);
	if (!lowered.value)
		return false;
	if (_g.bitPacked)
		loop->body.push_back(_g.set(_g.xv(resultN), awst::makeSetbit(
			_g.xv(resultN), _g.add(_g.u64c(_g.headerBytes * 8), _g.uv(iN)), std::move(lowered.value), m_loc)));
	else
		loop->body.push_back(_g.set(_g.xv(innerN), awst::makeAsBytes(
			valueToArc4(_g.elemType, std::move(lowered.value), _g.elemArc4, m_loc), m_loc)));
	awst::appendAll(loop->body, lowered.effects.post);
	if (_g.elemDynamic)
	{
		loop->body.push_back(_g.set(_g.xv(headsN), awst::makeConcat(_g.xv(headsN), u16(_g.uv(offN)), m_loc)));
		loop->body.push_back(_g.set(_g.xv(tailsN), awst::makeConcat(_g.xv(tailsN), _g.xv(innerN), m_loc)));
		loop->body.push_back(_g.set(_g.uv(offN), _g.add(_g.uv(offN), awst::makeLen(_g.xv(innerN), m_loc))));
	}
	else if (!_g.bitPacked)
		loop->body.push_back(_g.set(_g.xv(resultN), awst::makeConcat(_g.xv(resultN), _g.xv(innerN), m_loc)));
	out.push_back(_g.loop(std::move(loop), nN));
	if (_g.elemDynamic)
		out.push_back(_g.set(_g.xv(resultN), awst::makeConcat(prefix(), awst::makeConcat(_g.xv(headsN), _g.xv(tailsN), m_loc), m_loc)));
	_d.value = awst::makeReinterpretCast(_g.xv(resultN), _arrW, m_loc);
	return true;
}

bool EvmSlotLowering::writeGenericArray(GenericArray const& _g, unsigned _fixedLength, ValueDir& _d)
{
	using Expr = GenericArray::Expr;
	auto& out = _d.out;
	std::string const slotN = _g.name("slot"), dataN = _g.name("base"), nN = _g.name("n"), iN = _g.name("i");
	std::string valN = _g.name("val"), oldN = _g.name("old"), startN = _g.name("start"),
		endN = _g.name("end");
	auto headAbs = [&](Expr idx) {
		return _g.add(_g.u64c(_g.headerBytes), awst::makeBtoi(awst::makeExtract3(_g.xv(valN),
			_g.add(_g.u64c(_g.headerBytes), _g.mul(_g.u64c(2), std::move(idx))), _g.u64c(2), m_loc), m_loc));
	};

	out.push_back(_g.set(_g.xv(valN), std::move(_d.value)));
	out.push_back(_g.set(_g.uv(oldN), _g.dynamic
		? IntCoercion::checkedIndexToUint64(out, SlotHandleAccess::readSlot(_g.hv(slotN), m_loc), m_loc)
		: _g.u64c(_fixedLength)));
	out.push_back(_g.set(_g.uv(nN), _g.dynamic ? awst::makeBtoi(awst::makeExtract(_g.xv(valN), 0, 2, m_loc), m_loc) : _g.u64c(_g.sourceCount)));
	if (_g.dynamic)
		out.push_back(SlotHandleAccess::writeSlot(_g.hv(slotN), awst::makeUInt64ToBiguint(_g.uv(nN), m_loc), m_loc));
	out.push_back(_g.set(_g.hv(dataN), _g.dynamic ? dynDataBase(_g.hv(slotN), m_ctx.typeMapper.profile(), m_loc) : _g.hv(slotN)));
	// The elements go into their words one at a time: the words of the longer of the old and the new extent
	// start from zero, which also clears what the write leaves behind.
	bool const zeroed = elementWritesLeaveBytes(_g.elemType,
		_g.dynamic ? std::nullopt : std::optional<solidity::u256>(_g.sourceCount),
		_g.dynamic ? std::nullopt : std::optional<solidity::u256>(_fixedLength));
	if (zeroed)
	{
		uint64_t const per = SlotHandleAccess::layoutFor(_g.elemType).perSlot;
		Expr longer = _g.dynamic ? Expr(awst::makeConditional(_g.lt(_g.uv(oldN), _g.uv(nN)), _g.uv(nN), _g.uv(oldN),
			awst::WType::uint64Type(), m_loc)) : _g.u64c(_fixedLength);
		zeroWords(_g.hv(dataN), awst::makeUInt64BinOp(_g.add(std::move(longer), _g.u64c(per - 1)),
			awst::UInt64BinaryOperator::FloorDiv, _g.u64c(per), m_loc), out);
	}
	out.push_back(_g.set(_g.uv(iN), _g.u64c(0)));

	auto loop = awst::makeBlock(m_loc);
	Expr childBytes;
	Expr childValue;
	if (_g.bitPacked)
		childValue = awst::makeGetbit(_g.xv(valN), _g.add(_g.u64c(_g.headerBytes * 8), _g.uv(iN)), m_loc);
	else if (_g.elemDynamic)
	{
		loop->body.push_back(_g.set(_g.uv(startN), headAbs(_g.uv(iN))));
		auto hasNext = _g.lt(_g.add(_g.uv(iN), _g.u64c(1)), _g.uv(nN));
		loop->body.push_back(_g.set(_g.uv(endN), awst::makeConditional(std::move(hasNext),
			headAbs(_g.add(_g.uv(iN), _g.u64c(1))), awst::makeLen(_g.xv(valN), m_loc), awst::WType::uint64Type(), m_loc)));
		childBytes = awst::makeExtract3(_g.xv(valN), _g.uv(startN), _g.sub(_g.uv(endN), _g.uv(startN)), m_loc);
	}
	else
	{
		auto start = _g.add(_g.u64c(_g.headerBytes), _g.mul(_g.uv(iN), _g.u64c(static_cast<uint64_t>(_g.elemSize))));
		childBytes = awst::makeExtract3(_g.xv(valN), std::move(start), _g.u64c(static_cast<uint64_t>(_g.elemSize)), m_loc);
	}
	Addr child = genericChild(_g);
	if (!childValue) childValue = awst::makeReinterpretCast(std::move(childBytes), _g.elemArc4, m_loc);
	if (!writeAny(child, _g.elemType, std::move(childValue), loop->body))
		return false;
	out.push_back(_g.loop(std::move(loop), nN));

	// Recursively clear elements made unreachable by a shrink. Mapping
	// content is intentionally excluded above, matching Solidity delete.
	if (zeroed) return true;
	auto clearLoop = awst::makeBlock(m_loc);
	Addr oldChild = genericChild(_g);
	if (!clearAggregate(oldChild, _g.elemType, clearLoop->body, ClearMode::WholeWords))
		return false;
	out.push_back(_g.loop(std::move(clearLoop), oldN));
	return true;
}

bool EvmSlotLowering::lowerFixedArray(
	Addr const& address, ArrayType const* type, ValueDir& direction)
{
	// A write copies its (smaller) source value and clears the tail: only a
	// read materializes the whole array.
	if (auto size = direction.write ? std::nullopt : computeEncodedElementSize(m_ctx.typeMapper.map(type)).fixedBytes();
		size && *size > avm::maxAvmBytesSize)
	{
		Logger::instance().error("fixed-array value exceeds AVM value capacity: its " + std::to_string(*size)
			+ " bytes are read as one value here, and one value holds at most " + std::to_string(avm::maxAvmBytesSize),
			m_loc);
		return false;
	}
	auto length = type->length();
	if (length > 4)
		return lowerDynArrayGeneric(address, type, m_ctx.typeMapper.map(type), direction);
	auto const* elementType = type->baseType();
	auto const* arrayType = direction.write ? direction.value->wtype : m_ctx.typeMapper.map(type);
	auto const* elementWType = awst::arrayElementType(arrayType);
	if (!elementWType) return false;
	auto name = awst::NameGen::local("__evm_fixed_", "EvmSlotLowering.fixed");
	auto base = awst::makeVarExpression(name + "_slot", address.slot->wtype, m_loc);
	direction.out.push_back(awst::makeAssignmentStatement(base, address.slot, m_loc));
	auto input = awst::makeVarExpression(name + "_value", arrayType, m_loc);
	auto output = awst::makeNewArray(arrayType, m_loc);
	unsigned sourceLength = static_cast<unsigned>(length);
	bool zeroed = false;
	if (direction.write)
	{
		direction.out.push_back(awst::makeAssignmentStatement(input, std::move(direction.value), m_loc));
		if (auto const* fixed = wtypeAs<awst::ARC4StaticArray>(arrayType))
			sourceLength = static_cast<unsigned>(fixed->arraySize());
		// The elements go into their words one at a time: the destination's words start from zero, which also
		// clears what the write leaves behind.
		zeroed = elementWritesLeaveBytes(elementType, solidity::u256(sourceLength), length);
		if (zeroed)
			zeroWords(base, awst::makeIntegerConstant(static_cast<uint64_t>(type->storageSize()), m_loc), direction.out);
	}
	auto const* nested = typeAs<ArrayType>(elementType);
	bool const dynamicArray = nested && nested->isDynamicallySized() && !isBytesLike(elementType);
	auto raw = awst::makeAsBytes(input, m_loc);
	auto headAt = [&](unsigned index) {
		return awst::makeBtoi(awst::makeExtract(raw, static_cast<int>(2 * index), 2, m_loc), m_loc);
	};
	for (unsigned i = 0; i < static_cast<unsigned>(length); ++i)
	{
		auto child = elemAddr(base, awst::makeIntegerConstant(i, m_loc, awst::WType::biguintType()), elementType);
		if (!direction.write)
		{
			auto value = readAny(child, elementType);
			if (!value) return false;
			output->values.push_back(valueToArc4(
				elementType, std::move(value), elementWType, m_loc));
			continue;
		}
		// Solc copies only the source extent, then clears the destination tail.
		if (i >= sourceLength)
		{
			if (!zeroed && !clearAggregate(child, elementType, direction.out, ClearMode::WholeWords)) return false;
			continue;
		}
		std::shared_ptr<awst::Expression> value;
		if (dynamicArray)
		{
			// ARC4 indexing does not project dynamic sub-arrays of a fixed array.
			// Head offsets refer to the SOURCE extent, not the destination length.
			auto start = headAt(i);
			auto end = i + 1 < sourceLength ? headAt(i + 1)
				: std::shared_ptr<awst::Expression>(awst::makeLen(raw, m_loc));
			value = awst::makeReinterpretCast(awst::makeExtract3(raw, start,
				awst::makeUInt64BinOp(std::move(end), awst::UInt64BinaryOperator::Sub, start, m_loc), m_loc),
				elementWType, m_loc);
		}
		else value = awst::makeIndexExpression(input, awst::makeIntegerConstant(i, m_loc), elementWType, m_loc);
		if (!writeAny(child, elementType, std::move(value), direction.out)) return false;
	}
	if (!direction.write) direction.value = std::move(output);
	return true;
}

void EvmSlotLowering::checkAddressWindow(Addr const& _a) const
{
	// programPackedAddresses reports every packed algorand address once, at its declaration, and lowering goes on:
	// this guards the leaf and speaks only when nothing was reported.
	if (_a.wtype == awst::WType::accountType() && _a.size == 20
		&& m_ctx.typeMapper.profile().addressWidth() == AddressWidth::Account && !Logger::instance().hasErrors())
		Logger::instance().error("an address packed beside other fields has no 20-byte form under the ARC-4 profile "
			"(an address is a 32-byte account)", m_loc);
}

std::shared_ptr<awst::Expression> EvmSlotLowering::readValue(
	Addr const& _a, std::shared_ptr<awst::Expression> _word)
{
	checkAddressWindow(_a);
	auto word = _word ? std::move(_word) : SlotHandleAccess::readSlot(_a.slot, m_loc);
	if (_a.size == 32 && !_a.byteOffset)
	{
		// Fast path: a biguint carrier IS the raw word (canonical 256-bit TC);
		// only signed sub-256 needs the sign-extension step. Skipping the
		// pad/extract round-trip saves ~15 bytes of TEAL per read site.
		if (_a.wtype == awst::WType::biguintType())
			return IntCoercion::signExtendSignedElement(
				std::move(word), _a.solType, m_loc);
		auto raw = awst::makeWord32(std::move(word), m_loc);
		return SlotWordCodec::packedBytesToNative(std::move(raw), _a.wtype, _a.solType, 32, m_loc);
	}
	auto wordB = awst::makeWord32(std::move(word), m_loc);
	auto raw = awst::makeExtract3(std::move(wordB), windowStart(_a, m_loc),
		awst::makeIntegerConstant(static_cast<uint64_t>(_a.size), m_loc), m_loc);
	return SlotWordCodec::packedBytesToNative(
		std::move(raw), _a.wtype, _a.solType, _a.size, m_loc);
}

bool EvmSlotLowering::writeAny(
	Addr& _a,
	Type const* _t,
	std::shared_ptr<awst::Expression> _value,
	std::vector<std::shared_ptr<awst::Statement>>& _out)
{
	if (!_t || !_value)
		return false;
	_a.solType = _t;
	if (!_a.wtype)
		_a.wtype = m_ctx.typeMapper.map(_t);
	if (_t->isValueType())
	{
		auto nat = coerceToNative(std::move(_value), _a);
		if (!nat)
			return false;
		writeValue(_a, std::move(nat), _out);
		return true;
	}
	if (isBytesLike(_t))
	{
		if (_value->wtype && _value->wtype->kind() != awst::WTypeKind::Bytes
			&& _value->wtype != awst::WType::stringType())
			_value = awst::makeARC4Decode(
				std::move(_value), bytesLikeDecodeTarget(_t), m_loc);
		writeBytesValue(_a, std::move(_value), _out);
		return true;
	}
	auto const* at = typeAs<ArrayType>(_t);
	if (at || typeAs<StructType>(_t))
	{
		ValueDir d{true, std::move(_value), _out};
		return at ? lowerArrayValue(_a, at, d) : lowerStructValue(_a, d);
	}
	Logger::instance().error(
		"declared type cannot be written as a value", m_loc);
	return false;
}

std::shared_ptr<awst::Expression> EvmSlotLowering::readAny(
	Addr const& _a, Type const* _t)
{
	if (!_t)
		return nullptr;
	// A mapping, and what holds one, has no value. Solidity lets no expression use one as a value, so whoever
	// arrives here has to take the slot instead.
	solAssert(!containsMappingType(_t), "a value was requested of a storage type that holds a mapping: "
		+ _t->humanReadableName());
	Addr a = _a;
	a.solType = _t;
	if (!a.wtype)
		a.wtype = m_ctx.typeMapper.map(_t);
	if (_t->isValueType())
		return readValue(a);
	if (isBytesLike(_t))
		return readBytesValue(a);
	auto const* at = typeAs<ArrayType>(_t);
	if (at || typeAs<StructType>(_t))
	{
		ValueDir d{false, nullptr, m_ctx.preEffects()};
		return (at ? lowerArrayValue(a, at, d) : lowerStructValue(a, d)) ? d.value : nullptr;
	}
	Logger::instance().error(
		"declared type cannot be materialised as a value",
		m_loc);
	return nullptr;
}

std::vector<EvmSlotLowering::WordRun> EvmSlotLowering::wordRuns(StructType const* _st, bool _withHeads)
{
	// Per word: its leaves, and whether one whole-word value member owns it.
	std::map<solidity::u256, std::pair<unsigned, bool>> leaves;
	for (auto const& m: _st->structDefinition().members())
	{
		if (!m) continue;
		auto const* type = m->type();
		bool leaf = type->isValueType();
		if (auto const* array = typeAs<ArrayType>(type); array && _withHeads)
			leaf = array->isByteArrayOrString() || array->isDynamicallySized();
		if (!leaf) continue;
		auto const [word, offset] = _st->storageOffsetsOfMember(m->name());
		auto& [members, whole] = leaves[word];
		whole = ++members == 1 && type->isValueType() && offset == 0 && type->storageBytes() == 32;
	}
	std::vector<WordRun> runs;
	for (auto const& [word, leaf]: leaves)
	{
		auto const [members, whole] = leaf;
		// At most one word between leaves, within a page of words.
		if (!runs.empty() && word - runs.back().first <= runs.back().count + 1 && word - runs.back().first < kEvmSlotsPerPage)
		{
			runs.back().count = static_cast<uint64_t>(word - runs.back().first) + 1;
			runs.back().members += members;
			runs.back().whole += whole;
		}
		else runs.push_back({word, 1, members, whole ? 1u : 0u});
	}
	return runs;
}

std::shared_ptr<awst::Expression> EvmSlotLowering::readStateVariable(
	Expression const& _ref, VariableDeclaration const& _decl)
{
	auto const* type = _decl.type();
	bool const mapping = typeAs<MappingType>(type);
	solAssert(mapping || (type && type->isValueType()) || typeAs<StructType>(type) || typeAs<ArrayType>(type),
		"a state variable is a value, a mapping, an array or a struct");
	auto addr = resolve(_ref);
	if (!addr) return nullptr;
	// A mapping has no value: its root slot is the handle.
	return mapping ? addr->slot : readAny(*addr, type);
}

bool EvmSlotLowering::clearAggregate(
	Addr const& _a,
	Type const* _t,
	std::vector<std::shared_ptr<awst::Statement>>& _out,
	ClearMode _mode)
{
	// solc's legacy `delete` masks each packed member out of its word; its IR
	// pipeline, and the array copies' clears in both, store zero words.
	bool const keepPadding = _mode == ClearMode::Delete && !m_ctx.viaIRSequencing();
	bool ok = clearAggregateImpl(_a, _t, _out, keepPadding);
	if (m_clearTypeStack.empty())
		synthesizePendingClearSubs();
	return ok;
}

void EvmSlotLowering::synthesizePendingClearSubs()
{
	auto& arts = m_ctx.typeMapper.artifacts();
	while (!arts.pendingEvmClearSubs.empty())
	{
		auto [target, t, keepPadding] = arts.pendingEvmClearSubs.back();
		arts.pendingEvmClearSubs.pop_back();
		Addr a;
		auto [args, handle] = SlotHandleAccess::handleParams("__", m_loc);
		a.slot = std::move(handle);
		a.solType = t;
		a.wtype = m_ctx.typeMapper.map(t);
		std::vector<std::shared_ptr<awst::Statement>> body;
		// Empty stack: the first entry emits the real body; the nested
		// self-reference hits the guard and becomes the recursive call.
		if (!clearAggregateImpl(a, t, body, keepPadding))
			continue;
		body.push_back(awst::makeReturnStatement(nullptr, m_loc));
		arts.pendingYulSubroutines.push_back(awst::makeSubroutine(
			target, target, std::move(args), awst::WType::voidType(),
			awst::makeBlock(m_loc, std::move(body)), /*pure=*/false, m_loc));
	}
}

bool EvmSlotLowering::clearDynArrayElements(
	Addr const& _a, Type const* _et, std::vector<std::shared_ptr<awst::Statement>>& _out, bool _keepPadding)
{
	auto nm = [&](char const* tag) {
		return awst::generatedName("__evmclr_") + tag + awst::NameGen::name("_", "EvmSlotLowering.clrLoop");
	};
	std::string ivar = nm("i"), lvar = nm("n"), dvar = nm("d");
	auto bv = [&](std::string const& n) {
		return awst::makeVarExpression(n, awst::WType::biguintType(), m_loc);
	};
	auto hv = [&](std::string const& n) { return awst::makeVarExpression(n, _a.slot->wtype, m_loc); };
	// length and data base must be read BEFORE anything is
	// zeroed — the loop needs both.
	_out.push_back(awst::makeAssignmentStatement(
		bv(lvar), SlotHandleAccess::readSlot(_a.slot, m_loc), m_loc));
	_out.push_back(awst::makeAssignmentStatement(
		hv(dvar), dynDataBase(_a.slot, m_ctx.typeMapper.profile(), m_loc), m_loc));
	_out.push_back(awst::makeAssignmentStatement(
		bv(ivar), awst::makeZero(m_loc, awst::WType::biguintType()), m_loc));
	auto ea = elemAddr(hv(dvar), bv(ivar), _et);
	std::vector<std::shared_ptr<awst::Statement>> body;
	if (!clearAggregateImpl(ea, _et, body, _keepPadding))
		return false;
	body.push_back(awst::makeAssignmentStatement(bv(ivar),
		awst::makeBigUIntBinOp(bv(ivar),
			awst::BigUIntBinaryOperator::Add,
			awst::makeIntegerConstant("1", m_loc,
				awst::WType::biguintType()), m_loc), m_loc));
	_out.push_back(awst::makeWhileLoop(
		awst::makeNumericCompare(bv(ivar),
			awst::NumericComparison::Lt, bv(lvar), m_loc),
		awst::makeBlock(m_loc, std::move(body)), m_loc));
	return true;
}

bool EvmSlotLowering::planStructClear(
	StructType const* _st, solidity::u256 const& _base, bool _keepPadding, StructClearPlan& _plan)
{
	// Per packed word: the bytes its value members own, their number, and
	// whether one is an account (alone in its word it fills it, makeLeafAddr).
	struct Packed
	{
		unsigned used = 0;
		unsigned members = 0;
		bool account = false;
	};
	std::map<solidity::u256, Packed> packed;
	for (auto const& m: _st->members(nullptr))
	{
		auto const* mt = m.type;
		auto const off = _st->storageOffsetsOfMember(m.name);
		solidity::u256 const at = _base + off.first;
		if (typeAs<MappingType>(mt))
		{
			_plan.intervals[at] = {1, WordClear::Keep};
			continue;
		}
		if (mt->isValueType())
		{
			auto& word = packed[at];
			word.used = std::max<unsigned>(word.used, off.second + mt->storageBytes());
			++word.members;
			word.account = word.account || m_ctx.typeMapper.tryMapStorageRepresentation(mt) == awst::WType::accountType();
			continue;
		}
		if (auto const* nested = typeAs<StructType>(mt))
		{
			if (!planStructClear(nested, at, _keepPadding, _plan))
				return false;
			continue;
		}
		auto const* arr = typeAs<ArrayType>(mt);
		if (!arr)
			return false;
		if (isBytesLike(mt) || arr->isDynamicallySized())
		{
			// The region is found through the length word; a run zeroes the word.
			_plan.intervals[at] = {1, WordClear::Zero};
			_plan.delegated.push_back({at, mt, /*spanFollows=*/true});
			continue;
		}
		auto const words = arr->storageSize();
		if (words == 0)
			continue;
		auto const* et = arr->baseType();
		if (typeAs<MappingType>(et))
			_plan.intervals[at] = {words, WordClear::Keep};
		else if (et->isValueType())
			_plan.intervals[at] = {words, WordClear::Zero}; // solc clears whole slots in both pipelines
		else
		{
			_plan.intervals[at] = {words, WordClear::Owned};
			_plan.delegated.push_back({at, mt, /*spanFollows=*/false});
		}
	}
	// An account alone in its word fills it under the ARC-4 profile; under the EVM profile it is solc's 20-byte field,
	// whose word keeps the bytes above it (legacy delete).
	bool const accountFillsWord = m_ctx.typeMapper.profile().addressWidth() == AddressWidth::Account;
	for (auto const& [at, word]: packed)
	{
		bool const whole = word.used >= 32 || (accountFillsWord && word.account && word.members == 1);
		_plan.intervals[at] = whole || !_keepPadding ? WordInterval{1, WordClear::Zero}
													   : WordInterval{1, WordClear::Partial, word.used};
	}
	return true;
}

bool EvmSlotLowering::clearsToZeroWords(StructType const* _st, bool _keepPadding)
{
	StructClearPlan plan;
	if (!planStructClear(_st, 0, _keepPadding, plan) || !plan.delegated.empty())
		return false;
	solidity::u256 zeroed = 0;
	for (auto const& [first, interval]: plan.intervals)
	{
		if (interval.clear != WordClear::Zero)
			return false;
		zeroed += interval.count;
	}
	return zeroed == _st->storageSize();
}

std::function<std::shared_ptr<awst::Expression>()> EvmSlotLowering::pinClearBase(
	Addr const& _a, char const* _prefix, char const* _key, std::vector<std::shared_ptr<awst::Statement>>& _out)
{
	auto const base = awst::Local::fresh(_prefix, _key, _a.slot->wtype);
	_out.push_back(awst::makeAssignmentStatement(base.at(m_loc), _a.slot, m_loc));
	return [this, base] { return base.at(m_loc); };
}

bool EvmSlotLowering::zeroSpan(
	std::function<std::shared_ptr<awst::Expression>()> const& _base, solidity::u256 const& _span,
	std::vector<std::shared_ptr<awst::Statement>>& _out)
{
	// A span that fits one value clears a page at a time; a longer one goes by page runs (__puyasol_s2s_clear).
	if (_span > 1 && _span <= 128)
	{
		_out.push_back(SlotHandleAccess::writeSpan(_base(), awst::makeBzero(static_cast<int>(_span) * 32, m_loc), m_loc));
		return true;
	}
	if (_span > 128 && _span <= std::numeric_limits<uint64_t>::max())
	{
		zeroWords(_base(), awst::makeIntegerConstant(static_cast<uint64_t>(_span), m_loc), _out);
		return true;
	}
	return SlotHandleAccess::forEachIndex(_span, _out, m_loc, [&](auto index, auto& body) {
		body.push_back(SlotHandleAccess::writeSlot(SlotHandleAccess::advance(_base(), std::move(index), m_loc),
			awst::makeZero(m_loc, awst::WType::biguintType()), m_loc));
		return true;
	});
}

bool EvmSlotLowering::clearDynamicArray(Addr const& _a, ArrayType const* _at,
	std::vector<std::shared_ptr<awst::Statement>>& _out, bool _keepPadding, bool _spanFollows)
{
	// length 0 + old-tail clear == EVM delete semantics. Aggregate
	// elements' own keccak
	// regions (e.g. string[] entries) are NOT reachable this way.
	auto const* arrWc = m_ctx.typeMapper.map(_at);
	auto const* dac = wtypeAs<awst::ARC4DynamicArray>(arrWc);
	auto metc = dac ? dynElemMetrics(_at->baseType(), dac->elementType(), m_ctx.typeMapper.profile().addressWidth())
					: DynElemMetrics{};
	// Elements whose words are all zeroed and that own nothing else: one run of zero words. Value
	// elements that share words (solc clears whole slots), and a struct whose plan zeroes every word.
	auto const zeroRun = [&](std::function<std::shared_ptr<awst::Expression>(std::shared_ptr<awst::Expression>)> const& _words) {
		auto const count = awst::Local::fresh("__evmclw_", "EvmSlotLowering.clrW", awst::WType::uint64Type());
		_out.push_back(awst::makeAssignmentStatement(count.at(m_loc),
			IntCoercion::checkedIndexToUint64(_out, SlotHandleAccess::readSlot(_a.slot, m_loc), m_loc), m_loc));
		zeroWords(dynDataBase(_a.slot, m_ctx.typeMapper.profile(), m_loc), _words(count.at(m_loc)), _out);
		if (!_spanFollows)
			_out.push_back(SlotHandleAccess::writeSlot(_a.slot, awst::makeZero(m_loc, awst::WType::biguintType()), m_loc));
		return true;
	};
	auto const u64 = [&](uint64_t _v) { return awst::makeIntegerConstant(_v, m_loc); };
	auto const times = [&](std::shared_ptr<awst::Expression> _n, uint64_t _by) {
		return _by == 1 ? _n : awst::makeUInt64BinOp(std::move(_n), awst::UInt64BinaryOperator::Mult, u64(_by), m_loc);
	};
	if (metc.ok && !metc.wholeWords())
		return zeroRun([&](auto _n) {
			return awst::makeUInt64BinOp(awst::makeUInt64BinOp(times(std::move(_n), metc.lanesPerElem),
				awst::UInt64BinaryOperator::Add, u64(metc.perSlot - 1), m_loc), awst::UInt64BinaryOperator::FloorDiv,
				u64(metc.perSlot), m_loc);
		});
	if (auto const* est = typeAs<StructType>(_at->baseType());
		est && !metc.ok && clearsToZeroWords(est, _keepPadding) && est->storageSize() <= 4096)
		return zeroRun([&](auto _n) { return times(std::move(_n), static_cast<uint64_t>(est->storageSize())); });
	if (!metc.ok)
	{
		// AGGREGATE elements. EVM's delete clears each element's own
		// region recursively — dynamic_multi_array_cleanup re-grows
		// the array afterwards and requires zeros, so leaving stale
		// data behind a zeroed length word is observably wrong.
		auto const* et = _at->baseType();
		// A mapping element owns NOTHING at its own slot (content is
		// at keccak(key ++ elemSlot), which EVM cannot clear either),
		// so length-only IS the matching semantics.
		if (!typeAs<solidity::frontend::MappingType>(et) && !clearDynArrayElements(_a, et, _out, _keepPadding))
			return false;
		if (!_spanFollows)
			_out.push_back(SlotHandleAccess::writeSlot(_a.slot,
				awst::makeZero(m_loc, awst::WType::biguintType()), m_loc));
		return true;
	}
	ValueDir d{true, awst::makeBytesConstant({0, 0}, m_loc), _out};
	return lowerArrayValue(_a, _at, d);
}

bool EvmSlotLowering::clearFixedArray(Addr const& _a, ArrayType const* _at,
	std::vector<std::shared_ptr<awst::Statement>>& _out, bool _keepPadding)
{
	auto lenU = _at->length();
	auto const* elemType = _at->baseType();
	auto const baseVar = pinClearBase(_a, "__evmcl_", "EvmSlotLowering.clr", _out);
	// the array owns its whole slot span
	if (elemType->isValueType()) return zeroSpan(baseVar, _at->storageSize(), _out);
	// A struct every word of which is zeroed and that owns nothing else: the array's words are one span.
	if (auto const* est = typeAs<StructType>(elemType);
		est && clearsToZeroWords(est, _keepPadding) && _at->storageSize() <= 128)
		return zeroSpan(baseVar, _at->storageSize(), _out);
	return SlotHandleAccess::forEachIndex(lenU, _out, m_loc, [&](auto index, auto& body) {
		return clearAggregateImpl(elemAddr(baseVar(), std::move(index), elemType), elemType, body, _keepPadding);
	});
}

bool EvmSlotLowering::clearStruct(Addr const& _a, StructType const* _st,
	std::vector<std::shared_ptr<awst::Statement>>& _out, bool _keepPadding)
{
	// A struct on the active emission path again = recursive type
	// (S{S[] x}); inlining would never terminate. Route through a
	// per-type runtime subroutine — the data is finite, so runtime
	// recursion bottoms out where EVM's clear functions do. The legacy
	// `delete` form has a body of its own.
	std::string typeId = _st->richIdentifier() + (_keepPadding ? "|keep" : "");
	if (std::find(m_clearTypeStack.begin(), m_clearTypeStack.end(), typeId)
		!= m_clearTypeStack.end())
	{
		auto& arts = m_ctx.typeMapper.artifacts();
		auto [it, fresh] = arts.evmClearSubs.try_emplace(typeId,
			"__puyasol___evm_clear_"
				+ std::to_string(arts.evmClearSubs.size()));
		if (fresh)
			arts.pendingEvmClearSubs.push_back({it->second, _st, _keepPadding});
		auto call = awst::makeSubroutineCall(awst::SubroutineID{it->second}, awst::WType::voidType(), m_loc,
			SlotHandleAccess::slotArgs(_a.slot, m_loc));
		_out.push_back(awst::makeExpressionStatement(std::move(call), m_loc));
		return true;
	}
	m_clearTypeStack.push_back(typeId);
	struct StackPop
	{
		std::vector<std::string>& s;
		~StackPop() { s.pop_back(); }
	} popper{m_clearTypeStack};
	// The words solc clears, flattened through nested structs: a mapping
	// member's root word stays (EVM delete skips mapping content and its
	// root; the keccak regions are untouched), a packed word keeps the
	// bytes no member owns under legacy `delete`, every other word joins a
	// run of zeroed words.
	StructClearPlan plan;
	if (!planStructClear(_st, 0, _keepPadding, plan))
	{
		Logger::instance().error("delete on this aggregate shape not yet supported", m_loc);
		return false;
	}
	// Distinct prefix from the fixed-array branch: NameGen counters are
	// PER-KEY, so sharing "__evmcl_" would make both emit __evmcl_0 in one
	// function — the member clear would clobber the struct's pinned base.
	auto const baseVar = pinClearBase(_a, "__evmcls_", "EvmSlotLowering.clrS", _out);
	auto const wordAt = [&](solidity::u256 const& _offset) -> std::shared_ptr<awst::Expression> {
		if (_offset == 0)
			return baseVar();
		return SlotHandleAccess::advance(baseVar(), awst::makeBiguintConstant(_offset.str(), m_loc), m_loc);
	};
	// ORDER MATTERS: the members with clears of their own go FIRST. A
	// dynamic member's region is found through its length word, which the
	// runs below zero — zeroing first would strand the data and a later
	// re-grow would read it back.
	for (auto const& d: plan.delegated)
		if (!clearAggregateImpl(makeLeafAddr(wordAt(d.offset), nullptr, 32, /*alone*/ true, d.type), d.type, _out,
				_keepPadding, d.spanFollows))
			return false;
	// Consecutive zero words form one run; a partial word is read, the
	// prefix no member owns kept, and the members' bytes replaced by zeros.
	std::optional<std::pair<solidity::u256, solidity::u256>> run;
	auto const flush = [&] {
		if (!run)
			return true;
		solidity::u256 const first = run->first, count = run->second;
		run.reset();
		return zeroSpan([&] { return wordAt(first); }, count, _out);
	};
	for (auto const& [first, interval]: plan.intervals)
	{
		if (interval.clear == WordClear::Zero)
		{
			if (run && run->first + run->second == first)
				run->second += interval.count;
			else
			{
				if (!flush())
					return false;
				run = {first, interval.count};
			}
			continue;
		}
		if (!flush())
			return false;
		if (interval.clear != WordClear::Partial)
			continue;
		auto word = awst::makeWord32(SlotHandleAccess::readSlot(wordAt(first), m_loc), m_loc);
		auto kept = awst::makeExtract3(std::move(word), awst::makeIntegerConstant(uint64_t{0}, m_loc),
			awst::makeIntegerConstant(static_cast<uint64_t>(32 - interval.used), m_loc), m_loc);
		_out.push_back(SlotHandleAccess::writeSlot(wordAt(first),
			awst::makeAsBiguint(
				awst::makeConcat(std::move(kept), awst::makeBzero(static_cast<int>(interval.used), m_loc), m_loc), m_loc),
			m_loc));
	}
	return flush();
}

bool EvmSlotLowering::clearAggregateImpl(
	Addr const& _a,
	Type const* _t,
	std::vector<std::shared_ptr<awst::Statement>>& _out,
	bool _keepPadding,
	bool _spanFollows)
{
	if (!_t)
		return false;
	if (_t->isValueType())
	{
		auto address = _a;
		return writeAny(address, _t,
			TypeCoercion::makeDefaultValue(m_ctx.typeMapper.map(_t), m_loc), _out);
	}
	if (typeAs<MappingType>(_t)) return true;
	if (isBytesLike(_t))
	{
		writeBytesValue(_a, awst::makeBytesConstant({}, m_loc), _out);
		return true;
	}
	if (auto const* at = typeAs<ArrayType>(_t))
		return at->isDynamicallySized() ? clearDynamicArray(_a, at, _out, _keepPadding, _spanFollows)
			: clearFixedArray(_a, at, _out, _keepPadding);
	if (auto const* st = typeAs<StructType>(_t)) return clearStruct(_a, st, _out, _keepPadding);
	Logger::instance().error(
		"delete on this aggregate shape not yet "
		"supported", m_loc);
	return false;
}

void EvmSlotLowering::writeValue(
	Addr const& _a,
	std::shared_ptr<awst::Expression> _value,
	std::vector<std::shared_ptr<awst::Statement>>& _out)
{
	// The value's carrier can lag the slot's declared wtype (storing
	// `new helper()` leaves an APPLICATION where the contract-typed state
	// var maps to account, which puya rejects in asBytes). The canonical
	// conversions already live in
	// coerceForAssignment; route through them once, up front.
	if (_value && _a.wtype && _value->wtype != _a.wtype
		&& _value->wtype != awst::WType::biguintType())
		_value = TypeCoercion::coerceForAssignment(std::move(_value), _a.wtype, m_loc);
	if (_a.size == 32 && !_a.byteOffset)
	{
		// Fast path: a biguint value is already the canonical word.
		if (_value && _value->wtype == awst::WType::biguintType())
		{
			_out.push_back(SlotHandleAccess::writeSlot(_a.slot, std::move(_value), m_loc));
			return;
		}
		auto packed = SlotWordCodec::nativeToPackedBytes(
			std::move(_value), _a.wtype, 32, m_loc);
		_out.push_back(SlotHandleAccess::writeSlot(
			_a.slot, awst::makeAsBiguint(std::move(packed), m_loc), m_loc));
		return;
	}
	checkAddressWindow(_a);
	// Both uses stay inside the final write statement, EvalOnce's sharing scope.
	auto slotOnce = awst::makeEvalOnce(_a.slot, m_loc);
	auto packed = SlotWordCodec::nativeToPackedBytes(
		std::move(_value), _a.wtype, _a.size, m_loc);
	auto wordB = awst::makeWord32(SlotHandleAccess::readSlot(slotOnce, m_loc), m_loc);
	auto newWord = awst::makeReplace3(
		std::move(wordB), windowStart(_a, m_loc), std::move(packed), m_loc);
	_out.push_back(SlotHandleAccess::writeSlot(
		slotOnce, awst::makeAsBiguint(std::move(newWord), m_loc), m_loc));
}

} // namespace puyasol::builder
