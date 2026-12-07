#include "awst/TypeCheck.h"

#include <iostream>
#include <string>

namespace
{

using namespace puyasol::awst;

bool require(bool _condition, std::string const& _message)
{
	if (_condition)
		return true;
	std::cerr << _message << '\n';
	return false;
}

/// The mismatches of one root subroutine `caller` whose body evaluates `_expression`, beside `_others`.
std::vector<TypeMismatch> check(std::shared_ptr<Expression> _expression, std::vector<std::shared_ptr<RootNode>> _others = {})
{
	auto caller = makeSubroutine("caller", "caller", {}, WType::voidType(),
		makeBlock({}, {makeExpressionStatement(std::move(_expression), {})}), false, {});
	_others.push_back(std::move(caller));
	return typeMismatches(_others);
}

bool mentions(std::vector<TypeMismatch> const& _found, std::string const& _text)
{
	for (auto const& mismatch: _found)
		if (mismatch.message.find(_text) != std::string::npos) return true;
	return false;
}

} // namespace

int main()
{
	auto const* u64 = WType::uint64Type();
	auto const* big = WType::biguintType();
	auto const* bytes = WType::bytesType();
	auto callee = [&] {
		return std::vector<std::shared_ptr<RootNode>>{makeSubroutine("f", "f", {{"x", u64, {}}, {"y", big, {}}}, bytes,
			makeBlock({}, {makeReturnStatement(makeBytesConstant({}, {}), {})}), false, {})};
	};
	auto call = [&](WType const* _result, std::vector<CallArg> _arguments) {
		return makeSubroutineCall(SubroutineID{"f"}, _result, {}, std::move(_arguments));
	};
	auto one = [&] { return makeIntegerConstant(1, {}); };
	auto wide = [&] { return makeBiguintConstant("1", {}); };

	bool ok = true;
	ok &= require(check(call(bytes, {{std::nullopt, one()}, {std::nullopt, wide()}}), callee()).empty(),
		"a call that matches its callee was reported");
	ok &= require(check(call(bytes, {{"y", wide()}, {"x", one()}}), callee()).empty(),
		"named arguments were not paired by name");

	auto found = check(call(bytes, {{std::nullopt, makeBoolConstant(true, {})}, {std::nullopt, wide()}}), callee());
	ok &= require(found.size() == 1 && mentions(found, "argument 'x' is bool, the callee declares uint64"),
		"a bool passed for a uint64 parameter was not reported");
	found = check(call(bytes, {{std::nullopt, wide()}, {std::nullopt, one()}}), callee());
	ok &= require(found.size() == 2, "swapped argument types were not reported once each");
	found = check(call(u64, {{std::nullopt, one()}, {std::nullopt, wide()}}), callee());
	ok &= require(found.size() == 1 && mentions(found, "is typed uint64, the callee returns bytes"),
		"a call typed differently from its callee's result was not reported");
	found = check(call(bytes, {{std::nullopt, one()}}), callee());
	ok &= require(mentions(found, "passes no argument for parameter 'y'"), "a missing argument was not reported");
	found = check(call(bytes, {{std::nullopt, one()}, {std::nullopt, wide()}, {std::nullopt, one()}}), callee());
	ok &= require(found.size() == 1 && mentions(found, "argument 3 matches no parameter"), "a surplus argument was not reported");
	found = check(call(bytes, {{"z", one()}, {std::nullopt, wide()}}), callee());
	ok &= require(found.size() == 2 && mentions(found, "passes no argument for parameter 'x'")
		&& mentions(found, "argument 1 ('z') matches no parameter"), "an argument under an unknown name was paired");

	// Structurally equal types at different addresses agree; a same-layout struct of another name does not.
	ARC4UIntN word(256), sameWord(256);
	ARC4Struct a("A", {{"x", &word}}, false), sameA("A", {{"x", &sameWord}}, false), b("B", {{"x", &word}}, false);
	ARC4DynamicArray arrayA(&a), arraySameA(&sameA), arrayB(&b);
	auto decoder = [&] {
		return std::vector<std::shared_ptr<RootNode>>{makeSubroutine("decode", "decode", {{"blob", bytes, {}}}, &arrayA,
			makeBlock({}), false, {})};
	};
	auto decode = [&](WType const* _result) {
		return makeSubroutineCall(SubroutineID{"decode"}, _result, {}, {{"blob", makeBytesConstant({}, {})}});
	};
	ok &= require(check(decode(&arraySameA), decoder()).empty(), "equal types at two addresses were reported");
	found = check(decode(&arrayB), decoder());
	ok &= require(found.size() == 1 && mentions(found, "the callee returns arc4.dynamic_array<A>"),
		"a shared decoder called under another struct's type was not reported");

	// Contract methods resolve along the resolution order, as in Puya.
	auto contract = std::make_shared<Contract>();
	contract->id = "C";
	contract->name = "C";
	contract->methodResolutionOrder = {"Base"};
	contract->methods.emplace_back("Base", "g", u64, std::vector<SubroutineArgument>{}, SourceLocation{});
	contract->methods.emplace_back("C", "g", big, std::vector<SubroutineArgument>{}, SourceLocation{});
	contract->methods.emplace_back("C", "h", WType::voidType(), std::vector<SubroutineArgument>{}, SourceLocation{});
	auto& h = contract->methods.back();
	auto own = makeSubroutineCall(InstanceMethodTarget{"g"}, big, {});
	auto inherited = makeSubroutineCall(InstanceSuperMethodTarget{"g"}, u64, {});
	auto fixed = makeSubroutineCall(ContractMethodTarget{"Base", "g"}, big, {});
	auto missing = makeSubroutineCall(InstanceMethodTarget{"nowhere"}, big, {});
	for (auto const& expression: std::vector<std::shared_ptr<Expression>>{own, inherited, fixed, missing})
		h.body->body.push_back(makeExpressionStatement(expression, {}));
	found = typeMismatches({contract});
	ok &= require(found.size() == 2 && mentions(found, "call of 'g' is typed biguint, the callee returns uint64")
		&& mentions(found, "'nowhere' resolves to no method of C"), "contract method targets were resolved wrongly");

	// Types the backend derives.
	WTuple pair({u64, bytes});
	auto tuple = [&] { return makeVarExpression("t", &pair, {}); };
	ok &= require(check(makeTupleItem(tuple(), 1, bytes, {})).empty(), "a correctly typed tuple item was reported");
	found = check(makeTupleItem(tuple(), 1, u64, {}));
	ok &= require(found.size() == 1 && mentions(found, "TupleItemExpression is typed uint64, the backend derives bytes"),
		"a mistyped tuple item was not reported");
	found = check(makeTupleItem(tuple(), 2, u64, {}));
	ok &= require(found.size() == 1, "a tuple item beyond the tuple was not reported");

	auto payment = [&] { return makeInnerTxnFields(1, {}); };
	auto appCall = [&] { return makeInnerTxnFields(6, {}); };
	auto single = makeSubmitInnerTransaction({payment()}, {});
	auto group = makeSubmitInnerTransaction({payment(), appCall()}, {});
	auto const* groupType = dynamic_cast<WTuple const*>(group->wtype);
	ok &= require(single->wtype == WType::innerTransactionType(1), "a submitted payment is not typed as a payment");
	ok &= require(groupType && groupType->types().size() == 2 && groupType->types()[0] == WType::innerTransactionType(1)
		&& groupType->types()[1] == WType::innerTransactionType(6), "a submitted group is not typed as a tuple of its transactions");
	ok &= require(check(single).empty() && check(group).empty(), "a derived submit type was reported");
	group->wtype = WType::innerTransactionType(6);
	found = check(group);
	ok &= require(found.size() == 1 && mentions(found, "SubmitInnerTransaction is typed inner_transaction_appl"),
		"a group stated as one application call was not reported");

	// A conditional has its branches' type.
	auto yes = [&] { return makeBoolConstant(true, {}); };
	ok &= require(check(makeConditional(yes(), one(), one(), u64, {})).empty(),
		"a conditional typed as its branches was reported");
	found = check(makeConditional(yes(), one(), wide(), u64, {}));
	ok &= require(found.size() == 1 && mentions(found,
		"ConditionalExpression is typed uint64, the backend derives biguint (its false branch's type)"),
		"a conditional whose false branch has another type was not reported");

	// One name has one type in a function: its parameter's, for a parameter.
	auto withParameter = [&](std::shared_ptr<Expression> _expression) {
		return typeMismatches({makeSubroutine("g", "g", {{"x", u64, {}}}, WType::voidType(),
			makeBlock({}, {makeExpressionStatement(std::move(_expression), {})}), false, {})});
	};
	ok &= require(withParameter(makeUInt64BinOp(makeVarExpression("x", u64, {}), UInt64BinaryOperator::Add,
		makeVarExpression("y", u64, {}), {})).empty(), "variables used at their own types were reported");
	found = withParameter(makeVarExpression("x", big, {}));
	ok &= require(found.size() == 1 && mentions(found, "variable 'x' is used as biguint and as uint64"),
		"a parameter read at another type was not reported");
	found = check(makeUInt64BinOp(makeVarExpression("y", u64, {}), UInt64BinaryOperator::Add,
		makeVarExpression("y", big, {}), {}));
	ok &= require(found.size() == 1 && mentions(found, "variable 'y' is used as biguint and as uint64"),
		"a local used at two types was not reported");

	// A return has its function's result type; a tuple's own name and one side's item names do not count.
	auto returning = [&](WType const* _result, std::shared_ptr<Expression> _value) {
		auto branch = makeBlock({}, {makeReturnStatement(std::move(_value), {})});
		auto body = makeBlock({}, {makeIfElse(makeBoolConstant(true, {}), std::move(branch), nullptr, {})});
		return typeMismatches({makeSubroutine("r", "r", {}, _result, std::move(body), false, {})});
	};
	WTuple results({u64, bytes}, std::vector<std::string>{"count", "data"}, "rReturn");
	auto items = [&] { return makeTupleExpression(&pair, {}, {one(), makeBytesConstant({}, {})}); };
	ok &= require(returning(&results, items()).empty() && returning(WType::voidType(), nullptr).empty(),
		"a return of the declared type was reported");
	found = returning(bytes, wide());
	ok &= require(found.size() == 1 && mentions(found, "return of biguint from a function declared to return bytes"),
		"a return of another type that shares its stack type was not reported");
	found = returning(u64, nullptr);
	ok &= require(found.size() == 1 && mentions(found, "return of no value from a function declared to return uint64"),
		"a return without a value from a function with a result was not reported");

	return ok ? 0 : 1;
}
