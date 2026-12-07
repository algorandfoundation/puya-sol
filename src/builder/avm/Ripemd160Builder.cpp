/// @file Ripemd160Builder.cpp
///
/// AWST builder for the RIPEMD-160 hash subroutine. Direct port of
/// tiny-ripemd160 (MIT, Dave Turner). All 32-bit unsigned arithmetic is
/// simulated in uint64 with explicit `& 0xFFFFFFFF` masking.
///
/// Subroutine signature:
///   __builtin_ripemd160(data: bytes) -> bytes
///
/// Compactness strategy:
///   - All static data (shifts, two index tables, fn-ids, ks per line) lives
///     in byte tables read with `getbyte`.
///   - Outer round and inner 16-step loops are runtime `while` loops, not
///     unrolled — both lines share one body that processes 5×16 steps.
///   - The 5 round-functions f1..f5 dispatch through a ConditionalExpression
///     chain on the round-indexed fn-id.
///   - x[idx] (the 16 LE words per chunk) is computed on demand via
///     `readLeWord(chunk, idx*4)` — avoids materializing 16 locals.
///
/// Body structure (high level):
///   1. Initialize digest state h0..h4 with the canonical IV.
///   2. Pad only the final partial block (at most 128 bytes including length).
///   3. For each 64-byte chunk:
///        a. Run the "left line" — 5×16 step round loop with the identity
///           initial index permutation, fns[1..5], constants_left.
///        b. Run the "right line" — same shape with the 5+9i initial index
///           permutation, fns[5..1], constants_right.
///        c. Combine left/right into the digest with the cross pattern and
///           perform the final 1-step rotation.
///   4. Concatenate h0..h4 (each as 4 LE bytes) into the 20-byte digest.

#include "builder/avm/Ripemd160Builder.h"

#include <utility>
#include <vector>

namespace puyasol::builder
{

using namespace puyasol::awst;

namespace
{

std::string const SUBROUTINE_ID = "__builtin_ripemd160";

// ── Small AWST helpers ─────────────────────────────────────────────────

using puyasol::awst::makeUInt64BinOp;

std::shared_ptr<Expression> makeUInt64BinOp(
	std::shared_ptr<Expression> l, UInt64BinaryOperator op, uint64_t r,
	SourceLocation const& loc)
{
	return makeUInt64BinOp(std::move(l), op, makeIntegerConstant(r, loc), loc);
}

/// Short factories bound to one location; every call builds fresh nodes.
struct At
{
	SourceLocation const& loc;
	std::shared_ptr<Expression> u(std::string const& name) const { return makeVarExpression(name, WType::uint64Type(), loc); }
	std::shared_ptr<Expression> b(std::string const& name) const { return makeVarExpression(name, WType::bytesType(), loc); }
	std::shared_ptr<Expression> k(uint64_t value) const { return makeIntegerConstant(value, loc); }
	std::shared_ptr<Expression> op(std::shared_ptr<Expression> l, UInt64BinaryOperator o, std::shared_ptr<Expression> r) const
	{
		return makeUInt64BinOp(std::move(l), o, std::move(r), loc);
	}
	std::shared_ptr<Expression> op(std::shared_ptr<Expression> l, UInt64BinaryOperator o, uint64_t r) const
	{
		return makeUInt64BinOp(std::move(l), o, r, loc);
	}
	std::shared_ptr<Expression> cmp(std::shared_ptr<Expression> l, NumericComparison c, std::shared_ptr<Expression> r) const
	{
		return makeNumericCompare(std::move(l), c, std::move(r), loc);
	}
	/// `name = value` appended to `block`; `type` is the target's.
	void set(Block& block, std::string const& name, std::shared_ptr<Expression> value,
		WType const* type = WType::uint64Type()) const
	{
		block.body.push_back(makeAssignmentStatement(makeVarExpression(name, type, loc), std::move(value), loc));
	}
};

std::shared_ptr<Expression> mask32(std::shared_ptr<Expression> expr, SourceLocation const& loc)
{
	return makeUInt64BinOp(std::move(expr), UInt64BinaryOperator::BitAnd, 0xFFFFFFFFULL, loc);
}

std::shared_ptr<Expression> add32(
	std::shared_ptr<Expression> a, std::shared_ptr<Expression> b, SourceLocation const& loc)
{
	return mask32(makeUInt64BinOp(std::move(a), UInt64BinaryOperator::Add, std::move(b), loc), loc);
}

/// Rotate a uint64-as-uint32 variable left by a pure shift expression.
/// Result: ((x << n) | (x >> (32-n))) & 0xFFFFFFFF.
std::shared_ptr<Expression> rol32(
	std::string const& xName, std::shared_ptr<Expression> n, SourceLocation const& loc)
{
	auto lo = makeUInt64BinOp(makeVarExpression(xName, WType::uint64Type(), loc), UInt64BinaryOperator::LShift,
		n, loc);
	auto comp = makeUInt64BinOp(makeIntegerConstant(32, loc), UInt64BinaryOperator::Sub, std::move(n), loc);
	auto hi = makeUInt64BinOp(makeVarExpression(xName, WType::uint64Type(), loc), UInt64BinaryOperator::RShift,
		std::move(comp), loc);
	return mask32(makeUInt64BinOp(std::move(lo), UInt64BinaryOperator::BitOr, std::move(hi), loc), loc);
}

std::shared_ptr<Expression> not32(std::shared_ptr<Expression> x, SourceLocation const& loc)
{
	return makeUInt64BinOp(std::move(x), UInt64BinaryOperator::BitXor, 0xFFFFFFFFULL, loc);
}

std::shared_ptr<Expression> getByte(
	std::shared_ptr<Expression> b, std::shared_ptr<Expression> off,
	SourceLocation const& loc)
{
	return makeIntrinsicCall("getbyte", WType::uint64Type(), loc, {std::move(b), std::move(off)});
}

std::shared_ptr<Expression> oneByte(uint8_t value, SourceLocation const& loc)
{
	return makeBytesConstant({value}, loc, BytesEncoding::Base16);
}

// Read 4 bytes from local var `bName` at offset (var `offName`) as a
// little-endian uint32 → uint64. Emits fresh VarExpressions every read.
std::shared_ptr<Expression> readLeWord(
	std::string const& bName, std::string const& offName,
	SourceLocation const& loc)
{
	auto byteAt = [&](uint64_t i) {
		auto off = makeUInt64BinOp(makeVarExpression(offName, WType::uint64Type(), loc), UInt64BinaryOperator::Add,
			makeIntegerConstant(i, loc), loc);
		return getByte(makeVarExpression(bName, WType::bytesType(), loc), std::move(off), loc);
	};
	auto b0 = byteAt(0);
	auto b1 = makeUInt64BinOp(byteAt(1), UInt64BinaryOperator::LShift, 8, loc);
	auto b2 = makeUInt64BinOp(byteAt(2), UInt64BinaryOperator::LShift, 16, loc);
	auto b3 = makeUInt64BinOp(byteAt(3), UInt64BinaryOperator::LShift, 24, loc);
	auto or01 = makeUInt64BinOp(std::move(b0), UInt64BinaryOperator::BitOr, std::move(b1), loc);
	auto or012 = makeUInt64BinOp(std::move(or01), UInt64BinaryOperator::BitOr, std::move(b2), loc);
	return makeUInt64BinOp(std::move(or012), UInt64BinaryOperator::BitOr, std::move(b3), loc);
}

// Encode a uint32-in-uint64 var (named) as 4 LE bytes: the low four bytes
// of `itob`, reversed.
std::shared_ptr<Expression> wordLeBytes(
	std::string const& wName, SourceLocation const& loc)
{
	auto be = makeEvalOnce(makeExtract(makeItob(makeVarExpression(wName, WType::uint64Type(), loc), loc), 4, 4, loc), loc);
	auto byte = [&](int i) { return makeExtract(be, i, 1, loc); };
	return makeConcat(makeConcat(makeConcat(byte(3), byte(2), loc), byte(1), loc), byte(0), loc);
}

// ── Static tables ──────────────────────────────────────────────────────

std::vector<uint8_t> shiftsTable()
{
	return {
		11,14,15,12, 5, 8, 7, 9,11,13,14,15, 6, 7, 9, 8,
		12,13,11,15, 6, 9, 9, 7,12,15,11,13, 7, 8, 7, 7,
		13,15,14,11, 7, 7, 6, 8,13,14,13,12, 5, 5, 6, 9,
		14,11,12,14, 8, 6, 5, 5,15,12,15,14, 9, 9, 8, 6,
		15,12,13,13, 9, 5, 8, 6,14,11,12,11, 8, 6, 5, 5
	};
}

std::vector<uint8_t> rhoTable()
{
	return { 7, 4,13, 1,10, 6,15, 3,12, 0, 9, 5, 2,14,11, 8 };
}

std::vector<uint8_t> indexLine(uint8_t start, uint8_t step)
{
	std::vector<uint8_t> v(16);
	v[0] = start & 0x0F;
	for (size_t i = 1; i < 16; ++i)
		v[i] = (uint8_t)((v[i - 1] + step) & 0x0F);
	return v;
}

// 5×16 = 80 byte index table (one row per round, with rho applied per-round).
std::vector<uint8_t> fullIndexTable(std::vector<uint8_t> initial)
{
	std::vector<uint8_t> rho = rhoTable();
	std::vector<uint8_t> all;
	all.reserve(80);
	auto cur = std::move(initial);
	for (int round = 0; round < 5; ++round)
	{
		for (uint8_t v : cur) all.push_back(v);
		std::vector<uint8_t> next(16);
		for (size_t i = 0; i < 16; ++i) next[i] = rho[cur[i]];
		cur = std::move(next);
	}
	return all;
}

// ── Round function dispatch via ConditionalExpression chain ────────────
// Builds: (fn==1 ? f1 : (fn==2 ? f2 : (fn==3 ? f3 : (fn==4 ? f4 : f5))))
// where each f_n is built from var names. Each branch references b/c/d
// freshly so the AWST is a tree.
std::shared_ptr<Expression> buildFnDispatch(
	std::string const& fnName,
	std::string const& bName, std::string const& cName, std::string const& dName,
	SourceLocation const& loc)
{
	At const g{loc};
	auto b = [&] { return g.u(bName); };
	auto c = [&] { return g.u(cName); };
	auto d = [&] { return g.u(dName); };
	auto Xor = [&](auto x, auto y) { return g.op(std::move(x), UInt64BinaryOperator::BitXor, std::move(y)); };
	auto And = [&](auto x, auto y) { return g.op(std::move(x), UInt64BinaryOperator::BitAnd, std::move(y)); };
	auto Or  = [&](auto x, auto y) { return g.op(std::move(x), UInt64BinaryOperator::BitOr,  std::move(y)); };
	auto eq = [&](uint64_t v) { return g.cmp(g.u(fnName), NumericComparison::Eq, g.k(v)); };

	// f1: b ^ c ^ d
	auto f1 = Xor(Xor(b(), c()), d());
	// f2: (b & c) | (~b & d)
	auto f2 = mask32(Or(And(b(), c()), And(not32(b(), loc), d())), loc);
	// f3: (b | ~c) ^ d
	auto f3 = Xor(Or(b(), not32(c(), loc)), d());
	// f4: (b & d) | (c & ~d)
	auto f4 = mask32(Or(And(b(), d()), And(c(), not32(d(), loc))), loc);
	// f5: b ^ (c | ~d)
	auto f5 = Xor(b(), Or(c(), not32(d(), loc)));

	// Nested ternaries
	auto inner4 = makeConditional(eq(4), std::move(f4), std::move(f5), WType::uint64Type(), loc);
	auto inner3 = makeConditional(eq(3), std::move(f3), std::move(inner4), WType::uint64Type(), loc);
	auto inner2 = makeConditional(eq(2), std::move(f2), std::move(inner3), WType::uint64Type(), loc);
	return makeConditional(eq(1), std::move(f1), std::move(inner2), WType::uint64Type(), loc);
}

// Both RIPEMD lines execute this one generated round body. Tables are selected
// once per line; the five round constants are packed as big-endian uint32s.
void emitLine(Block& body, SourceLocation const& loc)
{
	At const g{loc};
	auto left = [&] { return g.cmp(g.u("line"), NumericComparison::Eq, g.k(0)); };
	for (int i = 0; i < 5; ++i)
		g.set(body, "W" + std::to_string(i), g.u("h" + std::to_string(i)));
	g.set(body, "indices", makeConditional(left(), makeBytesConstant(fullIndexTable(indexLine(0, 1)), loc, BytesEncoding::Base16),
		makeBytesConstant(fullIndexTable(indexLine(5, 9)), loc, BytesEncoding::Base16), WType::bytesType(), loc), WType::bytesType());

	std::vector<uint8_t> constants;
	for (uint32_t k: {0x00000000U, 0x5a827999U, 0x6ed9eba1U, 0x8f1bbcdcU, 0xa953fd4eU,
		0x50a28be6U, 0x5c4dd124U, 0x6d703ef3U, 0x7a6d76e9U, 0x00000000U})
		for (int shift = 24; shift >= 0; shift -= 8)
			constants.push_back(static_cast<uint8_t>(k >> shift));

	g.set(body, "round", g.k(0));
	auto roundBody = makeBlock(loc);
	g.set(*roundBody, "fn", makeConditional(left(), g.op(g.u("round"), UInt64BinaryOperator::Add, 1),
		g.op(g.k(5), UInt64BinaryOperator::Sub, g.u("round")), WType::uint64Type(), loc));
	auto constantOffset = g.op(g.op(g.op(g.u("line"), UInt64BinaryOperator::Mult, 5), UInt64BinaryOperator::Add,
		g.u("round")), UInt64BinaryOperator::Mult, 4);
	g.set(*roundBody, "k", makeBtoi(makeExtract3(makeBytesConstant(std::move(constants), loc, BytesEncoding::Base16),
		std::move(constantOffset), g.k(4), loc), loc));
	g.set(*roundBody, "roundBase", g.op(g.u("round"), UInt64BinaryOperator::Mult, 16));
	g.set(*roundBody, "i", g.k(0));

	auto innerBody = makeBlock(loc);
	g.set(*innerBody, "idx", getByte(g.b("indices"), g.op(g.u("roundBase"), UInt64BinaryOperator::Add, g.u("i")), loc));
	// Shifts are indexed by the permuted word index, not the step index.
	g.set(*innerBody, "shift", getByte(makeBytesConstant(shiftsTable(), loc, BytesEncoding::Base16),
		g.op(g.u("roundBase"), UInt64BinaryOperator::Add, g.u("idx")), loc));
	g.set(*innerBody, "xOff", g.op(g.u("idx"), UInt64BinaryOperator::Mult, 4));
	g.set(*innerBody, "xi", readLeWord("chunk", "xOff", loc));
	g.set(*innerBody, "fnVal", buildFnDispatch("fn", "W1", "W2", "W3", loc));
	g.set(*innerBody, "sum", add32(add32(add32(g.u("W0"), g.u("fnVal"), loc), g.u("xi"), loc), g.u("k"), loc));
	g.set(*innerBody, "sum", add32(rol32("sum", g.u("shift"), loc), g.u("W4"), loc));
	g.set(*innerBody, "W0", g.u("W4"));
	g.set(*innerBody, "W4", g.u("W3"));
	g.set(*innerBody, "W3", rol32("W2", g.k(10), loc));
	g.set(*innerBody, "W2", g.u("W1"));
	g.set(*innerBody, "W1", g.u("sum"));
	g.set(*innerBody, "i", g.op(g.u("i"), UInt64BinaryOperator::Add, 1));
	roundBody->body.push_back(makeWhileLoop(g.cmp(g.u("i"), NumericComparison::Lt, g.k(16)), std::move(innerBody), loc));
	g.set(*roundBody, "round", g.op(g.u("round"), UInt64BinaryOperator::Add, 1));
	body.body.push_back(makeWhileLoop(g.cmp(g.u("round"), NumericComparison::Lt, g.k(5)), std::move(roundBody), loc));
}

void emitProcessChunk(Block& body, SourceLocation const& loc)
{
	At const g{loc};
	// L retains the first line; W contains the second line after the loop.
	// Initialize both outside loops so the AWST has no undefined incoming values.
	for (int i = 0; i < 5; ++i)
		for (auto const* prefix: {"L", "W"})
			g.set(body, prefix + std::to_string(i), g.k(0));
	g.set(body, "line", g.k(0));
	auto lineBody = makeBlock(loc);
	emitLine(*lineBody, loc);
	auto saveLeft = makeBlock(loc);
	for (int i = 0; i < 5; ++i)
		g.set(*saveLeft, "L" + std::to_string(i), g.u("W" + std::to_string(i)));
	lineBody->body.push_back(makeIfElse(g.cmp(g.u("line"), NumericComparison::Eq, g.k(0)), std::move(saveLeft), nullptr, loc));
	g.set(*lineBody, "line", g.op(g.u("line"), UInt64BinaryOperator::Add, 1));
	body.body.push_back(makeWhileLoop(g.cmp(g.u("line"), NumericComparison::Lt, g.k(2)), std::move(lineBody), loc));

	// Cross-combine the two lines, retaining h0 until the final rotation.
	auto combine = [&](std::string const& dst, std::string const& hSrc, int li, int ri) {
		g.set(body, dst, add32(add32(g.u(hSrc), g.u("L" + std::to_string(li)), loc), g.u("W" + std::to_string(ri)), loc));
	};
	combine("htmp", "h0", 1, 2);
	combine("h0", "h1", 2, 3);
	combine("h1", "h2", 3, 4);
	combine("h2", "h3", 4, 0);
	combine("h3", "h4", 0, 1);
	g.set(body, "h4", g.u("htmp"));
}

} // anonymous namespace

std::string const& ripemd160SubroutineId() { return SUBROUTINE_ID; }

std::shared_ptr<Subroutine> buildRipemd160Subroutine(SourceLocation loc)
{
	At const g{loc};
	auto body = makeBlock(loc);

	// Initialize digest state h0..h4 with the canonical IV.
	g.set(*body, "h0", g.k(0x67452301ULL));
	g.set(*body, "h1", g.k(0xefcdab89ULL));
	g.set(*body, "h2", g.k(0x98badcfeULL));
	g.set(*body, "h3", g.k(0x10325476ULL));
	g.set(*body, "h4", g.k(0xc3d2e1f0ULL));

	// dataLen = len(data); bits = dataLen * 8
	g.set(*body, "dataLen", makeLen(g.b("data"), loc));
	g.set(*body, "bits", g.op(g.u("dataLen"), UInt64BinaryOperator::Mult, 8));

	// Keep the original full blocks in data. Only the remainder is padded;
	// even a 4096-byte input therefore never creates an oversized AVM value.
	g.set(*body, "remainder", g.op(g.u("dataLen"), UInt64BinaryOperator::Mod, 64));
	g.set(*body, "fullLen", g.op(g.u("dataLen"), UInt64BinaryOperator::Sub, g.u("remainder")));
	g.set(*body, "tailLen", makeConditional(g.cmp(g.u("remainder"), NumericComparison::Lt, g.k(56)),
		g.k(64), g.k(128), WType::uint64Type(), loc));
	g.set(*body, "padLen", g.op(g.u("fullLen"), UInt64BinaryOperator::Add, g.u("tailLen")));
	auto zerosLen = g.op(g.op(g.u("tailLen"), UInt64BinaryOperator::Sub, g.u("remainder")),
		UInt64BinaryOperator::Sub, g.k(9));
	auto firstPart = makeConcat(makeConcat(makeExtract3(g.b("data"), g.u("fullLen"), g.u("remainder"), loc),
		oneByte(0x80, loc), loc), makeBzero(std::move(zerosLen), loc), loc);
	g.set(*body, "tail", std::move(firstPart), WType::bytesType());

	// 8-byte LE length in bits at the end of the last chunk. An AVM value holds
	// at most 4,096 bytes, so the count fits the two low bytes of `itob`.
	auto bitsBe = makeEvalOnce(makeItob(g.u("bits"), loc), loc);
	auto lenLeBuf = makeConcat(makeConcat(makeExtract(bitsBe, 7, 1, loc), makeExtract(bitsBe, 6, 1, loc), loc),
		makeBzero(g.k(6), loc), loc);
	g.set(*body, "tail", makeConcat(g.b("tail"), std::move(lenLeBuf), loc), WType::bytesType());

	// Chunk loop: for pos = 0; pos < padLen; pos += 64
	g.set(*body, "pos", g.k(0));
	auto chunkBody = makeBlock(loc);
	g.set(*chunkBody, "chunk", makeConditional(g.cmp(g.u("pos"), NumericComparison::Lt, g.u("fullLen")),
		makeExtract3(g.b("data"), g.u("pos"), g.k(64), loc),
		makeExtract3(g.b("tail"), g.op(g.u("pos"), UInt64BinaryOperator::Sub, g.u("fullLen")), g.k(64), loc),
		WType::bytesType(), loc),
		WType::bytesType());
	emitProcessChunk(*chunkBody, loc);
	g.set(*chunkBody, "pos", g.op(g.u("pos"), UInt64BinaryOperator::Add, 64));
	body->body.push_back(makeWhileLoop(g.cmp(g.u("pos"), NumericComparison::Lt, g.u("padLen")), std::move(chunkBody), loc));

	// Final digest as 20 LE bytes.
	auto digest = makeConcat(makeConcat(makeConcat(makeConcat(wordLeBytes("h0", loc), wordLeBytes("h1", loc), loc),
		wordLeBytes("h2", loc), loc), wordLeBytes("h3", loc), loc), wordLeBytes("h4", loc), loc);

	body->body.push_back(makeReturnStatement(std::move(digest), loc));

	auto sub = makeSubroutine(SUBROUTINE_ID, SUBROUTINE_ID,
		{{"data", WType::bytesType(), loc}}, WType::bytesType(), std::move(body), true, loc);
	sub->inlineOpt = false;
	return sub;
}

} // namespace puyasol::builder
