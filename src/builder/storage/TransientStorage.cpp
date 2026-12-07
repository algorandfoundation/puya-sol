#include "builder/storage/TransientStorage.h"
#include "builder/storage/slot/SlotWordCodec.h"
#include "builder/avm/BuildArtifacts.h"
#include "builder/storage/slot/SlotHandleAccess.h"
#include "builder/avm/ExecutionContext.h"
#include "builder/solc/SourceAnalysis.h"
#include "builder/types/ScratchLayout.h"
#include "builder/types/EncodedSize.h"
#include "awst/StatementWalk.h"

#include <algorithm>
#include "awst/Visit.h"

#include <libsolidity/ast/AST.h>
#include <libsolidity/ast/TypeProvider.h>
#include <libsolidity/ast/Types.h>

namespace puyasol::builder
{

using namespace solidity::frontend;

void TransientStorage::collectVars(ContractDefinition const& _contract, TypeMapper& _typeMapper)
{
	m_types = &_typeMapper;
	m_vars.clear();
	m_varById.clear();

	auto const declared = TypeProvider::contract(_contract)->linearizedStateVariables(DataLocation::Transient);
	for (auto const& [var, slot, offset]: declared)
	{
		auto const* type = var->type();
		unsigned size = type->storageBytes();
		if (!type->isValueType() || !size || size > SLOT_SIZE || offset > SLOT_SIZE - size)
			throw SizeError("unsupported transient scalar layout for '" + var->name() + "'");
		auto const* native = _typeMapper.map(type);
		TransientVar info{slot, offset, size, native, type};
		// An algorand address is the whole 32-byte word (a packed one is rejected by
		// CompilationSession's programPackedAddresses).
		if (native == awst::WType::accountType() && _typeMapper.profile().addressWidth() == AddressWidth::Account)
		{
			info.byteOffset = 0;
			info.byteSize = SLOT_SIZE;
		}
		m_varById.emplace(var->id(), m_vars.size());
		m_vars.push_back(info);
	}
}

bool TransientStorage::isTransient(VariableDeclaration const& _var) const
{
	return m_varById.count(_var.id()) > 0;
}

TransientStorage::TransientVar const* TransientStorage::getVarInfoById(int64_t _declId) const
{
	auto it = m_varById.find(_declId);
	return it != m_varById.end() ? &m_vars[it->second] : nullptr;
}

std::shared_ptr<awst::Expression> TransientStorage::wordKey(std::shared_ptr<awst::Expression> _slot,
	awst::SourceLocation const& _loc)
{
	return awst::makeConcat(awst::makeUtf8BytesConstant("t", _loc), awst::makeWord32(std::move(_slot), _loc), _loc);
}

namespace
{
using Expr = std::shared_ptr<awst::Expression>;

constexpr char const* writeName = "__puyasol_t_write";
constexpr char const* clearName = "__puyasol_t_clear";

struct Boxes
{
	TypeMapper& types;
	awst::SourceLocation const& loc;

	/// Copies append to their caller's index; re-entry frames through their overlay.
	Expr op(std::string const& _op, awst::WType const* _type, std::vector<Expr> _args) const
	{
		return SlotHandleAccess::profileBoxOp(types, _op, _type, std::move(_args), loc);
	}
	Expr index() const { return awst::makeUtf8BytesConstant(ExecutionContext::transientIndexKey, loc); }
	int dirtySlot() const { return ScratchLayout::transientFlagSlot; }
	std::shared_ptr<awst::Statement> markDirty() const
	{
		return awst::makeExpressionStatement(awst::makeStoreSlot(dirtySlot(), awst::makeIntegerConstant(1, loc), loc), loc);
	}
	/// A missed cleanup must never surface old words: the index is this call's.
	std::shared_ptr<awst::Statement> assertCurrentIndex() const
	{
		return awst::makeAssertStatement(awst::makeBytesComparison(
			op("box_extract", awst::WType::bytesType(), {index(), awst::makeIntegerConstant(0, loc), awst::makeIntegerConstant(32, loc)}),
			awst::EqualityComparison::Eq, ExecutionContext::callTag(types, loc), loc), loc, "stale transient index");
	}
};
}

std::shared_ptr<awst::Expression> TransientStorage::readWord(TypeMapper& _types,
	std::shared_ptr<awst::Expression> _key, awst::SourceLocation const& _loc)
{
	auto id = outlinedHelper(_types.artifacts(), "transient:read", [] { return std::string("__puyasol_t_read"); },
		{{"key", awst::WType::bytesType(), _loc}}, awst::WType::biguintType(), false, _loc, [&](awst::Block& _body) {
			Boxes b{_types, _loc};
			auto got = awst::makeVarExpression("__got", awst::withFlag(awst::WType::bytesType()), _loc);
			_body.body.push_back(awst::makeAssignmentStatement(got, b.op("box_get", got->wtype,
				{awst::makeVarExpression("key", awst::WType::bytesType(), _loc)}), _loc));
			auto found = awst::makeBlock(_loc, {b.assertCurrentIndex()});
			found->body.push_back(awst::makeReturnStatement(
				awst::makeAsBiguint(awst::makeTupleItem(got, 0, awst::WType::bytesType(), _loc), _loc), _loc));
			_body.body.push_back(awst::makeIfElse(awst::makeTupleItem(got, 1, awst::WType::boolType(), _loc),
				std::move(found), nullptr, _loc));
			_body.body.push_back(awst::makeReturnStatement(awst::makeAsBiguint(awst::makeBzero(32, _loc), _loc), _loc));
		}, false);
	return awst::makeSubroutineCall(awst::SubroutineID{id}, awst::WType::biguintType(), _loc, {{"key", std::move(_key)}});
}

std::shared_ptr<awst::Statement> TransientStorage::writeWord(TypeMapper& _types,
	std::shared_ptr<awst::Expression> _key, std::shared_ptr<awst::Expression> _word, awst::SourceLocation const& _loc)
{
	auto id = outlinedHelper(_types.artifacts(), "transient:write", [] { return std::string(writeName); },
		{{"key", awst::WType::bytesType(), _loc}, {"word", awst::WType::biguintType(), _loc}}, awst::WType::voidType(),
		false, _loc, [&](awst::Block& _body) {
			Boxes b{_types, _loc};
			auto key = [&] { return awst::makeVarExpression("key", awst::WType::bytesType(), _loc); };
			auto word = awst::makeVarExpression("word", awst::WType::biguintType(), _loc);
			// A new word box joins the index, created by the call's first one. A zero word
			// needs no new box (absent reads as zero); an indexed one keeps its box and entry.
			auto length = [&] { return awst::withFlag(awst::WType::uint64Type()); };
			auto index = awst::makeVarExpression("__index", length(), _loc);
			auto indexLength = awst::makeTupleItem(index, 0, awst::WType::uint64Type(), _loc);
			auto append = awst::makeBlock(_loc, {b.assertCurrentIndex()});
			append->body.push_back(awst::makeExpressionStatement(b.op("box_resize", awst::WType::voidType(), {b.index(),
				awst::makeUInt64BinOp(indexLength, awst::UInt64BinaryOperator::Add, awst::makeIntegerConstant(33, _loc), _loc)}), _loc));
			append->body.push_back(awst::makeExpressionStatement(b.op("box_replace", awst::WType::voidType(),
				{b.index(), indexLength, key()}), _loc));
			auto create = awst::makeBlock(_loc, {awst::makeExpressionStatement(b.op("box_put", awst::WType::voidType(), {b.index(),
				awst::makeConcat(ExecutionContext::callTag(_types, _loc), key(), _loc)}), _loc)});
			auto added = awst::makeBlock(_loc, {awst::makeIfElse(awst::makeNumericCompare(word, awst::NumericComparison::Eq,
				awst::makeBiguintConstant("0", _loc), _loc), awst::makeBlock(_loc, {awst::makeReturnStatement(nullptr, _loc)}),
				nullptr, _loc), b.markDirty(), awst::makeAssignmentStatement(index, b.op("box_len", length(), {b.index()}), _loc)});
			added->body.push_back(awst::makeIfElse(awst::makeTupleItem(index, 1, awst::WType::boolType(), _loc),
				std::move(append), std::move(create), _loc));
			_body.body.push_back(awst::makeIfElse(awst::makeNot(awst::makeTupleItem(b.op("box_len", length(), {key()}), 1,
				awst::WType::boolType(), _loc), _loc), std::move(added), nullptr, _loc));
			_body.body.push_back(awst::makeExpressionStatement(b.op("box_put", awst::WType::voidType(),
				{key(), awst::makeZeroExtendToN(awst::makeAsBytes(word, _loc), 32, _loc)}), _loc));
		}, false);
	return awst::makeExpressionStatement(awst::makeSubroutineCall(awst::SubroutineID{id}, awst::WType::voidType(), _loc,
		{{"key", std::move(_key)}, {"word", std::move(_word)}}), _loc);
}

std::shared_ptr<awst::Statement> TransientStorage::openIndex(TypeMapper& _types, awst::SourceLocation const& _loc)
{
	Boxes b{_types, _loc};
	auto open = awst::makeBlock(_loc, {b.markDirty()});
	open->body.push_back(awst::makeExpressionStatement(b.op("box_put", awst::WType::voidType(),
		{b.index(), ExecutionContext::callTag(_types, _loc)}), _loc));
	auto current = awst::makeBlock(_loc, {b.assertCurrentIndex()});
	return awst::makeIfElse(awst::makeTupleItem(b.op("box_len", awst::withFlag(awst::WType::uint64Type()), {b.index()}), 1,
		awst::WType::boolType(), _loc), std::move(current), std::move(open), _loc);
}

namespace
{
/// `__puyasol_t_clear()`: delete the call's word boxes and its index.
std::shared_ptr<awst::Subroutine> clearSubroutine(TypeMapper& _types, awst::SourceLocation const& _loc)
{
	Boxes b{_types, _loc};
	auto body = awst::makeBlock(_loc);
	auto done = [&] { auto block = awst::makeBlock(_loc); block->body.push_back(awst::makeReturnStatement(nullptr, _loc)); return block; };
	// Nothing to delete unless this call created a word or ran a copy.
	body->body.push_back(awst::makeIfElse(awst::makeNumericCompare(
		awst::makeIntrinsicCall("load", awst::WType::uint64Type(), _loc, {b.dirtySlot()}),
		awst::NumericComparison::Eq, awst::makeIntegerConstant(0, _loc), _loc), done(), nullptr, _loc));
	// A full program also runs as a copy, which leaves its caller's words.
	if (_types.program().runsAsCopy())
		body->body.push_back(awst::makeIfElse(awst::makeNumericCompare(
			awst::makeIntrinsicCall("load", awst::WType::uint64Type(), _loc, {ScratchLayout::contextAppSlot}),
			awst::NumericComparison::Ne, awst::makeGlobal("CurrentApplicationID", awst::WType::uint64Type(), _loc), _loc),
			done(), nullptr, _loc));
	auto index = awst::makeVarExpression("__index", awst::withFlag(awst::WType::uint64Type()), _loc);
	body->body.push_back(awst::makeAssignmentStatement(index, b.op("box_len", index->wtype, {b.index()}), _loc));
	body->body.push_back(awst::makeIfElse(awst::makeNot(awst::makeTupleItem(index, 1, awst::WType::boolType(), _loc), _loc),
		done(), nullptr, _loc));
	auto at = awst::makeVarExpression("__at", awst::WType::uint64Type(), _loc);
	body->body.push_back(awst::makeAssignmentStatement(at, awst::makeIntegerConstant(32, _loc), _loc));
	auto loop = awst::makeBlock(_loc, {awst::makeExpressionStatement(b.op("box_del", awst::WType::boolType(), {b.op("box_extract",
		awst::WType::bytesType(), {b.index(), at, awst::makeIntegerConstant(33, _loc)})}), _loc),
		awst::makeAssignmentStatement(at, awst::makeUInt64BinOp(at, awst::UInt64BinaryOperator::Add, awst::makeIntegerConstant(33, _loc), _loc), _loc)});
	body->body.push_back(awst::makeWhileLoop(awst::makeNumericCompare(at, awst::NumericComparison::Lt,
		awst::makeTupleItem(index, 0, awst::WType::uint64Type(), _loc), _loc), std::move(loop), _loc));
	body->body.push_back(awst::makeExpressionStatement(b.op("box_del", awst::WType::boolType(), {b.index()}), _loc));
	return awst::makeSubroutine(clearName, clearName, {}, awst::WType::voidType(), std::move(body), false, _loc);
}

std::shared_ptr<awst::Statement> clearCall(awst::SourceLocation const& _loc)
{
	return awst::makeExpressionStatement(
		awst::makeSubroutineCall(awst::SubroutineID{clearName}, awst::WType::voidType(), _loc), _loc);
}
}

void TransientStorage::finishProgram(std::vector<std::shared_ptr<awst::RootNode>>& _roots, TypeMapper& _types)
{
	// A program that only runs as a delegate copy never cleans up: its caller's exit does. The runtime program
	// of a contract built as a creation and a runtime program is the application itself, and cleans up.
	if (_types.program().role == ProgramPlan::Role::RuntimeCopy) return;
	// This program writes transient words, or DELEGATECALLs code that may
	// (a self-call copy of a program without transient storage cannot).
	bool writes = false, delegates = false;
	awst::forEachRootBody(_roots, [&](awst::Block& _body, auto const&, awst::Subroutine*) {
		awst::visitExpressions(std::as_const(_body), [&](awst::Expression const& _expression) {
			if (auto const* target = awst::subroutineIdOf(_expression))
			{
				writes |= target->target == writeName;
				// A routed DELEGATECALL (--delegate-routes) opens a copy of another program too.
				delegates |= target->target == "__dlg_open" || target->target == "__dlg_open_routed";
			}
		});
	}, /*_includeClear=*/false, /*_includeLsig=*/false);
	awst::Contract* contract = nullptr;
	for (auto const& root: _roots)
		if (auto* app = dynamic_cast<awst::Contract*>(root.get())) contract = app;
	if (!(writes || delegates) || !contract) return;

	auto const& loc = contract->approvalProgram.sourceLocation;
	contract->reservedScratchSpace.push_back(ScratchLayout::transientFlagSlot);
	// A copy appends to this call's index: a DELEGATECALL's, or a self-call's
	// when this program writes transient words.
	for (auto const& root: _roots)
		if (auto* sub = dynamic_cast<awst::Subroutine*>(root.get()); sub && sub->body
			&& (sub->id == "__dlg_open" || sub->id == "__dlg_open_routed"
				|| (writes && sub->id == "__dlg_open_self")))
			sub->body->body.insert(sub->body->body.begin(), Boxes{_types, loc}.markDirty());
	// Every successful exit: the approval program's returns, then each halt.
	awst::transformReturns(contract->approvalProgram.body->body,
		[&](awst::ReturnStatement& _return, std::vector<std::shared_ptr<awst::Statement>>& _prefix) {
			if (_return.value)
			{
				_return.value = awst::makePinned(_prefix, "__transient_exit_", "TransientStorage.exit", std::move(_return.value), loc);
			}
			_prefix.push_back(clearCall(loc));
		});
	awst::insertBeforeHalts(contract->approvalProgram.body->body, clearCall);
	for (auto& method: contract->methods)
		if (method.body && method.memberName != ExecutionContext::enterName)
			awst::insertBeforeHalts(method.body->body, clearCall);
	for (auto const& root: _roots)
		if (auto* sub = dynamic_cast<awst::Subroutine*>(root.get()); sub && sub->body)
			awst::insertBeforeHalts(sub->body->body, clearCall);
	_roots.push_back(clearSubroutine(_types, loc));
}

namespace
{
/// "t" ++ the slot's 32-byte big-endian word.
std::shared_ptr<awst::Expression> varKey(TransientStorage::TransientVar const& _info, awst::SourceLocation const& _loc)
{
	auto key = solidity::toBigEndian(_info.slot);
	key.insert(key.begin(), 't');
	return awst::makeBytesConstant(std::move(key), _loc);
}

/// Solc offsets start at the low end; each word is big-endian.
unsigned bytePosition(TransientStorage::TransientVar const& _info)
{
	return 32 - _info.byteOffset - _info.byteSize;
}
}

std::shared_ptr<awst::Expression> TransientStorage::buildRead(
	VariableDeclaration const& _var,
	awst::SourceLocation const& _loc) const
{
	auto const* info = getVarInfoById(_var.id());
	if (!info) return nullptr;
	auto raw = awst::makeExtract(awst::makeAsBytes(readWord(*m_types, varKey(*info, _loc), _loc), _loc),
		static_cast<int>(bytePosition(*info)), static_cast<int>(info->byteSize), _loc);
	return SlotWordCodec::packedBytesToNative(std::move(raw), info->wtype,
		info->solType, info->byteSize, _loc);
}

std::shared_ptr<awst::Statement> TransientStorage::buildWrite(
	VariableDeclaration const& _var, std::shared_ptr<awst::Expression> _value,
	awst::SourceLocation const& _loc) const
{
	auto const* info = getVarInfoById(_var.id());
	if (!info) return nullptr;
	auto packed = SlotWordCodec::nativeToPackedBytes(std::move(_value), info->wtype, info->byteSize, _loc);
	auto word = info->byteSize == SLOT_SIZE ? packed
		: awst::makeReplace3(awst::makeAsBytes(readWord(*m_types, varKey(*info, _loc), _loc), _loc),
			awst::makeIntegerConstant(bytePosition(*info), _loc), std::move(packed), _loc);
	return awst::makeBlock(_loc, {writeWord(*m_types, varKey(*info, _loc), awst::makeAsBiguint(std::move(word), _loc), _loc)});
}

} // namespace puyasol::builder
