#pragma once
/// @file SingleDefinitions.h
/// Variables of one AWST body with a single assignment, and what they hold.

#include "awst/Node.h"
#include "awst/StatementWalk.h"
#include "awst/Visit.h"

#include <libsolutil/Common.h>

#include <map>
#include <memory>
#include <optional>
#include <set>
#include <string>
#include <vector>

namespace puyasol::builder
{

/// Parameter name -> the shape every call site passes: a constant slot.
using ParamShapes = std::map<std::string, std::shared_ptr<awst::Expression>>;

/// Variables assigned exactly once in one body: a use reads that assignment's
/// value, so a constant bound to a temp keeps its shape.
/// In-place writes (field/index targets, mutable-argument write-back) don't count
/// as assignments: sound only for values that can't be mutated in place.
/// A parameter never assigned in the body holds its call sites' shape.
struct SingleDefinitions
{
	std::map<std::string, std::shared_ptr<awst::Expression>> value;
	std::set<std::string> excluded;
	std::set<std::string> params;

	void define(awst::Expression const* _target, std::shared_ptr<awst::Expression> _value)
	{
		if (auto const* tuple = dynamic_cast<awst::TupleExpression const*>(_target))
		{
			for (auto const& item: tuple->items) define(item.get(), nullptr);
			return;
		}
		auto const* var = dynamic_cast<awst::VarExpression const*>(_target);
		if (!var) return;
		if (params.contains(var->name)) excluded.insert(var->name);
		else if (!_value || value.contains(var->name)) excluded.insert(var->name);
		else value[var->name] = std::move(_value);
	}
	void scan(awst::Statement const* _statement)
	{
		if (!_statement) return;
		if (auto const* block = dynamic_cast<awst::Block const*>(_statement))
			for (auto const& statement: block->body) scan(statement.get());
		else if (auto const* assign = dynamic_cast<awst::AssignmentStatement const*>(_statement))
			define(assign->target.get(), assign->value);
		else if (auto const* u64 = dynamic_cast<awst::UInt64AugmentedAssignment const*>(_statement))
			define(u64->target.get(), nullptr);
		else if (auto const* big = dynamic_cast<awst::BigUIntAugmentedAssignment const*>(_statement))
			define(big->target.get(), nullptr);
		else
		{
			if (auto const* each = dynamic_cast<awst::ForInLoop const*>(_statement)) define(each->items.get(), nullptr);
			// Read-only walk; forEachChildBlock just takes a mutable statement.
			awst::forEachChildBlock(const_cast<awst::Statement&>(*_statement), [&](awst::Block& _block, bool) { scan(&_block); });
		}
	}
	SingleDefinitions(awst::Statement const& _body, std::vector<awst::SubroutineArgument> const& _params,
		ParamShapes const* _shapes = nullptr)
	{
		for (auto const& param: _params) params.insert(param.name);
		scan(&_body);
		awst::visitExpressions(_body, [&](awst::Expression const& _expression) {
			if (auto const* assign = dynamic_cast<awst::AssignmentExpression const*>(&_expression))
				define(assign->target.get(), nullptr);
		});
		if (_shapes)
			for (auto const& [name, shape]: *_shapes)
				if (!excluded.contains(name)) value[name] = shape;
	}
	/// Every variable in `_e` has a single assignment (or a call-site shape) or is a parameter the body never assigns.
	bool stable(std::shared_ptr<awst::Expression> const& _e) const
	{
		bool ok = true;
		auto const holder = awst::makeExpressionStatement(_e, _e->sourceLocation);
		awst::visitExpressions(*holder, [&](awst::Expression const& _node) {
			if (auto const* var = dynamic_cast<awst::VarExpression const*>(&_node))
				ok = ok && !excluded.contains(var->name)
					&& (value.contains(var->name) || params.contains(var->name));
		});
		return ok;
	}
	/// The value a single-assignment variable holds, through chains of such
	/// variables (a sequencing temp bound to a storage-reference local).
	std::shared_ptr<awst::Expression> of(awst::Expression const& _e) const
	{
		std::shared_ptr<awst::Expression> bound;
		auto const* e = &_e;
		for (int depth = 0; e && depth < 16; ++depth)
		{
			auto const* var = dynamic_cast<awst::VarExpression const*>(e);
			if (!var || excluded.contains(var->name)) break;
			auto it = value.find(var->name);
			if (it == value.end()) break;
			bound = it->second;
			e = bound.get();
		}
		return bound;
	}
};

/// The variable `_name` reads, through single-assignment copies (`t = v`) of variables
/// never reassigned: a copy of a reassigned `v` is its own snapshot, and a reassigned
/// variable is itself (its first assignment is not its value at every use).
inline std::string resolvedVariable(SingleDefinitions const& _defs, std::string _name)
{
	if (_defs.excluded.contains(_name)) return _name;
	for (int depth = 0; depth < 16; ++depth)
	{
		auto const it = _defs.value.find(_name);
		auto const* var = it == _defs.value.end() ? nullptr : dynamic_cast<awst::VarExpression const*>(it->second.get());
		if (!var || _defs.excluded.contains(var->name)) break;
		_name = var->name;
	}
	return _name;
}

/// The constant a biguint expression is: a constant, or `cast(itob(k))`.
inline std::optional<solidity::bigint> biguintConstant(awst::Expression const& _e)
{
	if (auto const* k = dynamic_cast<awst::IntegerConstant const*>(&_e)) return solidity::bigint(k->value);
	auto const* cast = dynamic_cast<awst::ReinterpretCast const*>(&_e);
	auto const* itob = cast ? dynamic_cast<awst::IntrinsicCall const*>(cast->expr.get()) : nullptr;
	auto const* k = itob && itob->opCode == "itob" && itob->stackArgs.size() == 1
		? dynamic_cast<awst::IntegerConstant const*>(itob->stackArgs[0].get()) : nullptr;
	return k ? std::optional(solidity::bigint(k->value)) : std::nullopt;
}

/// The value of a 256-bit expression built from constants only (`k // 32` naming a packed
/// lane's word, `k * n`), if it is one. `_itobLeaves`: `cast(itob(k))` counts as a constant too.
inline std::optional<solidity::bigint> foldedConstant(awst::Expression const& _e, bool _itobLeaves = true, int _depth = 0)
{
	if (auto const* c = dynamic_cast<awst::IntegerConstant const*>(&_e)) return solidity::bigint(c->value);
	if (auto const k = _itobLeaves ? biguintConstant(_e) : std::nullopt) return k;
	auto const* op = _depth < 8 ? dynamic_cast<awst::BigUIntBinaryOperation const*>(&_e) : nullptr;
	if (!op) return std::nullopt;
	auto const l = foldedConstant(*op->left, _itobLeaves, _depth + 1), r = foldedConstant(*op->right, _itobLeaves, _depth + 1);
	if (!l || !r) return std::nullopt;
	switch (op->op)
	{
	case awst::BigUIntBinaryOperator::Add: return *l + *r;
	case awst::BigUIntBinaryOperator::Mult: return *l * *r;
	case awst::BigUIntBinaryOperator::Sub: return *l >= *r ? std::optional(*l - *r) : std::nullopt;
	case awst::BigUIntBinaryOperator::FloorDiv: return *r != 0 ? std::optional(*l / *r) : std::nullopt;
	case awst::BigUIntBinaryOperator::Mod: return *r != 0 ? std::optional(*l % *r) : std::nullopt;
	default: return std::nullopt;
	}
}

/// `_e` under its reinterpret casts.
inline std::shared_ptr<awst::Expression> stripCasts(std::shared_ptr<awst::Expression> _e)
{
	while (auto const* cast = dynamic_cast<awst::ReinterpretCast const*>(_e.get())) _e = cast->expr;
	return _e;
}

} // namespace puyasol::builder
