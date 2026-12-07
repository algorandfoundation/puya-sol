/// @file StorageAccessSpecializer.cpp
/// Declared in PostPasses.h.

#include "builder/postpasses/PostPasses.h"
#include "builder/postpasses/SingleDefinitions.h"
#include "builder/storage/slot/SlotHandleAccess.h"
#include "builder/storage/slot/runtime/StorageRoutines.h"
#include "builder/storage/StorageLayout.h"
#include "awst/StatementWalk.h"
#include "awst/Visit.h"

#include <libsolutil/Numeric.h>

#include <algorithm>
#include <iterator>
#include <map>
#include <optional>
#include <set>
#include <string>
#include <utility>

namespace puyasol::builder
{
namespace
{
using solidity::bigint;

bigint const kWordScale = bigint(1) << 64;
bigint const kSlotSpace = bigint(1) << 256;
/// How far below 2^256 a far constant stays: each parameter it passes through can add a constant below 2^64
/// (a member's word), and fewer than 2^64 of them never wrap it into the declared region.
bigint const kFarHeadroom = kWordScale * kWordScale;

/// A 32-byte slot constant above the declared region (at or past kEvmDenseSlotLimit).
bool isFarConstant(awst::BytesConstant const& _c)
{
	return _c.value.size() == 32 && solidity::fromBigEndian<bigint>(_c.value) >= kEvmDenseSlotLimit;
}

/// A slot as the sum `constant + runtime terms`, in source order. A SingleEvaluation
/// node, or a single-assignment temp, bound to a sum stands for its parts when they
/// read the same values here.
struct SlotParts
{
	SingleDefinitions const& defs;
	bigint constant = 0;
	std::vector<std::shared_ptr<awst::Expression>> runtime{};

	static bool leaf(awst::Expression const& _e)
	{
		return dynamic_cast<awst::VarExpression const*>(&_e) || dynamic_cast<awst::IntegerConstant const*>(&_e)
			|| dynamic_cast<awst::SingleEvaluation const*>(&_e);
	}
	/// Repeating these parts at every access costs no more than reading the temp.
	bool cheap() const
	{
		return std::all_of(runtime.begin(), runtime.end(), [](auto const& _t) { return leaf(*_t); });
	}
	void collect(std::shared_ptr<awst::Expression> const& _e)
	{
		if (auto const* add = dynamic_cast<awst::BigUIntBinaryOperation const*>(_e.get());
			add && add->op == awst::BigUIntBinaryOperator::Add)
		{
			collect(add->left);
			collect(add->right);
			return;
		}
		// `_e` stands for `bound`: a single-assignment temp, or a SingleEvaluation
		// node (one evaluation, wherever it appears).
		auto const* once = dynamic_cast<awst::SingleEvaluation const*>(_e.get());
		auto const bound = once ? once->source : defs.of(*_e);
		if (auto const* sum = dynamic_cast<awst::BigUIntBinaryOperation const*>(bound.get());
			sum && sum->op == awst::BigUIntBinaryOperator::Add)
		{
			SlotParts parts{defs};
			parts.collect(bound);
			// The sum's parts stand in for a temp when they read the same values
			// here (no variable in it has a later assignment: `(arr[i], i) = ...`)
			// and for a SingleEvaluation node when repeating them is free; else
			// the node or temp itself is read.
			if (once ? parts.cheap() : defs.stable(bound))
			{
				collect(bound);
				return;
			}
		}
		auto const& value = bound ? bound : _e;
		if (auto const* c = dynamic_cast<awst::IntegerConstant const*>(value.get()))
			constant += bigint(c->value);
		else if (auto const k = foldedConstant(*value))
			constant += *k;
		else
			runtime.push_back(_e);
	}
};

/// The page helper call replacing a declared constant slot's access: its page
/// box name and the word's byte position (uint64).
struct Target
{
	std::shared_ptr<awst::Expression> key;
	std::shared_ptr<awst::Expression> at;
};

/// A helper call's target: its `__slot` argument, read through the temps it
/// came from, a constant in the declared region.
std::optional<Target> targetOfCall(awst::SubroutineCallExpression const& _call, SingleDefinitions const& _defs)
{
	SlotParts parts{_defs};
	parts.collect(_call.args[0].value);
	if (!parts.runtime.empty() || parts.constant >= kEvmDenseSlotLimit) return std::nullopt;
	auto const& loc = _call.sourceLocation;
	return Target{awst::makeBytesConstant(SlotHandleAccess::pageName(parts.constant), loc),
		awst::makeIntegerConstant(static_cast<uint64_t>((parts.constant % kEvmSlotsPerPage) * 32), loc)};
}

/// A storage-reference parameter's call-site shape: the constant slot passed.
std::shared_ptr<awst::Expression> argumentShape(std::shared_ptr<awst::Expression> const& _arg,
	SingleDefinitions const& _defs)
{
	auto const bound = _defs.of(*_arg);
	auto const& e = bound ? bound : _arg;
	auto const k = biguintConstant(*e);
	return k ? awst::makeIntegerConstant(k->str(), e->sourceLocation, awst::WType::biguintType()) : nullptr;
}

bool sameShape(awst::Expression const& _a, awst::Expression const& _b)
{
	auto const* x = dynamic_cast<awst::IntegerConstant const*>(&_a);
	auto const* y = dynamic_cast<awst::IntegerConstant const*>(&_b);
	return x && y && x->value == y->value;
}

/// A subroutine's biguint or bytes parameters every call site passes a hashed slot.
using FarParams = std::set<std::string>;

/// `_e` (through casts, a SingleEvaluation node and single-assignment temps) is a hash, or a far
/// parameter the body never assigns (`_param`: its value need not be 32 bytes long).
bool isFarBase(std::shared_ptr<awst::Expression> const& _e, SingleDefinitions const& _defs, FarParams const* _far, bool& _param)
{
	auto e = stripCasts(_e);
	if (auto const* once = dynamic_cast<awst::SingleEvaluation const*>(e.get())) e = stripCasts(once->source);
	if (dynamic_cast<awst::VarExpression const*>(e.get()))
		if (auto const bound = _defs.of(*e)) e = stripCasts(bound);
	if (auto const* var = dynamic_cast<awst::VarExpression const*>(e.get()))
	{
		_param = _far && _far->contains(var->name) && _defs.params.contains(var->name) && !_defs.excluded.contains(var->name);
		return _param;
	}
	if (!SlotHandleAccess::isHashedBase(*e)) return false;
	auto const* c = dynamic_cast<awst::BytesConstant const*>(e.get());
	return !c || isFarConstant(*c);
}

/// The uint64 `x` of an index term `cast(itob(x))`; else null.
std::shared_ptr<awst::Expression> indexOf(std::shared_ptr<awst::Expression> const& _term)
{
	auto const* cast = dynamic_cast<awst::ReinterpretCast const*>(_term.get());
	auto const* itob = cast ? dynamic_cast<awst::IntrinsicCall const*>(cast->expr.get()) : nullptr;
	return itob && itob->opCode == "itob" && itob->stackArgs.size() == 1 ? itob->stackArgs[0] : nullptr;
}

/// A slot as a far base (its first runtime term, or a far constant) plus a constant below
/// 2^64 or one uint64 index term (`cast(itob(x))`).
struct FarSlot
{
	std::shared_ptr<awst::Expression> base;
	bool param = false;
	bigint offset = 0;
	std::shared_ptr<awst::Expression> index; ///< uint64
};

std::optional<FarSlot> farSlot(std::shared_ptr<awst::Expression> const& _slot, SingleDefinitions const& _defs, FarParams const* _far)
{
	SlotParts parts{_defs};
	auto top = stripCasts(_slot);
	// Parts read from a temp's or a SingleEvaluation node's sum are evaluated again here: leaves only.
	bool const restated = dynamic_cast<awst::VarExpression const*>(top.get()) || dynamic_cast<awst::SingleEvaluation const*>(top.get());
	if (auto const* once = dynamic_cast<awst::SingleEvaluation const*>(top.get())) top = stripCasts(once->source);
	parts.collect(top);
	if (parts.runtime.empty() || parts.runtime.size() > 2) return std::nullopt;
	// A far constant base (a declared array's data region: its slot's hash, folded) plus one
	// index term; below 2^256 - kFarHeadroom, neither an index nor the members a parameter given
	// the sum adds wrap it into the declared region.
	std::shared_ptr<awst::Expression> constantBase;
	if (parts.runtime.size() == 1 && parts.constant >= kEvmDenseSlotLimit && indexOf(parts.runtime[0]))
	{
		if (parts.constant >= kSlotSpace - kFarHeadroom) return std::nullopt;
		constantBase = awst::makeBytesConstant(solidity::toCompactBigEndian(parts.constant, 32), top->sourceLocation);
	}
	else if (parts.constant >= kWordScale)
		return std::nullopt;
	// (Leaves holding the same value wherever they are read: single assignments, unassigned parameters.)
	if (restated && !std::all_of(parts.runtime.begin(), parts.runtime.end(), [&](auto const& _t) {
			auto const t = stripCasts(_t);
			auto const* itob = dynamic_cast<awst::IntrinsicCall const*>(t.get());
			return (SlotParts::leaf(*t) || (itob && itob->opCode == "itob" && SlotParts::leaf(*itob->stackArgs[0])))
				&& _defs.stable(t);
		}))
		return std::nullopt;
	FarSlot slot{constantBase ? constantBase : parts.runtime[0], false, constantBase ? 0 : parts.constant, nullptr};
	if (constantBase || parts.runtime.size() == 2)
	{
		if (slot.offset != 0) return std::nullopt;
		slot.index = indexOf(parts.runtime[constantBase ? 0 : 1]);
		if (!slot.index) return std::nullopt;
	}
	if (!constantBase && !isFarBase(slot.base, _defs, _far, slot.param)) return std::nullopt;
	return slot;
}

/// A value above the declared region that a parameter may take: a far slot, or a constant there far enough
/// below 2^256 that the parameter's member offsets never wrap it into the declared region (kFarHeadroom).
bool isFarValue(std::shared_ptr<awst::Expression> const& _e, SingleDefinitions const& _defs, FarParams const* _far)
{
	auto e = stripCasts(_e);
	if (dynamic_cast<awst::VarExpression const*>(e.get()))
		if (auto const bound = _defs.of(*e); bound && dynamic_cast<awst::IntegerConstant const*>(stripCasts(bound).get()))
			e = stripCasts(bound);
	if (auto const* k = dynamic_cast<awst::IntegerConstant const*>(e.get()))
		return bigint(k->value) >= kEvmDenseSlotLimit && bigint(k->value) < kSlotSpace - kFarHeadroom;
	return farSlot(_e, _defs, _far).has_value();
}

/// The 32 bytes of a word access's slot when it is a hash (a mapping entry's or
/// a data region's first word, possibly through a single-assignment temp) or a
/// constant above the declared region. Else null.
std::shared_ptr<awst::Expression> farWord(awst::SubroutineCallExpression const& _call, SingleDefinitions const& _defs,
	FarParams const* _far)
{
	auto const& slot = _call.args[0].value;
	auto source = stripCasts(slot);
	if (auto const* once = dynamic_cast<awst::SingleEvaluation const*>(source.get())) source = stripCasts(once->source);
	else if (dynamic_cast<awst::VarExpression const*>(source.get()))
		if (auto const bound = _defs.of(*source)) source = stripCasts(bound);
	// A constant slot above the declared region (EIP-1967, ERC-7201 roots; a declared array's
	// data word at a constant index), through the constant arithmetic it is built from.
	if (auto const value = foldedConstant(*source))
	{
		if (*value < kEvmDenseSlotLimit || *value >= kSlotSpace) return nullptr;
		return awst::makeBytesConstant(solidity::toCompactBigEndian(*value, 32), _call.sourceLocation);
	}
	if (SlotHandleAccess::isHashedBase(*source))
	{
		if (auto const* c = dynamic_cast<awst::BytesConstant const*>(source.get()); c && !isFarConstant(*c))
			return nullptr;
		return awst::makeAsBytes(slot, _call.sourceLocation);
	}
	// A far base plus a constant below 2^64 (a struct field, `+ 0`): __far_at's uint64 sum.
	auto const far = farSlot(slot, _defs, _far);
	if (!far)
	{
		// A single-assignment temp (or SingleEvaluation node) holding such a sum whose parts cannot
		// be restated (the hash itself): the temp's value is the whole slot, its 32 bytes the word.
		if (source != stripCasts(slot) && farSlot(source, _defs, _far)) return awst::makeWord32(slot, _call.sourceLocation);
		return nullptr;
	}
	auto const& loc = _call.sourceLocation;
	auto base = far->param ? awst::makeWord32(far->base, loc) : awst::makeAsBytes(far->base, loc);
	if (far->offset == 0 && !far->index) return base;
	return awst::makeSubroutineCall(awst::SubroutineID{storageRoutineId(StorageRoutine::FarAt)},
		awst::WType::bytesType(), loc,
		{{"__b", std::move(base)}, {"__k", far->index ? far->index : awst::makeIntegerConstant(far->offset.str(), loc)}});
}

/// One run of the pass over a program's roots: what the calls show of every body, then the rewrite.
struct WordAccessSpecializer
{
	using Parameters = std::vector<awst::SubroutineArgument>;

	std::vector<std::shared_ptr<awst::RootNode>>& roots;
	/// The bodies every call of which the program shows, by key: a subroutine (its id), and a contract method that no
	/// route reaches and no other kind of call names, called by its member name at least once (a free or library
	/// function, an internal function).
	std::map<std::string, Parameters const*> callables{};
	/// Storage-reference parameters of those bodies (library `T storage self`): the constant slot every call passes.
	std::map<std::string, ParamShapes> shapes{};
	/// Each body's far parameters, and the visited body's.
	std::map<std::string, FarParams> farParams{};
	FarParams const* currentFar = nullptr;

	static std::string methodKey(std::string const& _cref, std::string const& _member)
	{
		return "\x01" + _cref + "\x01" + _member;
	}
	static std::string calleeOf(awst::SubroutineCallExpression const& _call, std::string const& _cref)
	{
		if (auto const* id = std::get_if<awst::SubroutineID>(&_call.target)) return id->target;
		if (auto const* member = std::get_if<awst::InstanceMethodTarget>(&_call.target))
			return methodKey(_cref, member->memberName);
		return std::string();
	}
	FarParams const* farOf(std::string const& _key) const
	{
		auto const it = farParams.find(_key);
		return it == farParams.end() ? nullptr : &it->second;
	}

	/// Each body with its key ("" for a program's own body or a method outside the set) and its contract.
	template <typename Visit>
	void forEachBody(Visit&& _visit)
	{
		for (auto const& root: roots)
			if (auto* sub = dynamic_cast<awst::Subroutine*>(root.get()))
			{
				if (sub->body) _visit(*sub->body, sub->args, sub->id, std::string(), sub);
			}
			else if (auto* app = dynamic_cast<awst::Contract*>(root.get()))
			{
				for (auto* program: {&app->approvalProgram, &app->clearProgram})
					if (program->body) _visit(*program->body, program->args, std::string(), app->id, nullptr);
				for (auto& method: app->methods)
					if (method.body) _visit(*method.body, method.args, methodKey(app->id, method.memberName), app->id, nullptr);
			}
			else if (auto* lsig = dynamic_cast<awst::LogicSignature*>(root.get()); lsig && lsig->program && lsig->program->body)
				_visit(*lsig->program->body, lsig->program->args, std::string(), std::string(), nullptr);
	}

	/// Every call of a key in every body takes (its callee's key), with the body's single definitions under its
	/// parameters' call-site shapes.
	template <typename Visit>
	void forEachCall(Visit&& _visit)
	{
		forEachBody([&](awst::Block& _body, Parameters const& _args, std::string const& _key,
			std::string const& _cref, awst::Subroutine*) {
			auto const known = shapes.find(_key);
			SingleDefinitions const bodyDefs(_body, _args, known == shapes.end() ? nullptr : &known->second);
			currentFar = farOf(_key);
			awst::visitExpressions(std::as_const(_body), [&](awst::Expression const& _expression) {
				auto const* call = dynamic_cast<awst::SubroutineCallExpression const*>(&_expression);
				if (auto const callee = call ? calleeOf(*call, _cref) : std::string(); !callee.empty())
					_visit(*call, callee, bodyDefs);
			});
		});
	}

	/// Fills `callables`. False when the program has no page helpers: there is nothing to specialize.
	bool collectCallables()
	{
		bool hasPageHelpers = false;
		for (auto const& root: roots)
			if (auto const* sub = dynamic_cast<awst::Subroutine const*>(root.get()); sub && sub->body)
			{
				callables.emplace(sub->id, &sub->args);
				hasPageHelpers |= storageRoutineOf(sub->id) == StorageRoutine::PageRead;
			}
		if (!hasPageHelpers) return false;
		std::set<std::string> called, named;
		forEachBody([&](awst::Block& _body, auto const&, std::string const&, std::string const& _cref, awst::Subroutine*) {
			awst::visitExpressions(std::as_const(_body), [&](awst::Expression const& _expression) {
				auto const* call = dynamic_cast<awst::SubroutineCallExpression const*>(&_expression);
				if (!call) return;
				if (std::holds_alternative<awst::InstanceMethodTarget>(call->target)) called.insert(calleeOf(*call, _cref));
				else if (auto const* super = std::get_if<awst::InstanceSuperMethodTarget>(&call->target))
					named.insert(methodKey(_cref, super->memberName));
				else if (auto const* other = std::get_if<awst::ContractMethodTarget>(&call->target))
					named.insert(methodKey(other->cref, other->memberName));
			});
		});
		for (auto const& root: roots)
			if (auto const* app = dynamic_cast<awst::Contract const*>(root.get()))
				for (auto const& method: app->methods)
					if (auto const key = methodKey(app->id, method.memberName);
						method.body && !method.arc4MethodConfig && called.contains(key) && !named.contains(key))
						callables.emplace(key, &method.args);
		return true;
	}

	/// The shapes: a fixpoint from "unknown" upwards, as a caller's own parameters may carry the shape.
	void solveShapes()
	{
		for (int round = 0; round < 8; ++round)
		{
			// Per parameter: its shape so far, or nullptr once two sites disagree.
			std::map<std::string, std::map<std::string, std::shared_ptr<awst::Expression>>> seen;
			forEachCall([&](awst::SubroutineCallExpression const& _call, std::string const& _id,
				SingleDefinitions const& _defs) {
				auto const callee = callables.find(_id);
				if (callee == callables.end()) return;
				auto const& args = *callee->second;
				auto& sites = seen[_id];
				for (size_t i = 0; i < _call.args.size() && i < args.size(); ++i)
				{
					auto const& name = _call.args[i].name.value_or(args[i].name);
					auto shape = args[i].wtype == awst::WType::biguintType() ? argumentShape(_call.args[i].value, _defs) : nullptr;
					auto [it, fresh] = sites.try_emplace(name, shape);
					if (!fresh && it->second && (!shape || !sameShape(*it->second, *shape)))
						it->second = nullptr;
				}
			});
			std::map<std::string, ParamShapes> next;
			for (auto const& [callee, params]: seen)
				for (auto const& [name, shape]: params)
					if (shape) next[callee][name] = shape;
			bool const stable = next.size() == shapes.size() && std::equal(next.begin(), next.end(), shapes.begin(),
				[](auto const& _a, auto const& _b) { return _a.first == _b.first && _a.second.size() == _b.second.size(); });
			shapes = std::move(next);
			if (stable) break;
		}
	}

	/// The biguint and bytes parameters every call site passes a far slot, from all of them
	/// down (a parameter the body assigns, or one a site passes anything else, drops out).
	void solveFarParams()
	{
		for (auto const& [key, args]: callables)
			for (auto const& arg: *args)
				if (arg.wtype == awst::WType::biguintType() || arg.wtype == awst::WType::bytesType())
					farParams[key].insert(arg.name);
		bool changed = true;
		for (int round = 0; changed && round < 64; ++round)
		{
			changed = false;
			forEachBody([&](awst::Block& _body, Parameters const& _args, std::string const& _key,
				std::string const& _cref, awst::Subroutine*) {
				SingleDefinitions const bodyDefs(_body, _args);
				FarParams* mine = nullptr;
				if (!_key.empty())
					if (auto it = farParams.find(_key); it != farParams.end())
					{
						mine = &it->second;
						for (auto name = mine->begin(); name != mine->end();)
							if (bodyDefs.excluded.contains(*name)) { name = mine->erase(name); changed = true; }
							else ++name;
					}
				awst::visitExpressions(std::as_const(_body), [&](awst::Expression const& _expression) {
					auto const* call = dynamic_cast<awst::SubroutineCallExpression const*>(&_expression);
					auto const key = call ? calleeOf(*call, _cref) : std::string();
					auto const callee = callables.find(key);
					auto const params = farParams.find(key);
					if (callee == callables.end() || params == farParams.end()) return;
					auto const& args = *callee->second;
					for (size_t i = 0; i < call->args.size() && i < args.size(); ++i)
					{
						auto const& name = call->args[i].name.value_or(args[i].name);
						if (params->second.contains(name) && !isFarValue(call->args[i].value, bodyDefs, mine))
						{
							params->second.erase(name);
							changed = true;
						}
					}
				});
			});
		}
		if (changed) farParams.clear();
	}

	/// A bytes codec call's keyed target: a constant header slot with the data base folded.
	static std::optional<Target> bytesTarget(awst::SubroutineCallExpression const& _call, SingleDefinitions const& _defs)
	{
		auto const* base = _call.args.size() > 1 && _call.args[1].name == kBytesBaseParam
			? dynamic_cast<awst::BytesConstant const*>(_call.args[1].value.get()) : nullptr;
		bool const baseFolded = _call.args.size() <= 1 || _call.args[1].name != kBytesBaseParam
			|| (base && base->value.size() == 32);
		return baseFolded ? targetOfCall(_call, _defs) : std::nullopt;
	}
	static bool isBytesRoutine(std::optional<StorageRoutine> _routine)
	{
		return _routine && storageRoutineInfo(*_routine).family == StorageRoutineFamily::Bytes;
	}
	/// The bytes codec switches flavour only when every call in the program qualifies: a program that keeps the slot
	/// form anywhere keeps its generic methods, and a keyed method beside them only adds code.
	bool allBytesCallsKeyed()
	{
		bool allKeyed = true;
		forEachCall([&](awst::SubroutineCallExpression const& _call, std::string const& _id,
			SingleDefinitions const& _defs) {
			if (isBytesRoutine(storageRoutineOf(_id))) allKeyed = allKeyed && bytesTarget(_call, _defs).has_value();
		});
		return allKeyed;
	}
	/// A struct span (`__storage_read_span(slot, n)` / `__storage_write_span(slot, buf)`)
	/// at a constant declared position whose words share one page takes the page
	/// span helpers.
	static std::optional<Target> spanTarget(awst::SubroutineCallExpression const& _call, bool _read,
		SingleDefinitions const& _defs)
	{
		if (_call.args.size() != 2) return std::nullopt;
		std::optional<long long> words;
		if (_read)
		{
			if (auto const count = awst::uint64Literal(_call.args[1].value.get()); count && *count < 100000)
				words = static_cast<long long>(*count);
		}
		else if (auto const width = awst::staticByteWidth(*_call.args[1].value); width && *width % 32 == 0)
			words = *width / 32;
		auto target = words ? targetOfCall(_call, _defs) : std::nullopt;
		if (!target) return std::nullopt;
		auto const at = awst::uint64Literal(target->at.get());
		if (!at || *at / 32 + static_cast<uint64_t>(*words) > kEvmSlotsPerPage) return std::nullopt;
		return target;
	}
	/// A target's page location as the leading call arguments: (__key, __at).
	static std::vector<awst::CallArg> keyedArgs(Target& _target)
	{
		return std::vector<awst::CallArg>{{"__key", std::move(_target.key)}, {"__at", std::move(_target.at)}};
	}
	/// The word methods themselves are not rewritten; the codecs above them are.
	static bool isWordMethod(awst::Subroutine const& _sub)
	{
		auto const routine = storageRoutineOf(_sub.id);
		return routine && storageRoutineInfo(*routine).family == StorageRoutineFamily::Word;
	}

	/// One storage call of the visited body, taken to its page or far form where its slot allows.
	void rewrite(awst::Expression& _expression, SingleDefinitions const& _defs, bool _bytesAllKeyed) const
	{
		auto* call = dynamic_cast<awst::SubroutineCallExpression*>(&_expression);
		if (!call || call->args.empty()) return;
		auto* id = std::get_if<awst::SubroutineID>(&call->target);
		auto const routine = id ? storageRoutineOf(id->target) : std::nullopt;
		if (!routine) return;
		if (isBytesRoutine(routine))
		{
			if (!_bytesAllKeyed) return;
			auto target = bytesTarget(*call, _defs);
			auto args = keyedArgs(*target);
			args.insert(args.end(), std::make_move_iterator(std::next(call->args.begin())),
				std::make_move_iterator(call->args.end()));
			call->args = std::move(args);
			id->target = storageRoutineId(*routine, /*_keyed=*/true);
			return;
		}
		bool const isRead = storageRoutineInfo(*routine).storage == StorageUse::Reads;
		if (*routine == StorageRoutine::StorageReadSpan || *routine == StorageRoutine::StorageWriteSpan)
		{
			auto target = spanTarget(*call, isRead, _defs);
			if (!target) return;
			auto args = keyedArgs(*target);
			args.push_back(std::move(call->args[1]));
			call->args = std::move(args);
			id->target = storageRoutineId(isRead ? StorageRoutine::PageReadSpan : StorageRoutine::PageWriteSpan);
			return;
		}
		if (*routine != StorageRoutine::StorageRead && *routine != StorageRoutine::StorageWrite) return;
		// A hashed slot: its page directly, without the declared test.
		if (auto word = farWord(*call, _defs, currentFar))
		{
			std::vector<awst::CallArg> args{{"__w", std::move(word)}};
			if (!isRead)
				args.push_back({"__buf", awst::makeFittingWord32(std::move(call->args[1].value), call->sourceLocation)});
			id->target = storageRoutineId(isRead ? StorageRoutine::FarRead : StorageRoutine::FarWrite);
			call->args = std::move(args);
			return;
		}
		// A declared constant slot: its page box and position.
		auto target = targetOfCall(*call, _defs);
		if (!target) return;
		auto args = keyedArgs(*target);
		if (!isRead) args.push_back(std::move(call->args[1]));
		id->target = storageRoutineId(isRead ? StorageRoutine::PageRead : StorageRoutine::PageWrite);
		call->args = std::move(args);
	}

	/// The storage calls of every body but the word methods' own, rewritten.
	void rewriteBodies()
	{
		bool const bytesAllKeyed = allBytesCallsKeyed();
		forEachBody([&](awst::Block& _body, Parameters const& _params, std::string const& _key, std::string const&,
			awst::Subroutine* _sub) {
			currentFar = farOf(_key);
			if (_sub && isWordMethod(*_sub)) return;
			auto const shape = shapes.find(_key);
			SingleDefinitions const bodyDefs(_body, _params, shape == shapes.end() ? nullptr : &shape->second);
			awst::visitExpressions(_body, [&](awst::Expression& _expression) {
				rewrite(_expression, bodyDefs, bytesAllKeyed);
			});
		});
	}
};

} // namespace

void specializeStorageWordAccess(std::vector<std::shared_ptr<awst::RootNode>>& _roots)
{
	WordAccessSpecializer pass{_roots};
	if (!pass.collectCallables()) return;
	pass.solveShapes();
	pass.solveFarParams();
	pass.rewriteBodies();
}

} // namespace puyasol::builder
