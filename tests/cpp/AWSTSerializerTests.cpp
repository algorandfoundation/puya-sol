#include "awst/AWSTSerializer.h"
#include "awst/Visit.h"
#include <unordered_set>
#include <boost/multiprecision/cpp_int.hpp>
#include <iostream>

int main()
{
	using namespace puyasol;
	awst::AWSTSerializer serializer;
	bool ok = true;
	auto require = [&](bool condition, char const* message) {
		if (!condition) { std::cerr << message << '\n'; ok = false; }
	};
	auto value = [&](std::string const& text) {
		return serializer.serializeExpression(*awst::makeIntegerConstant(text, {}))["value"];
	};
	for (auto text: {"0", "-0", "+0", "000", "0x0", "-0X00"})
		require(value(text) == 0, "zero is not canonical");
	require(value("00019") == 19, "decimal was parsed as octal");
	require(value("+0X7f") == 127, "hex prefix/sign not accepted");
	for (unsigned bits: {63u, 64u, 255u, 256u, 511u, 512u})
		for (int delta: {-1, 0, 1})
			for (int sign: {-1, 1})
			{
				boost::multiprecision::cpp_int magnitude = (boost::multiprecision::cpp_int(1) << bits) + delta;
				boost::multiprecision::cpp_int number = magnitude * sign;
				std::string decimal = number.str();
				std::string hex = (sign < 0 ? "-0x" : "0x") + magnitude.str(0, std::ios_base::hex);
				auto result = value(decimal);
				require(result == value(hex), "hex and decimal serialization disagree");
				bool small = number >= std::numeric_limits<int64_t>::min() && number <= std::numeric_limits<int64_t>::max();
				require(result.is_number_integer() == small, "integer/string boundary changed");
				if (!small) require(result == decimal, "large integer is not decimal");
			}
	for (auto text: {"", "-", "+", "0x", "-0x", "0xg", "12tail", " 1", "1 ", "1.0", "--1", "0x1g"})
		try { value(text); require(false, "malformed integer accepted"); }
		catch (std::invalid_argument const&) {}
	auto checkInvalid = [&](auto expression) {
		try { serializer.serializeExpression(*expression); require(false, "invalid operator accepted"); }
		catch (std::logic_error const&) {}
	};
	checkInvalid(awst::makeUInt64BinOp(awst::makeOne({}), static_cast<awst::UInt64BinaryOperator>(999), awst::makeOne({}), {}));
	checkInvalid(awst::makeNumericCompare(awst::makeOne({}), static_cast<awst::NumericComparison>(999), awst::makeOne({}), {}));
	struct Unknown: awst::RootNode { std::string nodeType() const override { return "Unknown"; } } root;
	try { serializer.serializeRootNode(root); require(false, "unknown root accepted"); }
	catch (std::logic_error const&) {}
	awst::SourceLocation loc;
	std::shared_ptr<awst::Expression> graph = awst::makeVarExpression("input", awst::WType::uint64Type(), loc);
	for (int i = 0; i < 24; ++i)
		graph = awst::makeEvalOnce(awst::makeUInt64BinOp(graph, awst::UInt64BinaryOperator::Add, graph, loc), loc);
	auto statement = awst::makeReturnStatement(graph, loc);
	size_t visits = 0;
	awst::visitExpressions(static_cast<awst::Statement const&>(*statement), [&](awst::Expression const&) { ++visits; });
	require(visits == 49, "shared expression graph was expanded as a tree");
	auto compact = serializer.serializeStatement(*statement);
	require(compact.dump().size() < 50000, "serialized graph is not bounded by unique nodes");
	std::unordered_set<size_t> ids, refs;
	std::function<void(nlohmann::ordered_json const&)> checkGraph = [&](nlohmann::ordered_json const& json) {
		if (json.is_object())
		{
			if (json.contains("_$%!#ID")) require(ids.insert(json["_$%!#ID"].get<size_t>()).second, "duplicate definition ID");
			if (json.contains("_$%!#REF")) refs.insert(json["_$%!#REF"].get<size_t>());
		}
		if (json.is_structured()) for (auto const& item: json) checkGraph(item);
	};
	checkGraph(compact);
	require(ids.size() == 49 && refs.size() == 24, "incorrect shared-node inventory");
	for (auto id: refs) require(ids.contains(id), "dangling JSON reference");
	require(compact == serializer.serializeStatement(*statement), "serializer state leaked between documents");
	require(serializer.serializeExpression(*graph).contains("_$%!#ID"), "standalone expression is a dangling reference");
	// Byte-width simplification must retain evaluation of the original node,
	// even when that node can trap; an empty trailing slice is not an AVM suffix.
	auto unknown = awst::makeSubroutineCall(awst::SubroutineID{"effect"}, awst::WType::bytesType(), loc);
	auto checked = awst::makeExtract(unknown, 4, 8, loc);
	require(awst::makeExtractLastN(checked, 8, loc) == checked, "exact-width slice discarded its source");
	require(awst::makeLeftPadToN(checked, 8, loc) == checked, "exact-width pad discarded its source");
	auto cast = awst::makeAsBytes(awst::makeAsBiguint(checked, loc), loc);
	require(awst::staticByteWidth(*cast) == 8, "byte-preserving casts lost the known extent");
	auto shortened = std::dynamic_pointer_cast<awst::IntrinsicCall>(awst::makeLeftPadToN(cast, 4, loc));
	require(shortened && shortened->opCode == "extract3" && shortened->stackArgs.front() == cast,
		"known-width narrowing lost its evaluated source");
	auto empty = std::dynamic_pointer_cast<awst::IntrinsicCall>(awst::makeExtractLastN(checked, 0, loc));
	require(empty && empty->opCode == "extract3", "zero-width slice became a suffix extraction");
	auto generic = std::dynamic_pointer_cast<awst::IntrinsicCall>(awst::makeLeftPadToN(unknown, 8, loc));
	require(generic && generic->opCode == "extract3"
		&& std::dynamic_pointer_cast<awst::SingleEvaluation>(generic->stackArgs.front()),
		"unknown-width padding can evaluate its source more than once");
	// `extract` immediates are uint8: wider constants move to extract3's stack.
	auto bytesVar = [&] { return awst::makeVarExpression("b", awst::WType::bytesType(), loc); };
	auto small = awst::makeExtract(bytesVar(), 10, 5, loc);
	require(small->opCode == "extract" && small->immediates.size() == 2, "a small extract left its immediate form");
	auto wide = awst::makeExtract(bytesVar(), 256, 32, loc);
	require(wide->opCode == "extract3" && wide->immediates.empty() && wide->stackArgs.size() == 3
		&& awst::staticByteWidth(*wide) == 32, "an extract past offset 255 kept an unencodable immediate");
	auto tail = awst::makeExtract(bytesVar(), 300, 0, loc);
	auto rest = tail->stackArgs.size() == 3
		? std::dynamic_pointer_cast<awst::UInt64BinaryOperation>(tail->stackArgs[2]) : nullptr;
	require(tail->opCode == "extract3" && rest && rest->op == awst::UInt64BinaryOperator::Sub
		&& tail->stackArgs[0] == std::dynamic_pointer_cast<awst::IntrinsicCall>(rest->left)->stackArgs.front(),
		"a to-the-end extract past offset 255 lost len(source) - offset over one evaluation");
	// Named children are written in the order a builder adds them: Puya evaluates them in that order.
	auto keys = [](nlohmann::ordered_json const& _object) {
		std::vector<std::string> names;
		for (auto const& item: _object.items()) names.push_back(item.key());
		return names;
	};
	auto payment = awst::makeInnerTxnFields(1, loc);
	payment->fields["Receiver"] = bytesVar();
	payment->fields["Amount"] = awst::makeOne(loc);
	payment->fields["Fee"] = awst::makeOne(loc);
	require(keys(serializer.serializeExpression(*payment)["fields"])
		== std::vector<std::string>{"TypeEnum", "Fee", "Receiver", "Amount"},
		"inner transaction fields are not in the order they were added");
	auto record = awst::makeNewStruct(awst::WType::uint64Type(), loc);
	record->values["z"] = awst::makeOne(loc);
	record->values.emplace("a", awst::makeZero(loc));
	record->values.emplace("z", awst::makeZero(loc));
	auto recordJson = serializer.serializeExpression(*record)["values"];
	require(keys(recordJson) == std::vector<std::string>{"z", "a"}, "struct values are not in the order they were added");
	require(recordJson["z"]["value"] == 1, "emplace replaced a present child");
	auto tuple = awst::makeNode<awst::NamedTupleExpression>(loc, awst::WType::uint64Type());
	tuple->values["second"] = awst::makeOne(loc);
	tuple->values["first"] = awst::makeZero(loc);
	require(keys(serializer.serializeExpression(*tuple)["values"]) == std::vector<std::string>{"second", "first"},
		"named tuple values are not in the order they were added");
	// A class outside the node lists and a child left unset are internal errors that name the node.
	auto refused = [&](auto _serialize, std::string const& _text) {
		try { _serialize(); }
		catch (std::logic_error const& _error) { return std::string(_error.what()).find(_text) != std::string::npos; }
		return false;
	};
	struct UnlistedExpression: awst::Expression
	{
		std::string nodeType() const override { return "UnlistedExpression"; }
	} unlistedExpression;
	struct UnlistedStatement: awst::Statement
	{
		std::string nodeType() const override { return "UnlistedStatement"; }
	} unlistedStatement;
	require(refused([&] { serializer.serializeExpression(unlistedExpression); },
		"no arm for expression UnlistedExpression"),
		"an expression class outside the node list was written without its fields");
	require(refused([&] { serializer.serializeStatement(unlistedStatement); },
		"no arm for statement UnlistedStatement"),
		"a statement class outside the node list was written without its fields");
	auto negation = awst::makeNode<awst::Not>(loc, awst::WType::boolType());
	require(refused([&] { serializer.serializeExpression(*negation); }, "Not at <no file>:1 has an unset child"),
		"an unset operand was dereferenced");
	auto block = awst::makeBlock(loc);
	block->body.push_back(nullptr);
	require(refused([&] { serializer.serializeStatement(*block); }, "Block at <no file>:1 has an unset child"),
		"an unset statement was dereferenced");
	require(serializer.serializeExpression(*awst::makeOne(loc))["value"] == 1,
		"a refused node left the serializer unusable");
	return ok ? 0 : 1;
}
