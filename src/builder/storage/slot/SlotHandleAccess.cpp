/// @file SlotHandleAccess.cpp
/// See SlotHandleAccess.h.

#include "builder/storage/slot/SlotHandleAccess.h"
#include "builder/storage/slot/runtime/StorageRoutines.h"
#include "builder/avm/ReentryOverlay.h"
#include "builder/types/TypeMapper.h"
#include "builder/solc/SourceAnalysis.h"
#include "builder/storage/StorageLayout.h"
#include "builder/types/ScratchLayout.h"
#include "awst/NameGen.h"

#include <libsolutil/Keccak256.h>
#include <libsolutil/picosha2.h>

#include <libsolidity/ast/AST.h>

#include <algorithm>
#include <optional>
#include <functional>

namespace puyasol::builder
{

void SlotHandleAccess::returnBoundedBoxRead(std::vector<std::shared_ptr<awst::Statement>>& out, TypeMapper& types,
	std::function<std::shared_ptr<awst::Expression>()> const& key,
	std::function<std::shared_ptr<awst::Expression>()> const& at,
	std::function<std::shared_ptr<awst::Expression>()> const& size,
	std::string const& have, awst::SourceLocation const& loc)
{
	// --reentrant-calls: a frame reads through its overlay.
	auto op = [&](std::string const& name, awst::WType const* type, std::vector<std::shared_ptr<awst::Expression>> args) {
		return profileBoxOp(types, name, type, std::move(args), loc);
	};
	auto haveVar = [&] { return awst::makeVarExpression(have, awst::WType::uint64Type(), loc); };
	auto set = [&](std::shared_ptr<awst::Expression> value) {
		return awst::makeAssignmentStatement(haveVar(), std::move(value), loc);
	};
	out.push_back(set(awst::makeTupleItem(op("box_len", awst::withFlag(awst::WType::uint64Type()), {key()}), 0,
		awst::WType::uint64Type(), loc)));
	auto none = awst::makeBlock(loc, {awst::makeReturnStatement(awst::makeBzero(size(), loc), loc)});
	out.push_back(awst::makeIfElse(awst::makeNumericCompare(haveVar(), awst::NumericComparison::Lte, at(), loc), std::move(none), nullptr, loc));
	out.push_back(set(awst::makeUInt64BinOp(haveVar(), awst::UInt64BinaryOperator::Sub, at(), loc)));
	auto clamp = awst::makeBlock(loc, {set(size())});
	out.push_back(awst::makeIfElse(awst::makeNumericCompare(haveVar(), awst::NumericComparison::Gt, size(), loc), std::move(clamp), nullptr, loc));
	out.push_back(awst::makeReturnStatement(awst::makeConcat(
		op("box_extract", awst::WType::bytesType(), {key(), at(), haveVar()}),
		awst::makeBzero(awst::makeUInt64BinOp(size(), awst::UInt64BinaryOperator::Sub, haveVar(), loc), loc), loc), loc));
}

std::shared_ptr<awst::IntrinsicCall> SlotHandleAccess::boxOp(
	std::string const& op, awst::WType const* type,
	std::vector<std::shared_ptr<awst::Expression>> args, bool appBoxes, awst::SourceLocation const& loc)
{
	auto call = awst::makeIntrinsicCall(appBoxes ? "app_" + op : op, type, loc);
	if (appBoxes)
		call->stackArgs.push_back(awst::makeIntrinsicCall(
			"load", awst::WType::uint64Type(), loc, {ScratchLayout::contextAppSlot}));
	for (auto& arg: args) call->stackArgs.push_back(std::move(arg));
	return call;
}

std::shared_ptr<awst::Expression> SlotHandleAccess::profileBoxOp(TypeMapper& types, std::string const& op,
	awst::WType const* type, std::vector<std::shared_ptr<awst::Expression>> args, awst::SourceLocation const& loc)
{
	// A copy of a --reentrant-calls program may run as a re-entry frame.
	if (types.profile().reentrantCalls && types.program().runsAsCopy())
		return ReentryOverlay::boxOp(types, op, type, std::move(args), loc);
	return boxOp(op, type, std::move(args), types.program().runsAsCopy(), loc);
}

std::vector<awst::CallArg> SlotHandleAccess::slotArgs(std::shared_ptr<awst::Expression> _h,
	awst::SourceLocation const&, bool _named)
{
	return {{_named ? std::optional<std::string>("__slot") : std::nullopt, std::move(_h)}};
}

std::pair<std::vector<awst::SubroutineArgument>, std::shared_ptr<awst::Expression>> SlotHandleAccess::handleParams(
	std::string const& _prefix, awst::SourceLocation const& _loc)
{
	return {{{_prefix + "slot", awst::WType::biguintType(), _loc}},
		awst::makeVarExpression(_prefix + "slot", awst::WType::biguintType(), _loc)};
}

std::vector<uint8_t> SlotHandleAccess::pageName(solidity::bigint const& _slot)
{
	solidity::bigint const page = (_slot % (solidity::bigint(1) << 256)) & ~solidity::bigint(kEvmSlotsPerPage - 1);
	return solidity::toBigEndian(solidity::u256(page));
}

std::shared_ptr<awst::Expression> SlotHandleAccess::advance(std::shared_ptr<awst::Expression> _h,
	std::shared_ptr<awst::Expression> _words, awst::SourceLocation const& _loc)
{
	auto const* k = dynamic_cast<awst::IntegerConstant const*>(_words.get());
	if (k && k->value == "0") return _h;
	if (_words->wtype == awst::WType::uint64Type() && !k)
		_words = awst::makeUInt64ToBiguint(std::move(_words), _loc);
	else if (k && _words->wtype != awst::WType::biguintType())
		_words = awst::makeIntegerConstant(k->value, _loc, awst::WType::biguintType());
	return awst::makeBigUIntBinOp(std::move(_h), awst::BigUIntBinaryOperator::Add, std::move(_words), _loc);
}

bool SlotHandleAccess::isHashedBase(awst::Expression const& _e)
{
	awst::Expression const* e = &_e;
	while (auto const* cast = dynamic_cast<awst::ReinterpretCast const*>(e)) e = cast->expr.get();
	if (auto const* c = dynamic_cast<awst::BytesConstant const*>(e))
		return std::any_of(c->value.begin(), c->value.end(), [](uint8_t _b) { return _b != 0; });
	auto const* call = dynamic_cast<awst::IntrinsicCall const*>(e);
	return call && (call->opCode == "keccak256" || call->opCode == "sha256" || call->opCode == "sha512_256"
		|| call->opCode == "sha3_256");
}

std::shared_ptr<awst::Expression> SlotHandleAccess::boundsCheckIndex(
	std::vector<std::shared_ptr<awst::Statement>>& _preStmts,
	std::shared_ptr<awst::Expression> _idx,
	solidity::frontend::ArrayType const* _arrType,
	awst::SourceLocation const& _loc)
{
	if (!_idx || !_arrType || _arrType->isDynamicallySized())
		return _idx;
	auto const length = _arrType->length();
	bool const narrowLength = length < (solidity::u256(1) << 64);
	// Every uint64 index is below a length of 2^64 or more.
	if (_idx->wtype == awst::WType::uint64Type() && !narrowLength) return _idx;
	// The assert is a pre-statement of its own and the index is used by a later expression: a temp (not a
	// SingleEvaluation) carries it across the statements; a local or a constant is created again.
	_idx = awst::makePinnedUnlessTrivial(_preStmts, "__shb_idx_", "SlotHandleAccess.boundsIdx", std::move(_idx), _loc);
	auto idxRef = [&]() -> std::shared_ptr<awst::Expression> {
		if (auto const* ve = dynamic_cast<awst::VarExpression const*>(_idx.get()))
			return awst::makeVarExpression(ve->name, ve->wtype, _loc);
		auto const* ic = dynamic_cast<awst::IntegerConstant const*>(_idx.get());
		solAssert(ic, "an array index that is a constant is an integer constant");
		return awst::makeIntegerConstant(ic->value, _loc, ic->wtype);
	};
	auto bound = awst::makeIntegerConstant(
		_arrType->length().str(), _loc, _idx->wtype);
	auto cmp = awst::makeNumericCompare(
		idxRef(), awst::NumericComparison::Lt, std::move(bound), _loc);
	_preStmts.push_back(awst::makeAssertStatement(std::move(cmp), _loc, "array index out of bounds"));
	return _idx;
}

SlotHandleAccess::ElemLayout SlotHandleAccess::layoutFor(
	solidity::frontend::Type const* _elemType)
{
	if (!_elemType) return {};
	auto slots = _elemType->storageSize();
	unsigned bytes = _elemType->storageBytes();
	if (slots > 1 || bytes == 32) return {slots, 1, 32};
	return {1, 32 / bytes, bytes};
}

std::shared_ptr<awst::Expression> SlotHandleAccess::readSlot(
	std::shared_ptr<awst::Expression> _slot, awst::SourceLocation const& _loc)
{
	auto call = awst::makeSubroutineCall(awst::SubroutineID{storageRoutineId(StorageRoutine::StorageRead)},
		awst::WType::biguintType(), _loc, slotArgs(std::move(_slot), _loc));
	call->resultWidth = 32; // a full word, zero when absent
	return call;
}

std::shared_ptr<awst::Statement> SlotHandleAccess::writeSlot(
	std::shared_ptr<awst::Expression> _slot,
	std::shared_ptr<awst::Expression> _valueBiguint,
	awst::SourceLocation const& _loc)
{
	auto args = slotArgs(std::move(_slot), _loc);
	awst::pushCallArg(args, "__value", std::move(_valueBiguint));
	auto call = awst::makeSubroutineCall(awst::SubroutineID{storageRoutineId(StorageRoutine::StorageWrite)},
		awst::WType::voidType(), _loc, std::move(args));
	return awst::makeExpressionStatement(std::move(call), _loc);
}

std::shared_ptr<awst::Expression> SlotHandleAccess::readSpan(
	std::shared_ptr<awst::Expression> _slot, std::shared_ptr<awst::Expression> _count,
	awst::SourceLocation const& _loc)
{
	auto args = slotArgs(std::move(_slot), _loc);
	awst::pushCallArg(args, "__n", std::move(_count));
	return awst::makeSubroutineCall(awst::SubroutineID{storageRoutineId(StorageRoutine::StorageReadSpan)},
		awst::WType::bytesType(), _loc, std::move(args));
}

std::shared_ptr<awst::Statement> SlotHandleAccess::writeSpan(
	std::shared_ptr<awst::Expression> _slot, std::shared_ptr<awst::Expression> _words,
	awst::SourceLocation const& _loc)
{
	auto args = slotArgs(std::move(_slot), _loc);
	awst::pushCallArg(args, "__buf", std::move(_words));
	auto call = awst::makeSubroutineCall(awst::SubroutineID{storageRoutineId(StorageRoutine::StorageWriteSpan)},
		awst::WType::voidType(), _loc, std::move(args));
	return awst::makeExpressionStatement(std::move(call), _loc);
}

std::shared_ptr<awst::Expression> SlotHandleAccess::slotHash(
	std::shared_ptr<awst::Expression> preimage, TargetProfile const& profile, awst::SourceLocation const& loc)
{
	if (profile.storageHashSha256)
		return awst::makeIntrinsicCall("sha256", awst::WType::bytesType(), loc, {std::move(preimage)});
	return awst::makeKeccak256(std::move(preimage), loc);
}

std::vector<uint8_t> SlotHandleAccess::foldSlotHash(std::vector<uint8_t> const& preimage, TargetProfile const& profile)
{
	if (!profile.storageHashSha256)
		return solidity::util::keccak256(preimage).asBytes();
	std::vector<uint8_t> digest(picosha2::k_digest_size);
	picosha2::hash256(preimage.begin(), preimage.end(), digest.begin(), digest.end());
	return digest;
}

bool SlotHandleAccess::forEachIndex(solidity::u256 const& _count,
	std::vector<std::shared_ptr<awst::Statement>>& _out,
	awst::SourceLocation const& _loc,
	std::function<bool(std::shared_ptr<awst::Expression>,
		std::vector<std::shared_ptr<awst::Statement>>&)> const& _emit)
{
	auto constant = [&](uint64_t _v) -> std::shared_ptr<awst::Expression> {
		return awst::makeBiguintConstant(std::to_string(_v), _loc);
	};
	if (_count <= 4)
	{
		for (unsigned i = 0; i < static_cast<unsigned>(_count); ++i)
			if (!_emit(constant(i), _out)) return false;
		return true;
	}
	auto index = awst::Local::fresh("__slot_index_", "SlotHandleAccess.index", awst::WType::biguintType()).at(_loc);
	auto body = awst::makeBlock(_loc);
	if (!_emit(index, body->body)) return false;
	body->body.push_back(awst::makeAssignmentStatement(index,
		awst::makeBigUIntBinOp(index, awst::BigUIntBinaryOperator::Add, constant(1), _loc), _loc));
	auto operation = awst::makeBlock(_loc, {awst::makeAssignmentStatement(index, constant(0), _loc)});
	operation->body.push_back(awst::makeWhileLoop(awst::makeNumericCompare(index, awst::NumericComparison::Lt,
		awst::makeBiguintConstant(_count.str(), _loc), _loc), std::move(body), _loc));
	// Tuple assignment reverses component post-effects. Keep initialization
	// and traversal together so that reversal cannot move the loop before it.
	_out.push_back(std::move(operation));
	return true;
}

} // namespace puyasol::builder
