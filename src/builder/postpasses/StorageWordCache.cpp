/// @file StorageWordCache.cpp
/// Declared in PostPasses.h.

#include "builder/avm/BigUIntMathHelpers.h"
#include "builder/postpasses/PostPasses.h"
#include "builder/postpasses/SingleDefinitions.h"
#include "builder/storage/slot/runtime/StorageRoutines.h"
#include "builder/storage/StorageLayout.h"
#include "awst/StatementWalk.h"
#include "awst/Visit.h"
#include "AvmLimits.h"

#include <libsolutil/Keccak256.h>

#include <algorithm>
#include <map>
#include <optional>
#include <set>
#include <stdexcept>
#include <string>
#include <tuple>
#include <unordered_set>
#include <utility>
#include <variant>

namespace puyasol::builder
{
namespace
{
/// Three shapes of once-evaluated expressions (SingleEvaluation) for which the cache would hand out a wrong word. The
/// frontend produces none of them (logged over the four size corpora and the suite, 2026-11-11: no occurrence);
/// each is met by caching less where it occurs:
/// - one used as a slot key after a variable it reads was assigned is an unknown word (its key would spell the new
///   value's slot);
/// - a pinned write value or a hoisted read is not moved ahead of the first evaluation of one of its parts: the read
///   is read again;
/// - one holding a word access, first walked in one block and reused in another, clears the other block's cache.
/// The record covers one root body.
struct OnceEvaluated
{
	/// Where each was first walked: the block's cache and its statement.
	std::map<awst::Expression const*, std::pair<void const*, size_t>> first;
	/// The variables each reads.
	std::map<awst::Expression const*, std::set<std::string>> vars;
	/// Those with a variable assigned since their first walk.
	std::unordered_set<awst::Expression const*> stale;
	void reset() { first.clear(); vars.clear(); stale.clear(); }
};
OnceEvaluated& onceEvaluated() { thread_local OnceEvaluated record; return record; }
/// The temps the pass bound to a 32-byte word (a hoisted read, a forwarded write value), by the identity their
/// references carry. The record covers one root body.
std::unordered_set<unsigned long long>& wordTemps()
{
	thread_local std::unordered_set<unsigned long long> temps;
	return temps;
}
/// A once-evaluated slot used as a key after one of its variables was assigned.
bool staleKey(awst::SingleEvaluation const& _once) { return onceEvaluated().stale.contains(&_once); }


/// Which box a cached word is in: a declared page's key and position, a far slot's
/// page, or a slot that may be either.
enum class Kind { Page, Far, Slot };

/// A word access: its kind, whether it writes, and its stored value's argument.
struct Access
{
	Kind kind = Kind::Page;
	bool write = false;
	size_t value = 2;
};

std::optional<Access> accessOf(awst::Expression const& _e)
{
	auto const* id = awst::subroutineIdOf(_e);
	auto const routine = id ? storageRoutineOf(id->target) : std::nullopt;
	if (!routine) return std::nullopt;
	switch (*routine)
	{
	case StorageRoutine::PageRead: return Access{Kind::Page, false, 2};
	case StorageRoutine::PageWrite: return Access{Kind::Page, true, 2};
	case StorageRoutine::FarRead: return Access{Kind::Far, false, 1};
	case StorageRoutine::FarWrite: return Access{Kind::Far, true, 1};
	case StorageRoutine::StorageRead: return Access{Kind::Slot, false, 1};
	case StorageRoutine::StorageWrite: return Access{Kind::Slot, true, 1};
	default: return std::nullopt;
	}
}

/// A page word: its box key rendered as text (constants, variables, casts,
/// intrinsics and byte operations over them), the variables that text reads
/// and the constant byte position.
struct Word
{
	std::string key;
	std::string at;
	std::set<std::string> vars;
	std::optional<std::vector<uint8_t>> bytes; ///< the key's value when constant (a far or slot word: its slot)
	Kind kind = Kind::Page;
	bool operator<(Word const& _other) const { return std::tie(kind, key, at) < std::tie(_other.kind, _other.key, _other.at); }
	/// Another box word for sure: the same key at another position, or two
	/// constant keys with different values. Keys through variables may alias.
	/// A page key and a far slot name different boxes; a slot may be either.
	bool distinct(Word const& _other) const
	{
		if (kind != _other.kind)
			return (kind == Kind::Page && _other.kind == Kind::Far) || (kind == Kind::Far && _other.kind == Kind::Page);
		return key == _other.key ? at != _other.at : bytes && _other.bytes && *bytes != *_other.bytes;
	}
};

std::optional<std::vector<uint8_t>> constantBytes(awst::Expression const& _e, SingleDefinitions const& _defs, int _depth = 0);

/// `b|` of two constants: the shorter operand zero-extended to the longer. One side may be an integer constant
/// read as bytes (whose encoded length is not spelled) when it fits the other, a constant word: the result is the
/// word's length either way.
std::optional<std::vector<uint8_t>> constantOr(awst::Expression const& _left, awst::Expression const& _right,
	SingleDefinitions const& _defs, int _depth)
{
	auto integer = [](awst::Expression const& _arg) -> std::optional<std::vector<uint8_t>> {
		auto const* e = &_arg;
		while (auto const* cast = dynamic_cast<awst::ReinterpretCast const*>(e)) e = cast->expr.get();
		auto const* c = dynamic_cast<awst::IntegerConstant const*>(e);
		if (!c || c->wtype != awst::WType::biguintType() || c->value.empty() || c->value[0] == '-') return std::nullopt;
		return solidity::toCompactBigEndian(solidity::bigint(c->value));
	};
	auto a = constantBytes(_left, _defs, _depth + 1), b = constantBytes(_right, _defs, _depth + 1);
	if (a && !b)
		if (auto i = integer(_right); i && i->size() <= a->size()) b = std::move(i);
	if (b && !a)
		if (auto i = integer(_left); i && i->size() <= b->size()) a = std::move(i);
	if (!a || !b) return std::nullopt;
	if (a->size() < b->size()) std::swap(a, b);
	auto const shift = a->size() - b->size();
	for (size_t i = 0; i < b->size(); ++i) (*a)[shift + i] |= (*b)[i];
	return a;
}

/// The value of a constant key: a page key, or the keccak of a constant
/// preimage (pads, slot constants, `itob` of a constant index, `b|` of a word and a constant).
std::optional<std::vector<uint8_t>> constantBytes(awst::Expression const& _e, SingleDefinitions const& _defs, int _depth)
{
	if (_depth > 16) return std::nullopt;
	if (auto const* c = dynamic_cast<awst::BytesConstant const*>(&_e)) return c->value;
	if (dynamic_cast<awst::VarExpression const*>(&_e))
	{
		auto const bound = _defs.of(_e);
		return bound ? constantBytes(*bound, _defs, _depth + 1) : std::nullopt;
	}
	if (auto const* cast = dynamic_cast<awst::ReinterpretCast const*>(&_e)) return constantBytes(*cast->expr, _defs, _depth + 1);
	if (auto const* once = dynamic_cast<awst::SingleEvaluation const*>(&_e)) return constantBytes(*once->source, _defs, _depth + 1);
	if (auto const* item = dynamic_cast<awst::TupleItemExpression const*>(&_e))
	{
		auto const* tuple = dynamic_cast<awst::TupleExpression const*>(item->base.get());
		auto const bound = tuple ? nullptr : _defs.of(*item->base);
		if (!tuple) tuple = dynamic_cast<awst::TupleExpression const*>(bound.get());
		if (!tuple || item->index >= static_cast<int>(tuple->items.size())) return std::nullopt;
		return constantBytes(*tuple->items[item->index], _defs, _depth + 1);
	}
	if (auto const* op = dynamic_cast<awst::BytesBinaryOperation const*>(&_e); op && op->op == awst::BytesBinaryOperator::BitOr)
		return constantOr(*op->left, *op->right, _defs, _depth);
	auto const* call = dynamic_cast<awst::IntrinsicCall const*>(&_e);
	if (!call) return std::nullopt;
	auto integer = [](awst::Expression const& _arg) -> std::optional<uint64_t> {
		auto const* c = dynamic_cast<awst::IntegerConstant const*>(&_arg);
		if (!c || c->value.empty() || c->value.size() > 19 || c->value.find_first_not_of("0123456789") != std::string::npos)
			return std::nullopt;
		return std::stoull(c->value);
	};
	auto const& args = call->stackArgs;
	if (call->opCode == "bzero" && args.size() == 1)
		if (auto const n = integer(*args[0]); n && *n <= avm::maxAvmBytesSize) return std::vector<uint8_t>(*n, 0);
	if (call->opCode == "itob" && args.size() == 1)
		if (auto const v = integer(*args[0]))
		{
			std::vector<uint8_t> out(8);
			for (int i = 0; i < 8; ++i) out[7 - i] = static_cast<uint8_t>(*v >> (8 * i));
			return out;
		}
	if (call->opCode == "concat" && args.size() == 2)
		if (auto a = constantBytes(*args[0], _defs, _depth + 1), b = constantBytes(*args[1], _defs, _depth + 1); a && b)
		{
			a->insert(a->end(), b->begin(), b->end());
			return a;
		}
	if (call->opCode == "extract" && call->immediates.size() == 2 && args.size() == 1)
		if (auto const* start = std::get_if<int>(&call->immediates[0]), *length = std::get_if<int>(&call->immediates[1]);
			start && length && *start >= 0 && *length > 0)
			if (auto const in = constantBytes(*args[0], _defs, _depth + 1); in && static_cast<size_t>(*start + *length) <= in->size())
				return std::vector<uint8_t>(in->begin() + *start, in->begin() + *start + *length);
	if (call->opCode == "keccak256" && args.size() == 1)
		if (auto const pre = constantBytes(*args[0], _defs, _depth + 1)) return solidity::util::keccak256(*pre).asBytes();
	if (call->opCode == "b|" && args.size() == 2) return constantOr(*args[0], *args[1], _defs, _depth);
	return std::nullopt;
}

bool pureOp(std::string const& _op);

/// An intrinsic whose value depends only on its operands for the whole call: Puya's pure ops, and
/// `global` fields other than the opcode budget. A scratch read (`load`, `loads`: EVM memory) or a
/// state read is not one: two evaluations may differ.
bool keyOp(awst::IntrinsicCall const& _call)
{
	if (pureOp(_call.opCode)) return true;
	if (_call.opCode != "global" || _call.immediates.size() != 1) return false;
	auto const* field = std::get_if<std::string>(&_call.immediates[0]);
	return field && *field != "OpcodeBudget";
}

/// The slot sum `__far_at(b, k)`: arithmetic on its two operands, with no effect.
bool isSlotSum(awst::Expression const& _e)
{
	auto const* id = awst::subroutineIdOf(_e);
	return id && storageRoutineOf(id->target) == StorageRoutine::FarAt;
}

/// No effect anywhere in `_e`, and every intrinsic in it passes `_op`. A call has one, whatever it calls, but the
/// slot sum.
template <class Op>
bool effectFree(std::shared_ptr<awst::Expression> const& _e, Op const& _op)
{
	bool ok = true;
	auto const holder = awst::makeExpressionStatement(_e, _e->sourceLocation);
	awst::visitExpressions(*holder, [&](awst::Expression const& _node) {
		if (auto const* call = dynamic_cast<awst::IntrinsicCall const*>(&_node)) ok = ok && _op(*call);
		else if (dynamic_cast<awst::SubroutineCallExpression const*>(&_node)) ok = ok && isSlotSum(_node);
		else if (dynamic_cast<awst::AssignmentExpression const*>(&_node) || dynamic_cast<awst::SubmitInnerTransaction const*>(&_node))
			ok = false;
	});
	return ok;
}

/// `_e` holds the same value wherever it is evaluated, given its variables.
bool keyTree(std::shared_ptr<awst::Expression> const& _e) { return effectFree(_e, keyOp); }

/// As `keyTree`, with Puya's pure ops only.
bool pureTree(std::shared_ptr<awst::Expression> const& _e)
{
	return effectFree(_e, [](awst::IntrinsicCall const& _call) { return pureOp(_call.opCode); });
}

/// What single-assignment `_e` is bound to, when its definition holds at every use: no variable in
/// it is reassigned and it reads nothing that changes (a local bound to a memory read is a snapshot,
/// not the read).
std::shared_ptr<awst::Expression> stableBinding(SingleDefinitions const& _defs, awst::Expression const& _e)
{
	auto bound = _defs.of(_e);
	return bound && _defs.stable(bound) && keyTree(bound) ? bound : nullptr;
}

/// `_e` as text when its value depends only on variables and constants
/// (a SingleEvaluation node is its identity: one evaluation). A variable
/// is the one it copies (`__seq_3 = p`), so every statement's temp for the
/// same storage local renders the same.
std::optional<std::string> render(awst::Expression const& _e, std::set<std::string>& _vars, SingleDefinitions const& _defs, int _depth = 0)
{
	if (_depth < 16)
	{
		if (auto const k = foldedConstant(_e, false)) return "i:" + k->str();
		// A constant byte value is its bytes, however it is spelled (`b|(bzero(32), 0)`, `concat(bzero(24), itob(0))`).
		if (_e.wtype != awst::WType::biguintType())
			if (auto const bytes = constantBytes(_e, _defs)) return "b:" + std::string(bytes->begin(), bytes->end());
		if (auto const* big = dynamic_cast<awst::BigUIntBinaryOperation const*>(&_e))
		{
			auto l = render(*big->left, _vars, _defs, _depth + 1), r = render(*big->right, _vars, _defs, _depth + 1);
			if (!l || !r) return std::nullopt;
			return "big:" + std::to_string(static_cast<int>(big->op)) + "(" + *l + ")(" + *r + ")";
		}
		// One evaluation of pure parts is those parts: two nodes spelling one slot are one word.
		if (auto const* once = dynamic_cast<awst::SingleEvaluation const*>(&_e); once && pureTree(once->source))
		{
			if (staleKey(*once)) return std::nullopt;
			if (auto text = render(*once->source, _vars, _defs, _depth + 1)) return text;
		}
		if (isSlotSum(_e))
		{
			auto const& call = static_cast<awst::SubroutineCallExpression const&>(_e);
			if (call.args.size() != 2) return std::nullopt;
			auto b = render(*call.args[0].value, _vars, _defs, _depth + 1), k = render(*call.args[1].value, _vars, _defs, _depth + 1);
			if (!b || !k) return std::nullopt;
			return "at(" + *b + ")(" + *k + ")";
		}
	}
	if (auto const* var = dynamic_cast<awst::VarExpression const*>(&_e))
	{
		// A single-assignment temp bound to an expression is that expression.
		if (auto const bound = stableBinding(_defs, _e); bound && !dynamic_cast<awst::VarExpression const*>(bound.get()) && _depth < 16)
			if (auto text = render(*bound, _vars, _defs, _depth + 1)) return text;
		auto const name = resolvedVariable(_defs, var->name);
		_vars.insert(name);
		return "v:" + name;
	}
	if (auto const* c = dynamic_cast<awst::IntegerConstant const*>(&_e)) return "i:" + c->value;
	if (auto const* c = dynamic_cast<awst::BytesConstant const*>(&_e))
		return "b:" + std::string(c->value.begin(), c->value.end());
	if (auto const* once = dynamic_cast<awst::SingleEvaluation const*>(&_e))
		return "s:" + std::to_string(reinterpret_cast<uintptr_t>(once));
	if (auto const* cast = dynamic_cast<awst::ReinterpretCast const*>(&_e))
		return render(*cast->expr, _vars, _defs, _depth + 1);
	// A tuple handle's base or offset: the item of what the tuple holds.
	if (auto const* item = dynamic_cast<awst::TupleItemExpression const*>(&_e))
	{
		if (auto const bound = stableBinding(_defs, *item->base); bound && _depth < 16)
			if (auto const* tuple = dynamic_cast<awst::TupleExpression const*>(bound.get());
				tuple && item->index < static_cast<int>(tuple->items.size()))
				return render(*tuple->items[item->index], _vars, _defs, _depth + 1);
		auto base = render(*item->base, _vars, _defs, _depth + 1);
		if (!base) return std::nullopt;
		return "ti:" + std::to_string(item->index) + "(" + *base + ")";
	}
	// `text` followed by each part's rendering in parentheses.
	auto withParts = [&](std::string text, std::vector<std::shared_ptr<awst::Expression>> const& _parts)
		-> std::optional<std::string> {
		for (auto const& item: _parts)
		{
			auto part = render(*item, _vars, _defs, _depth + 1);
			if (!part) return std::nullopt;
			text += "(" + *part + ")";
		}
		return text;
	};
	if (auto const* tuple = dynamic_cast<awst::TupleExpression const*>(&_e)) return withParts("tuple", tuple->items);
	if (auto const* call = dynamic_cast<awst::IntrinsicCall const*>(&_e))
	{
		if (!keyOp(*call)) return std::nullopt; // its value is not a function of its operands
		std::string text = "op:" + call->opCode;
		for (auto const& immediate: call->immediates)
			text += std::holds_alternative<int>(immediate) ? "," + std::to_string(std::get<int>(immediate)) : "," + std::get<std::string>(immediate);
		return withParts(std::move(text), call->stackArgs);
	}
	if (auto const* bytes = dynamic_cast<awst::BytesBinaryOperation const*>(&_e))
		return withParts("bb:" + std::to_string(static_cast<int>(bytes->op)), {bytes->left, bytes->right});
	return std::nullopt;
}

/// A word read or write call of any kind.
awst::SubroutineCallExpression* wordCall(awst::Expression& _e, bool _write)
{
	auto const access = accessOf(_e);
	return access && access->write == _write ? static_cast<awst::SubroutineCallExpression*>(&_e) : nullptr;
}

/// The 32-byte word the helper stores: a page read yields exactly that, so
/// a value forwarded in its place must too (sub-word extracts, ARC4 returns
/// and length checks rely on the width).
std::shared_ptr<awst::Expression> asWord(std::shared_ptr<awst::Expression> _value)
{
	auto const* var = dynamic_cast<awst::VarExpression const*>(_value.get());
	if (wordCall(*_value, false) || (var && wordTemps().contains(var->identity))) return _value;
	auto const loc = _value->sourceLocation;
	return awst::makeAsBiguint(awst::makeFittingWord32(std::move(_value), loc), loc);
}

/// An expression over constants (through single-assignment temps): Puya
/// folds it and carries its padded word as a 32-byte pool constant, dearer
/// than reading the word back.
bool foldable(awst::Expression const& _e, SingleDefinitions const& _defs, int _depth = 0)
{
	if (_depth > 16) return false;
	if (dynamic_cast<awst::IntegerConstant const*>(&_e) || dynamic_cast<awst::BytesConstant const*>(&_e)
		|| dynamic_cast<awst::BoolConstant const*>(&_e))
		return true;
	if (dynamic_cast<awst::VarExpression const*>(&_e))
	{
		auto const bound = _defs.of(_e);
		return bound && foldable(*bound, _defs, _depth + 1);
	}
	if (auto const* cast = dynamic_cast<awst::ReinterpretCast const*>(&_e)) return foldable(*cast->expr, _defs, _depth + 1);
	if (auto const* once = dynamic_cast<awst::SingleEvaluation const*>(&_e)) return foldable(*once->source, _defs, _depth + 1);
	if (auto const* item = dynamic_cast<awst::TupleItemExpression const*>(&_e)) return foldable(*item->base, _defs, _depth + 1);
	if (auto const* tuple = dynamic_cast<awst::TupleExpression const*>(&_e))
		return std::ranges::all_of(tuple->items, [&](auto const& _item) { return foldable(*_item, _defs, _depth + 1); });
	if (auto const* call = dynamic_cast<awst::IntrinsicCall const*>(&_e))
		return !call->stackArgs.empty()
			&& std::ranges::all_of(call->stackArgs, [&](auto const& _arg) { return foldable(*_arg, _defs, _depth + 1); });
	auto both = [&](auto const& _left, auto const& _right) {
		return foldable(*_left, _defs, _depth + 1) && foldable(*_right, _defs, _depth + 1);
	};
	if (auto const* bytes = dynamic_cast<awst::BytesBinaryOperation const*>(&_e)) return both(bytes->left, bytes->right);
	if (auto const* big = dynamic_cast<awst::BigUIntBinaryOperation const*>(&_e)) return both(big->left, big->right);
	if (auto const* u64 = dynamic_cast<awst::UInt64BinaryOperation const*>(&_e)) return both(u64->left, u64->right);
	return false;
}

std::optional<Word> wordOf(awst::SubroutineCallExpression const& _call, SingleDefinitions const& _defs)
{
	auto const access = accessOf(_call);
	if (access && access->kind != Kind::Page)
	{
		if (_call.args.empty()) return std::nullopt;
		// The slot as a base and a constant word offset: `__far_at(b, k)`, `b + k`.
		std::shared_ptr<awst::Expression> base = _call.args[0].value;
		std::optional<solidity::bigint> offset = solidity::bigint(0);
		auto const top = stripCasts(base);
		if (isSlotSum(*top))
		{
			auto const& at = static_cast<awst::SubroutineCallExpression const&>(*top);
			if (auto const* k = at.args.size() == 2 ? dynamic_cast<awst::IntegerConstant const*>(at.args[1].value.get()) : nullptr)
			{
				base = at.args[0].value;
				offset = solidity::bigint(k->value);
			}
		}
		else
		{
			auto sum = top;
			if (auto const* once = dynamic_cast<awst::SingleEvaluation const*>(sum.get()); once && pureTree(once->source))
			{
				if (staleKey(*once)) return std::nullopt;
				sum = stripCasts(once->source);
			}
			if (auto const* add = dynamic_cast<awst::BigUIntBinaryOperation const*>(sum.get());
				add && add->op == awst::BigUIntBinaryOperator::Add)
				if (auto const k = foldedConstant(*add->right, false))
				{
					// (only when the SingleEvaluation's parts render: a pure sum)
					std::set<std::string> probe;
					if (render(*add->left, probe, _defs)) { base = add->left; offset = k; }
				}
		}
		Word word;
		word.kind = access->kind;
		word.at = offset->str();
		auto key = render(*base, word.vars, _defs);
		if (!key) return std::nullopt;
		word.key = std::move(*key);
		// A constant slot's 32 bytes (base + offset, mod 2^256).
		solidity::bigint const mask = (solidity::bigint(1) << 256) - 1;
		if (auto const bytes = constantBytes(*base, _defs); bytes && bytes->size() <= 32)
		{
			solidity::bigint value = 0;
			for (auto const b: *bytes) value = (value << 8) | b;
			word.bytes = solidity::toBigEndian(solidity::u256((value + *offset) & mask));
		}
		else if (auto const k = foldedConstant(*stripCasts(base), false))
			word.bytes = solidity::toBigEndian(solidity::u256((*k + *offset) & mask));
		return word;
	}
	if (_call.args.size() < 2) return std::nullopt;
	auto const* at = dynamic_cast<awst::IntegerConstant const*>(_call.args[1].value.get());
	if (!at) return std::nullopt;
	Word word;
	word.at = at->value;
	auto key = render(*_call.args[0].value, word.vars, _defs);
	if (!key) return std::nullopt;
	word.key = std::move(*key);
	word.bytes = constantBytes(*_call.args[0].value, _defs);
	return word;
}

/// The variables an assignment target binds.
void boundVars(awst::Expression const& _target, std::set<std::string>& _out)
{
	if (auto const* var = dynamic_cast<awst::VarExpression const*>(&_target)) _out.insert(var->name);
	else if (auto const* tuple = dynamic_cast<awst::TupleExpression const*>(&_target))
		for (auto const& item: tuple->items) boundVars(*item, _out);
}

/// Puya's PURE_AVM_OPS: no effect, and the same value wherever in the program it runs.
bool pureOp(std::string const& _op)
{
	static std::unordered_set<std::string> const ops{
		"txn", "sha256", "keccak256", "sha3_256", "sha512", "sha512_256", "bitlen", "!", "!=", "&", "&&", "<", "<=",
		"==", ">", ">=", "|", "||", "~", "addw", "mulw", "itob", "len", "select", "sqrt", "shl", "shr", "%", "/",
		"expw", "divmodw", "divw", "*", "+", "-", "^", "exp", "arg", "arg_0", "arg_1", "arg_2", "arg_3", "args",
		"extract", "extract3", "extract_uint16", "extract_uint32", "extract_uint64", "replace2", "replace3",
		"setbit", "setbyte", "getbit", "getbyte", "substring", "substring3", "txna", "txnas", "gtxn", "gtxna",
		"gtxnas", "gtxns", "gtxnsa", "gtxnsas", "b%", "b*", "b+", "b-", "b/", "b^", "btoi", "b!=", "b<", "b<=",
		"b==", "b>", "b>=", "b&", "b|", "b~", "bsqrt", "concat", "bzero"};
	return ops.contains(_op);
}

/// An op a pending page write may cross: computation, transaction and global
/// field reads, scratch, global state and logs. Everything else is a barrier:
/// box ops, and also min_balance / acct_params_get / balance and inner
/// transactions, which observe the allocation a write may create.
bool crossable(std::string const& _op)
{
	static std::unordered_set<std::string> const ops{
		// Other ops that touch neither a box nor the account's allocation.
		"gaid", "gaids", "gload", "gloads", "gloadss", "block", "base64_decode", "json_ref",
		"ecdsa_pk_decompress", "ecdsa_pk_recover", "ec_add", "ec_pairing_check", "ec_scalar_mul",
		"ec_subgroup_check", "ec_multi_scalar_mul", "ec_map_to", "ecdsa_verify", "ed25519verify",
		"ed25519verify_bare", "vrf_verify", "poseidon2", "falcon_verify", "sumhash512",
		// Effects or reads outside the page boxes and the account's allocation.
		"global", "load", "loads", "store", "stores", "log", "app_global_get", "app_global_get_ex",
		"app_global_put", "app_global_del"};
	return pureOp(_op) || ops.contains(_op);
}

/// Whether a call of the subroutine `_id` may read or change storage. Any subroutine may, but those declared not
/// to: a storage routine of no storage use (the slot sum) and the arithmetic kernels. checkDeclaredStorageFree holds
/// their bodies to the declaration.
bool touchesStorage(std::string const& _id)
{
	if (auto const routine = storageRoutineOf(_id)) return storageRoutineInfo(*routine).storage != StorageUse::None;
	return !isMathKernel(_id);
}

/// Whether evaluating `_e`, its operands aside, may read or change a page box or the account's allocation: nothing
/// cached holds across it.
bool reachesStorage(awst::Expression const& _e)
{
	if (auto const* call = dynamic_cast<awst::SubroutineCallExpression const*>(&_e))
	{
		auto const* id = std::get_if<awst::SubroutineID>(&call->target);
		return !id || touchesStorage(id->target);
	}
	if (auto const* intrinsic = dynamic_cast<awst::IntrinsicCall const*>(&_e)) return !crossable(intrinsic->opCode);
	return dynamic_cast<awst::SubmitInnerTransaction const*>(&_e) != nullptr;
}

/// A subroutine declared to touch no storage has a body that reaches none. A declaration its body does not keep
/// would leave stale words cached across its calls, so it stops the compile.
void checkDeclaredStorageFree(std::vector<std::shared_ptr<awst::RootNode>> const& _roots)
{
	for (auto const& root: _roots)
	{
		auto const* sub = dynamic_cast<awst::Subroutine const*>(root.get());
		if (!sub || !sub->body || touchesStorage(sub->id)) continue;
		awst::visitExpressions(std::as_const(*sub->body), [&](awst::Expression const& _e) {
			if (reachesStorage(_e))
				throw std::logic_error("subroutine `" + sub->id + "` is declared to touch no storage and its body may");
		});
	}
}

/// What a word holds at this point of the block.
struct Entry
{
	std::shared_ptr<awst::Expression> value;          ///< the materialised value, once something reuses it
	size_t statement = 0;                             ///< the statement that read or wrote it
	awst::SubroutineCallExpression* write = nullptr;  ///< a pending write
	bool forward = false;                             ///< later reads take its value (not a constant: see foldable)
	bool unread = false;                              ///< no read since could have seen the box: overwriting it makes it dead
	std::shared_ptr<awst::Expression>* read = nullptr; ///< the read's slot in its statement
	bool hoistable = false;                           ///< the read ran before any call in its statement
};

/// One statement list; nested blocks run their own.
class BlockCache
{
public:
	BlockCache(awst::Block& _block, SingleDefinitions const& _defs): m_body(_block.body), m_defs(_defs) {}

	void run()
	{
		for (m_index = 0; m_index < m_body.size(); ++m_index)
		{
			m_barrier = false;
			// A value shared through a SingleEvaluation, or a read that could only
			// be shared that way (a call ran before it), lives in its statement.
			std::erase_if(m_cache, [](auto const& _item) {
				auto const& entry = _item.second;
				return dynamic_cast<awst::SingleEvaluation const*>(entry.value.get()) || (!entry.value && !entry.write && !entry.hoistable);
			});
			statement(*m_body[m_index]);
		}
		for (auto const index: m_dead)
		{
			auto& expr = static_cast<awst::ExpressionStatement&>(*m_body[index]).expr;
			auto* call = wordCall(*expr, true);
			auto const access = *accessOf(*call);
			// The value stays evaluated (it may trap or call); the box write goes.
			if (m_pinned.contains(call)) m_body[index] = nullptr;
			else
			{
				auto value = call->args[access.value].value;
				if (access.kind == Kind::Far) value = awst::makeAsBiguint(std::move(value), expr->sourceLocation);
				m_body[index] = awst::makeAssignmentStatement(temp(expr->sourceLocation), std::move(value), expr->sourceLocation);
			}
		}
		// Before one statement a hoisted read (constant arguments) precedes a
		// pinned write value, which may read it; later inserts land first.
		std::stable_sort(m_inserts.begin(), m_inserts.end(), [](Insert const& _a, Insert const& _b) {
			return _a.index != _b.index ? _a.index > _b.index : !_a.hoist && _b.hoist;
		});
		for (auto& insert: m_inserts)
			m_body.insert(m_body.begin() + static_cast<std::ptrdiff_t>(insert.index), std::move(insert.statement));
		std::erase(m_body, nullptr);
	}

private:
	std::vector<std::shared_ptr<awst::Statement>>& m_body;
	SingleDefinitions const& m_defs;
	std::map<Word, Entry> m_cache;
	struct Insert
	{
		size_t index; ///< the statement it goes before
		bool hoist;   ///< a read hoisted out of that statement (else a pinned write value)
		std::shared_ptr<awst::Statement> statement;
	};
	std::vector<Insert> m_inserts;
	std::set<size_t> m_dead;
	std::set<awst::SubroutineCallExpression const*> m_pinned;
	std::unordered_set<awst::Expression const*> m_seen;
	size_t m_index = 0;
	bool m_barrier = false;  ///< a call or box operation already ran in this statement
	int m_conditional = 0;   ///< inside a branch of a conditional expression

	static std::shared_ptr<awst::VarExpression> temp(awst::SourceLocation const& _loc)
	{
		return awst::Local::fresh("__word_", "StorageWordCache", awst::WType::biguintType()).at(_loc);
	}
	/// `_value`, a 32-byte word, bound to a fresh temp before statement `_before`.
	std::shared_ptr<awst::Expression> pin(std::shared_ptr<awst::Expression> _value, size_t _before, bool _hoist)
	{
		auto var = temp(_value->sourceLocation);
		wordTemps().insert(var->identity);
		m_inserts.push_back({_before, _hoist, awst::makeAssignmentStatement(var, std::move(_value), var->sourceLocation)});
		return var;
	}
	/// Whether `_e` can be evaluated ahead of statement `_statement`: nothing in it is first evaluated there.
	bool movableAhead(std::shared_ptr<awst::Expression> const& _e, size_t _statement) const
	{
		bool movable = true;
		auto const holder = awst::makeExpressionStatement(_e, _e->sourceLocation);
		awst::visitExpressions(*holder, [&](awst::Expression const& _node) {
			auto const* once = dynamic_cast<awst::SingleEvaluation const*>(&_node);
			if (!once || pureTree(once->source)) return;
			auto const it = onceEvaluated().first.find(once);
			if (it != onceEvaluated().first.end() && it->second == std::pair<void const*, size_t>{this, _statement})
				movable = false;
		});
		return movable;
	}
	void clear() { m_cache.clear(); }
	void barrier() { clear(); m_barrier = true; }
	/// A variable changes: words keyed through it are other words now.
	void assigned(awst::Expression const& _target)
	{
		std::set<std::string> vars;
		boundVars(_target, vars);
		if (vars.empty()) return;
		for (auto const& [once, names]: onceEvaluated().vars)
			if (std::ranges::any_of(names, [&](auto const& _name) { return vars.contains(_name); }))
				onceEvaluated().stale.insert(once);
		std::erase_if(m_cache, [&](auto const& _item) {
			return std::ranges::any_of(_item.first.vars, [&](auto const& _name) { return vars.contains(_name); });
		});
	}

	/// The word's value for a use here; null when it cannot be moved where it would go (the read is read again).
	std::shared_ptr<awst::Expression> reuse(Entry& _entry)
	{
		if (_entry.value) return _entry.value;
		if (_entry.write)
		{
			auto const access = *accessOf(*_entry.write);
			auto& slot = _entry.write->args[access.value].value;
			auto const loc = slot->sourceLocation;
			// a forwarded write value is pinned ahead of its statement, so its slot argument must not be first
			// evaluated there
			if (access.kind != Kind::Page && !dynamic_cast<awst::VarExpression const*>(slot.get())
				&& !dynamic_cast<awst::IntegerConstant const*>(slot.get()) && !dynamic_cast<awst::BytesConstant const*>(slot.get())
				&& !movableAhead(_entry.write->args[0].value, _entry.statement))
				return nullptr;
			// A far write's value is already the 32-byte word.
			_entry.value = pin(access.kind == Kind::Far ? awst::makeAsBiguint(slot, loc) : asWord(slot), _entry.statement, false);
			slot = access.kind == Kind::Far ? awst::makeAsBytes(_entry.value, loc) : _entry.value;
			m_pinned.insert(_entry.write);
		}
		else if (_entry.hoistable)
		{
			// a hoisted read goes ahead of its statement, so none of its arguments may be first evaluated there
			if (!movableAhead(*_entry.read, _entry.statement)) return nullptr;
			_entry.value = pin(*_entry.read, _entry.statement, true);
			*_entry.read = _entry.value;
		}
		else
		{
			// After a call in the same statement: shared within the statement only.
			_entry.value = awst::makeEvalOnce(*_entry.read, (*_entry.read)->sourceLocation);
			*_entry.read = _entry.value;
		}
		return _entry.value;
	}

	/// A read of the box that `_word` (or, unknown, any word) may share.
	void observed(std::optional<Word> const& _word)
	{
		for (auto& [other, entry]: m_cache)
			if (!_word || !_word->distinct(other)) entry.unread = false;
	}

	void read(std::shared_ptr<awst::Expression>& _slot)
	{
		auto const word = wordOf(static_cast<awst::SubroutineCallExpression const&>(*_slot), m_defs);
		if (word)
			if (auto it = m_cache.find(*word); it != m_cache.end())
			{
				if (!it->second.write || it->second.forward)
					if (auto value = reuse(it->second))
					{
						_slot = std::move(value);
						return;
					}
				// a constant write, read now: the box read is the cheaper carrier; or a value that cannot be moved
				m_cache.erase(it);
			}
		observed(word);
		if (!word || m_conditional) return;
		Entry entry;
		entry.statement = m_index;
		entry.read = &_slot;
		entry.hoistable = !m_barrier;
		m_cache[*word] = std::move(entry);
	}

	void write(awst::SubroutineCallExpression& _call)
	{
		auto const access = *accessOf(_call);
		auto const valueArg = access.value;
		// (A page key and position are pure; a far or slot word's slot is walked too.)
		if (access.kind == Kind::Page) walk(_call.args[valueArg].value);
		else for (auto& arg: _call.args) walk(arg.value);
		auto const word = wordOf(_call, m_defs);
		if (!word) return barrier();
		// The same box word may render differently (a key through a handle temp
		// against one spelled out): what the write may change leaves the cache.
		for (auto it = m_cache.begin(); it != m_cache.end();)
			it = (it->first < *word || *word < it->first) && !it->first.distinct(*word) ? m_cache.erase(it) : std::next(it);
		auto& entry = m_cache[*word];
		if (entry.write && entry.unread) m_dead.insert(entry.statement);
		entry = Entry{};
		entry.statement = m_index;
		entry.write = &_call;
		entry.forward = !foldable(*_call.args[valueArg].value, m_defs);
		entry.unread = true;
	}

	void walk(std::shared_ptr<awst::Expression>& _slot)
	{
		if (!_slot) return;
		auto& e = *_slot;
		if (auto* call = wordCall(e, false))
		{
			for (auto& arg: call->args) walk(arg.value);
			return read(_slot);
		}
		if (auto* call = dynamic_cast<awst::SubroutineCallExpression*>(&e))
		{
			for (auto& arg: call->args) walk(arg.value);
			if (reachesStorage(e)) barrier();
			return;
		}
		if (auto* intrinsic = dynamic_cast<awst::IntrinsicCall*>(&e))
		{
			for (auto& arg: intrinsic->stackArgs) walk(arg);
			if (reachesStorage(e)) barrier();
			return;
		}
		if (auto* submit = dynamic_cast<awst::SubmitInnerTransaction*>(&e))
		{
			for (auto& txn: submit->itxns) walk(txn);
			return barrier();
		}
		if (auto* conditional = dynamic_cast<awst::ConditionalExpression*>(&e))
		{
			walk(conditional->condition);
			++m_conditional;
			walk(conditional->trueExpr);
			walk(conditional->falseExpr);
			--m_conditional;
			return;
		}
		if (auto* boolean = dynamic_cast<awst::BooleanBinaryOperation*>(&e))
		{
			walk(boolean->left);
			++m_conditional;
			walk(boolean->right);
			--m_conditional;
			return;
		}
		if (auto* once = dynamic_cast<awst::SingleEvaluation*>(&e))
		{
			bool const firstHere = m_seen.insert(once).second;
			auto const holder = awst::makeExpressionStatement(once->source, once->sourceLocation);
			if (onceEvaluated().first.try_emplace(once, this, m_index).second)
			{
				auto& names = onceEvaluated().vars[once];
				awst::visitExpressions(*holder, [&](awst::Expression const& _node) {
					if (auto const* variable = dynamic_cast<awst::VarExpression const*>(&_node)) names.insert(variable->name);
				});
			}
			else if (firstHere)
			{
				// Another block walked it first. Sharing a value across blocks is fine (an external call's
				// result); a word access inside would be cached here as if it ran here: nothing cached here holds.
				bool access = false;
				awst::visitExpressions(*holder, [&](awst::Expression const& _node) { access |= accessOf(_node).has_value(); });
				if (access)
				{
					barrier();
					return;
				}
			}
			if (firstHere) walk(once->source);
			return;
		}
		if (auto* assign = dynamic_cast<awst::AssignmentExpression*>(&e))
		{
			assignment(assign->target, assign->value);
			m_barrier = true; // a later read must not hoist above the new binding
			return;
		}
		awst::forEachChildSlot(e, [&](std::shared_ptr<awst::Expression>& _child) { walk(_child); });
	}

	/// The value, then the target, then the binding's invalidations.
	void assignment(std::shared_ptr<awst::Expression>& _target, std::shared_ptr<awst::Expression>& _value)
	{
		walk(_value);
		walk(_target);
		assigned(*_target);
	}

	void statement(awst::Statement& _statement)
	{
		if (auto* expression = dynamic_cast<awst::ExpressionStatement*>(&_statement))
		{
			if (auto* call = expression->expr ? wordCall(*expression->expr, true) : nullptr) write(*call);
			else walk(expression->expr);
		}
		else if (auto* assign = dynamic_cast<awst::AssignmentStatement*>(&_statement))
			assignment(assign->target, assign->value);
		else if (auto* u64 = dynamic_cast<awst::UInt64AugmentedAssignment*>(&_statement))
			assignment(u64->target, u64->value);
		else if (auto* big = dynamic_cast<awst::BigUIntAugmentedAssignment*>(&_statement))
			assignment(big->target, big->value);
		else if (auto* ret = dynamic_cast<awst::ReturnStatement*>(&_statement))
		{
			walk(ret->value);
			clear();
		}
		else
		{
			// Control flow: walk the header, then each child block runs its own cache.
			if (auto* branch = dynamic_cast<awst::IfElse*>(&_statement)) walk(branch->condition);
			else if (auto* each = dynamic_cast<awst::ForInLoop*>(&_statement)) walk(each->sequence);
			else if (auto* choice = dynamic_cast<awst::Switch*>(&_statement)) walk(choice->value);
			clear();
			// A loop's condition runs again after every round of its body: it is walked with nothing cached and
			// caches nothing. The walk records the once-evaluated expressions it holds, as for any block.
			if (auto* loop = dynamic_cast<awst::WhileLoop*>(&_statement))
			{
				++m_conditional;
				walk(loop->condition);
				--m_conditional;
			}
			awst::forEachChildBlock(_statement, [&](awst::Block& _block, bool) { BlockCache(_block, m_defs).run(); });
		}
	}
};

} // namespace

void cacheStorageWords(std::vector<std::shared_ptr<awst::RootNode>>& _roots)
{
	checkDeclaredStorageFree(_roots);
	awst::forEachRootBody(_roots, [](awst::Block& _block, std::vector<awst::SubroutineArgument> const& _args, awst::Subroutine*) {
		SingleDefinitions const defs(_block, _args);
		onceEvaluated().reset();
		wordTemps().clear();
		BlockCache(_block, defs).run();
	});
}

} // namespace puyasol::builder
