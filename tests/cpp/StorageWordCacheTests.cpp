#include "awst/Node.h"
#include "awst/Visit.h"
#include "builder/avm/BigUIntMathHelpers.h"
#include "builder/postpasses/PostPasses.h"
#include "builder/storage/slot/runtime/StorageRoutines.h"

#include <functional>
#include <iostream>
#include <stdexcept>
#include <string>

using namespace puyasol::awst;
using puyasol::builder::StorageRoutine;
using puyasol::builder::storageRoutineId;

namespace
{
SourceLocation const loc{};
auto const* word = WType::biguintType();
std::string const kRead = storageRoutineId(StorageRoutine::StorageRead);
std::string const kWrite = storageRoutineId(StorageRoutine::StorageWrite);
std::string const kKernel = std::string(puyasol::builder::kMathKernelPrefix) + "exp";

bool require(bool condition, char const* message)
{
	if (!condition) std::cerr << message << '\n';
	return condition;
}

using Expr = std::shared_ptr<Expression>;
using Stmt = std::shared_ptr<Statement>;

Expr slot(int number) { return makeBiguintConstant(std::to_string(number), loc); }
Expr var(char const* name) { return makeVarExpression(name, word, loc); }
Expr read(Expr at) { return makeSubroutineCall(SubroutineID{kRead}, word, loc, {{"__slot", std::move(at)}}); }
Expr read(int number) { return read(slot(number)); }
Stmt write(int number, Expr value)
{
	return makeExpressionStatement(makeSubroutineCall(SubroutineID{kWrite}, WType::voidType(), loc,
		{{"__slot", slot(number)}, {"__val", std::move(value)}}), loc);
}
Stmt assign(char const* name, Expr value) { return makeAssignmentStatement(var(name), std::move(value), loc); }
Expr below(Expr left, Expr right) { return makeNumericCompare(std::move(left), NumericComparison::Lt, std::move(right), loc); }
Expr plus(Expr left, Expr right) { return makeBigUIntBinOp(std::move(left), BigUIntBinaryOperator::Add, std::move(right), loc); }
Expr once(Expr source, int id) { return makeSingleEvaluation(std::move(source), word, id, loc); }
std::shared_ptr<Block> block(std::vector<Stmt> statements) { return makeBlock(loc, std::move(statements)); }

Expr call(std::string const& id) { return makeSubroutineCall(SubroutineID{id}, word, loc, {{"__a", var("v")}}); }
std::shared_ptr<RootNode> subroutine(std::string const& id, std::shared_ptr<Block> const& body)
{
	return makeSubroutine(id, id, {}, WType::voidType(), body, false, loc);
}

/// The pass over one subroutine with this body, and the roots in `others`; the message of the internal error it
/// stops with, else "".
std::string cache(std::shared_ptr<Block> const& body, std::vector<std::shared_ptr<RootNode>> others = {})
{
	std::vector<std::shared_ptr<RootNode>> roots{subroutine("f", body)};
	roots.insert(roots.end(), others.begin(), others.end());
	try { puyasol::builder::cacheStorageWords(roots); }
	catch (std::logic_error const& error) { return error.what(); }
	return "";
}

/// How many word reads `statement` still makes.
int reads(Statement const& statement)
{
	int count = 0;
	visitExpressions(statement, [&](Expression const& node) {
		if (auto const* id = subroutineIdOf(node); id && id->target == kRead) ++count;
	});
	return count;
}

/// The pass caches less where a shape it cannot take occurs: no error, and of the reads only the first test case's
/// repeated read of slot 6 is reused (one read fewer).
bool cachesAround(std::shared_ptr<Block> const& body)
{
	auto const before = reads(*body);
	return cache(body).empty() && reads(*body) == before - 1;
}

}

int main()
{
	bool ok = true;

	// One stretch of statements: the second read of a word takes the first one's value.
	{
		auto body = block({assign("a", read(5)), assign("b", read(5)), assign("c", read(6))});
		ok &= require(cache(body).empty() && reads(*body) == 2, "a repeated read in one stretch is not reused");
	}
	// A read after a write takes the written value; a read after a write to another word does not.
	{
		auto body = block({write(5, var("v")), assign("a", read(5)), assign("b", read(6))});
		ok &= require(cache(body).empty() && reads(*body) == 1, "a read after a write is not forwarded");
	}

	// A loop's condition runs again after every round of the body. It keeps its own read whatever was read
	// or written before the loop, and nothing read in it serves the body or the code after the loop.
	{
		auto loop = makeWhileLoop(below(read(5), slot(10)), block({write(5, plus(read(5), slot(1)))}), loc);
		auto body = block({assign("a", read(5)), loop, assign("b", read(5))});
		ok &= require(cache(body).empty(), "a loop over a word stops the pass");
		ok &= require(reads(*loop->loopBody) == 1 && reads(*body) == 4, "a read was cached across a loop");
		bool conditionReads = false;
		visitExpressions(*makeExpressionStatement(loop->condition, loc), [&](Expression const& node) {
			if (auto const* id = subroutineIdOf(node); id && id->target == kRead) conditionReads = true;
		});
		ok &= require(conditionReads, "the loop condition lost its read");
	}
	// A write before the loop is not forwarded into the condition, the body, or past the loop.
	{
		auto loop = makeWhileLoop(below(read(5), slot(10)), block({assign("x", read(5))}), loc);
		auto body = block({write(5, var("v")), loop, assign("b", read(5))});
		ok &= require(cache(body).empty() && reads(*body) == 3, "a write was forwarded across a loop");
	}
	// The same word twice in one condition: both stay reads. A value moved ahead of the loop would be read once.
	{
		auto loop = makeWhileLoop(below(read(5), plus(read(5), slot(1))), block({write(5, var("v"))}), loc);
		auto body = block({loop});
		ok &= require(cache(body).empty() && reads(*body) == 2 && body->body.size() == 1,
			"a read was moved out of a loop condition");
	}
	// Inside the body the rules of one stretch hold: the round's second read takes its first.
	{
		auto loop = makeWhileLoop(below(var("i"), slot(3)), block({assign("x", read(5)), assign("y", read(5))}), loc);
		auto body = block({loop});
		ok &= require(cache(body).empty() && reads(*body) == 1, "a repeated read in a loop body is not reused");
	}

	// A once-evaluated expression that holds a word access belongs to the block that first walks it: a second
	// block would cache its word as if the access ran there. Shared between a loop's condition and its body, or
	// between the two arms of a branch, the second block caches nothing past it.
	{
		auto shared = once(read(5), 1);
		auto body = block({assign("a", read(6)), assign("b", read(6)),
			makeWhileLoop(below(shared, slot(10)), block({assign("x", shared)}), loc)});
		ok &= require(cachesAround(body),
			"a once-evaluated word access shared by a loop condition and its body is cached");
	}
	{
		auto shared = once(read(5), 1);
		auto body = block({assign("a", read(6)), assign("b", read(6)),
			makeIfElse(var("c"), block({assign("x", shared)}), block({assign("y", shared)}), loc)});
		ok &= require(cachesAround(body), "a once-evaluated word access shared by two blocks is cached");
	}
	// Without a word access such a value may be shared: a value computed once is the same wherever it is used.
	{
		auto shared = once(plus(var("a"), slot(1)), 1);
		auto body = block({makeWhileLoop(below(shared, slot(10)), block({assign("x", shared)}), loc)});
		ok &= require(cache(body).empty(), "a once-evaluated value shared by a loop condition and its body is refused");
	}
	// Used twice in the condition alone it is one evaluation of that condition.
	{
		auto shared = once(read(5), 1);
		auto body = block({makeWhileLoop(below(shared, plus(shared, slot(1))), block({write(5, var("v"))}), loc)});
		ok &= require(cache(body).empty() && reads(*body) == 1, "a once-evaluated read inside one condition is refused");
	}

	// A once-evaluated slot names its word by the variables it reads: used as a key again after one of them was
	// assigned, it would name the new value's slot.
	{
		auto key = once(plus(var("i"), slot(1)), 1);
		auto body = block({assign("c", read(6)), assign("d", read(6)), assign("a", read(key)), assign("i", slot(7)),
			assign("b", read(key))});
		ok &= require(cachesAround(body), "a once-evaluated key reused after its variable changed is cached");
	}

	// A subroutine may read and write any word: a read before a call of one does not serve after it. The slot
	// sum and the arithmetic kernels are declared to touch no storage, and a read serves across a call of one.
	{
		auto body = block({assign("a", read(5)), assign("x", call("g")), assign("b", read(5))});
		ok &= require(cache(body).empty() && reads(*body) == 2, "a read was cached across a call");
		for (auto const& id: {kKernel, storageRoutineId(StorageRoutine::FarAt)})
		{
			auto across = block({assign("a", read(5)), assign("x", call(id)), assign("b", read(5))});
			ok &= require(cache(across).empty() && reads(*across) == 1,
				"a read is not reused across a subroutine declared to touch no storage");
		}
	}
	// The declaration is held against the body: a declared subroutine that reads a word, calls a subroutine that
	// may, or runs a box opcode stops the pass, whether or not anything calls it.
	{
		auto const boxLength = makeIntrinsicCall("box_len", word, loc, {}, {var("k")});
		for (auto const& reaching: {read(5), call("g"), Expr(boxLength)})
			for (auto const& id: {kKernel, storageRoutineId(StorageRoutine::FarAt)})
			{
				auto const message = cache(block({}), {subroutine(id, block({assign("r", reaching)}))});
				ok &= require(message.find(id) != std::string::npos,
					"a subroutine declared to touch no storage reaches it and the pass goes on");
			}
		auto const nested = subroutine(kKernel, block({assign("r", plus(var("a"), call(kKernel)))}));
		ok &= require(cache(block({}), {nested}).empty(), "a kernel that calls a kernel is refused");
	}

	return ok ? 0 : 1;
}
