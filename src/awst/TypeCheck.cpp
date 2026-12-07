#include "awst/TypeCheck.h"

#include "awst/Visit.h"

#include <algorithm>
#include <map>
#include <optional>
#include <set>

namespace puyasol::awst
{
namespace
{

/// A type for a message: a tuple with its items and field names, which its name ("tuple") does not show.
std::string nameOf(WType const* _type)
{
	if (!_type) return "no type";
	auto const* tuple = dynamic_cast<WTuple const*>(_type);
	if (!tuple) return _type->name();
	std::string text = _type->name() + "(";
	for (size_t i = 0; i < tuple->types().size(); ++i)
		text += (i ? ", " : "") + (tuple->names() && i < tuple->names()->size() ? (*tuple->names())[i] + ": " : "")
			+ nameOf(tuple->types()[i]);
	return text + ")";
}

bool same(WType const* _lhs, WType const* _rhs)
{
	return _lhs && _rhs && (_lhs == _rhs || structurallyEquivalent(_lhs, _rhs));
}

/// Puya's own type equality (wtypes.py WTuple.__eq__): `same`, except that two tuples compare their items this way,
/// their item names only when both have them, and never their own names.
bool sameInPuya(WType const* _lhs, WType const* _rhs)
{
	auto const* lhs = dynamic_cast<WTuple const*>(_lhs);
	auto const* rhs = dynamic_cast<WTuple const*>(_rhs);
	if (!lhs || !rhs) return same(_lhs, _rhs);
	return std::equal(lhs->types().begin(), lhs->types().end(), rhs->types().begin(), rhs->types().end(), sameInPuya)
		&& (!lhs->names() || !rhs->names() || *lhs->names() == *rhs->names());
}

template<class T>
T const* typeAs(WType const* _type) { return dynamic_cast<T const*>(_type); }

/// The callee of a call: its name for messages, its parameters and result.
struct Callee
{
	std::string name;
	std::vector<SubroutineArgument> const* parameters = nullptr;
	WType const* result = nullptr;
};

struct Checker
{
	std::map<std::string, Subroutine const*> subroutines;
	std::vector<TypeMismatch> found;
	/// The generated locals of the body being checked: the identity each name was made for.
	std::map<std::string, unsigned long long> locals;
	/// The variables of the body being checked, its parameters first: the type each name was first used at.
	std::map<std::string, WType const*> variableTypes;

	/// A generated local is made once (awst::Local): two of one function with one name would hold each other's
	/// values.
	void local(VarExpression const& _reference)
	{
		if (!_reference.identity) return;
		auto const [known, fresh] = locals.emplace(_reference.name, _reference.identity);
		if (!fresh && known->second != _reference.identity)
			report("two generated locals of one function are named '" + _reference.name + "'", _reference.sourceLocation);
	}

	/// Puya keeps one variable per name in a function and reads it at each reader's type, so every use of a name
	/// has the type of the first (a parameter's, for a parameter).
	void variable(VarExpression const& _reference)
	{
		auto const [first, added] = variableTypes.emplace(_reference.name, _reference.wtype);
		if (!added && !same(first->second, _reference.wtype))
			report("variable '" + _reference.name + "' is used as " + nameOf(_reference.wtype) + " and as "
				+ nameOf(first->second) + " in one function", _reference.sourceLocation);
	}

	void report(std::string _message, SourceLocation const& _location)
	{
		found.push_back({std::move(_message), _location});
	}

	/// Puya's Contract.resolve_contract_method: the first method named `_name` along the resolution order,
	/// from `_start` on (after it, when `_skip`).
	static ContractMethod const* method(Contract const& _contract, std::string const& _name,
		std::string const* _start = nullptr, bool _skip = false)
	{
		std::vector<std::string> order{_contract.id};
		order.insert(order.end(), _contract.methodResolutionOrder.begin(), _contract.methodResolutionOrder.end());
		size_t first = 0;
		if (_start)
		{
			while (first < order.size() && order[first] != *_start) ++first;
			if (first == order.size()) return nullptr;
		}
		if (_skip) ++first;
		for (size_t i = first; i < order.size(); ++i)
			for (auto const& candidate: _contract.methods)
				if (candidate.memberName == _name && candidate.cref == order[i]) return &candidate;
		return nullptr;
	}

	std::optional<Callee> resolve(SubroutineCallExpression const& _call, Contract const* _contract,
		ContractMethod const* _caller)
	{
		if (auto const* id = std::get_if<SubroutineID>(&_call.target))
		{
			// An unresolved root id is validateAwstRoots's to report.
			auto const it = subroutines.find(id->target);
			if (it == subroutines.end()) return std::nullopt;
			return Callee{it->second->name.empty() ? it->second->id : it->second->name, &it->second->args,
				it->second->returnType};
		}
		ContractMethod const* target = nullptr;
		std::string name;
		if (auto const* instance = std::get_if<InstanceMethodTarget>(&_call.target))
		{
			name = instance->memberName;
			if (_contract) target = method(*_contract, name);
		}
		else if (auto const* super = std::get_if<InstanceSuperMethodTarget>(&_call.target))
		{
			name = super->memberName;
			if (_contract && _caller) target = method(*_contract, name, &_caller->cref, /*_skip=*/true);
		}
		else if (auto const* fixed = std::get_if<ContractMethodTarget>(&_call.target))
		{
			name = fixed->cref + "." + fixed->memberName;
			if (_contract) target = method(*_contract, fixed->memberName, &fixed->cref);
		}
		if (!target)
		{
			report("call of method '" + name + "' resolves to no method" + (_contract ? " of " + _contract->name : ""),
				_call.sourceLocation);
			return std::nullopt;
		}
		return Callee{target->memberName, &target->args, target->returnType};
	}

	/// Arguments to parameters as Puya's `_ArgLookup` pairs them: a named argument by its name, an unnamed
	/// one by its position.
	void call(SubroutineCallExpression const& _call, Contract const* _contract, ContractMethod const* _caller)
	{
		auto const callee = resolve(_call, _contract, _caller);
		if (!callee) return;
		auto const where = "call of '" + callee->name + "'";
		std::set<size_t> used;
		auto const& parameters = *callee->parameters;
		for (size_t index = 0; index < parameters.size(); ++index)
		{
			auto const& parameter = parameters[index];
			std::optional<size_t> argument;
			for (size_t i = 0; i < _call.args.size() && !argument; ++i)
				if (_call.args[i].name && *_call.args[i].name == parameter.name && !used.count(i)) argument = i;
			if (!argument && index < _call.args.size() && !_call.args[index].name && !used.count(index))
				argument = index;
			if (!argument)
			{
				report(where + " passes no argument for parameter '" + parameter.name + "'", _call.sourceLocation);
				continue;
			}
			used.insert(*argument);
			auto const& value = _call.args[*argument].value;
			if (!value || !same(value->wtype, parameter.wtype))
				report(where + ": argument '" + parameter.name + "' is " + nameOf(value ? value->wtype : nullptr)
					+ ", the callee declares " + nameOf(parameter.wtype),
					value ? value->sourceLocation : _call.sourceLocation);
		}
		for (size_t i = 0; i < _call.args.size(); ++i)
			if (!used.count(i))
				report(where + ": argument " + std::to_string(i + 1)
					+ (_call.args[i].name ? " ('" + *_call.args[i].name + "')" : "") + " matches no parameter of the callee",
					_call.sourceLocation);
		if (!same(_call.wtype, callee->result))
			report(where + " is typed " + nameOf(_call.wtype) + ", the callee returns " + nameOf(callee->result),
				_call.sourceLocation);
	}

	void stated(Expression const& _node, WType const* _derived, char const* _rule)
	{
		if (_derived && !same(_node.wtype, _derived))
			report(_node.nodeType() + " is typed " + nameOf(_node.wtype) + ", the backend derives "
				+ nameOf(_derived) + " (" + _rule + ")", _node.sourceLocation);
	}

	/// The nodes whose `wtype` Puya computes itself (nodes.py: `init=False` or a fixed default).
	void derived(Expression const& _node)
	{
		auto const typeOf = [](std::shared_ptr<Expression> const& _e) { return _e ? _e->wtype : nullptr; };
		if (auto const* item = dynamic_cast<TupleItemExpression const*>(&_node))
		{
			auto const* base = typeOf(item->base);
			std::vector<WType const*> const* types = nullptr;
			if (auto const* tuple = typeAs<WTuple>(base)) types = &tuple->types();
			else if (auto const* arc4 = typeAs<ARC4Tuple>(base)) types = &arc4->types();
			if (!types || item->index < 0 || static_cast<size_t>(item->index) >= types->size())
				report("TupleItemExpression " + std::to_string(item->index) + " of " + nameOf(base), _node.sourceLocation);
			else
				stated(_node, (*types)[static_cast<size_t>(item->index)], "the tuple's item type");
		}
		else if (auto const* field = dynamic_cast<FieldExpression const*>(&_node))
		{
			auto const* base = typeOf(field->base);
			WType const* member = nullptr;
			if (auto const* structure = typeAs<ARC4Struct>(base))
			{
				for (auto const& [name, type]: structure->fields())
					if (name == field->name) member = type;
			}
			else if (auto const* tuple = typeAs<WTuple>(base); tuple && tuple->names())
				for (size_t i = 0; i < tuple->names()->size() && i < tuple->types().size(); ++i)
					if ((*tuple->names())[i] == field->name) member = tuple->types()[i];
			if (!member) report("FieldExpression '" + field->name + "' of " + nameOf(base), _node.sourceLocation);
			else stated(_node, member, "the field's type");
		}
		else if (auto const* once = dynamic_cast<SingleEvaluation const*>(&_node))
			stated(_node, typeOf(once->source), "its source's type");
		else if (auto const* conditional = dynamic_cast<ConditionalExpression const*>(&_node))
		{
			// Puya derives the type from the branches only when it is not given, and the serializer gives it.
			stated(_node, typeOf(conditional->trueExpr), "its true branch's type");
			stated(_node, typeOf(conditional->falseExpr), "its false branch's type");
		}
		else if (auto const* assignment = dynamic_cast<AssignmentExpression const*>(&_node))
			stated(_node, typeOf(assignment->target), "its target's type");
		else if (auto const* comma = dynamic_cast<CommaExpression const*>(&_node))
			stated(_node, comma->expressions.empty() ? nullptr : typeOf(comma->expressions.back()),
				"its last expression's type");
		else if (auto const* maybe = dynamic_cast<CheckedMaybe const*>(&_node))
		{
			auto const* tuple = typeAs<WTuple>(typeOf(maybe->expr));
			if (!tuple || tuple->types().size() != 2 || tuple->types()[1] != WType::boolType())
				report("CheckedMaybe of " + nameOf(typeOf(maybe->expr)), _node.sourceLocation);
			else
				stated(_node, tuple->types()[0], "the value of (value, exists)");
		}
		else if (auto const* submit = dynamic_cast<SubmitInnerTransaction const*>(&_node))
		{
			if (auto const* type = submittedTypeOf(submit->itxns)) stated(_node, type, "the submitted transactions");
			else report("SubmitInnerTransaction of an operand that is not inner-transaction fields", _node.sourceLocation);
		}
		else if (auto const* pop = dynamic_cast<ArrayPop const*>(&_node))
			stated(_node, arrayElementType(typeOf(pop->base)), "the array's element type");
		else if (auto const* concat = dynamic_cast<ArrayConcat const*>(&_node))
			stated(_node, typeOf(concat->left), "its left operand's type");
		else if (auto const* invert = dynamic_cast<BytesUnaryOperation const*>(&_node))
			stated(_node, typeOf(invert->expr), "its operand's type");
		else if (auto const* get = dynamic_cast<StateGet const*>(&_node))
			stated(_node, typeOf(get->field), "the state's type");
		else if (auto const* getEx = dynamic_cast<StateGetEx const*>(&_node))
		{
			auto const* tuple = typeAs<WTuple>(_node.wtype);
			if (!tuple || tuple->types().size() != 2 || !same(tuple->types()[0], typeOf(getEx->field))
				|| tuple->types()[1] != WType::boolType())
				report("StateGetEx is typed " + nameOf(_node.wtype) + ", the backend derives (" + nameOf(typeOf(getEx->field))
					+ ", bool)", _node.sourceLocation);
		}
		else if (dynamic_cast<AssertExpression const*>(&_node) || dynamic_cast<VoidConstant const*>(&_node)
			|| dynamic_cast<Emit const*>(&_node))
			stated(_node, WType::voidType(), "always void");
		else if (dynamic_cast<NumericComparisonExpression const*>(&_node)
			|| dynamic_cast<BytesComparisonExpression const*>(&_node) || dynamic_cast<BooleanBinaryOperation const*>(&_node)
			|| dynamic_cast<Not const*>(&_node) || dynamic_cast<StateExists const*>(&_node)
			|| dynamic_cast<ARC4Router const*>(&_node))
			stated(_node, WType::boolType(), "always bool");
		else if (dynamic_cast<UInt64BinaryOperation const*>(&_node) || dynamic_cast<ArrayLength const*>(&_node))
			stated(_node, WType::uint64Type(), "always uint64");
		else if (dynamic_cast<BigUIntBinaryOperation const*>(&_node))
			stated(_node, WType::biguintType(), "always biguint");
	}

	/// Each return of a body against the callable's declared `_result`: Puya compares only their stack types. A
	/// tuple built for a function with named results is typed without the names, which Puya's equality allows.
	void returns(Block const& _block, WType const* _result)
	{
		for (auto const& statement: _block.body)
		{
			if (!statement) continue;
			auto const* returned = dynamic_cast<ReturnStatement const*>(statement.get());
			if (!returned)
				forEachChildBlock(*statement, [&](Block& _child, bool) { returns(_child, _result); });
			else if (returned->value ? !sameInPuya(returned->value->wtype, _result) : !same(_result, WType::voidType()))
				report("return of " + (returned->value ? nameOf(returned->value->wtype) : std::string("no value"))
					+ " from a function declared to return " + nameOf(_result), returned->sourceLocation);
		}
	}

	/// The checks of each expression of a body with these `_parameters`; `_contract` and `_caller` resolve its
	/// method calls.
	auto visitor(std::vector<SubroutineArgument> const& _parameters, Contract const* _contract,
		ContractMethod const* _caller)
	{
		locals.clear();
		variableTypes.clear();
		for (auto const& parameter: _parameters) variableTypes.emplace(parameter.name, parameter.wtype);
		return [this, _contract, _caller](Expression const& _node) {
			if (auto const* called = dynamic_cast<SubroutineCallExpression const*>(&_node))
				call(*called, _contract, _caller);
			else if (auto const* reference = dynamic_cast<VarExpression const*>(&_node))
			{
				local(*reference);
				variable(*reference);
			}
			derived(_node);
		};
	}

	void body(ContractMethod const& _method, Contract const* _contract)
	{
		if (!_method.body) return;
		visitExpressions(_method, visitor(_method.args, _contract, &_method));
		returns(*_method.body, _method.returnType);
	}
};

} // namespace

std::vector<TypeMismatch> typeMismatches(std::vector<std::shared_ptr<RootNode>> const& _roots)
{
	Checker checker;
	for (auto const& root: _roots)
		if (auto const* subroutine = dynamic_cast<Subroutine const*>(root.get()))
			checker.subroutines.emplace(subroutine->id, subroutine);
	for (auto const& root: _roots)
		if (auto const* subroutine = dynamic_cast<Subroutine const*>(root.get()))
		{
			if (subroutine->body)
			{
				visitExpressions(*subroutine->body, checker.visitor(subroutine->args, nullptr, nullptr));
				checker.returns(*subroutine->body, subroutine->returnType);
			}
		}
		else if (auto const* contract = dynamic_cast<Contract const*>(root.get()))
		{
			checker.body(contract->approvalProgram, contract);
			checker.body(contract->clearProgram, contract);
			for (auto const& method: contract->methods) checker.body(method, contract);
		}
		else if (auto const* logicSig = dynamic_cast<LogicSignature const*>(root.get());
			logicSig && logicSig->program && logicSig->program->body)
		{
			auto const& program = *logicSig->program;
			visitExpressions(*program.body, checker.visitor(program.args, nullptr, nullptr));
			checker.returns(*program.body, program.returnType);
		}
	return std::move(checker.found);
}

} // namespace puyasol::awst
