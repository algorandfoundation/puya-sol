#include "builder/abi/AbiValidation.h"
#include "builder/abi/EvmValueCodec.h"
#include "builder/avm/BuildArtifacts.h"
#include "builder/types/Arc4Defaults.h"
#include "builder/types/TypeMapper.h"
#include "builder/solc/SolcTypes.h"
#include "awst/NameGen.h"

#include <libsolidity/ast/AST.h>
#include <libsolutil/Numeric.h>

#include <functional>
#include <stdexcept>

namespace puyasol::builder
{

namespace
{

using namespace solidity::frontend;
using Expr = std::shared_ptr<awst::Expression>;
using Statements = std::vector<std::shared_ptr<awst::Statement>>;
using Members = std::vector<Type const*>;

/// The Solidity members of an ABI aggregate, in encoding order.
std::optional<Members> aggregateMembers(Type const* type)
{
	if (auto const* structType = typeAs<StructType>(type))
	{
		Members members;
		for (auto const& member: structType->structDefinition().members())
			members.push_back(member->type());
		return members;
	}
	return std::nullopt;
}

/// ARC4 head types of a struct or tuple wtype, if it has `count` of them (any count without one).
std::optional<std::vector<awst::WType const*>> aggregateFields(awst::WType const* wtype,
	std::optional<size_t> count = std::nullopt)
{
	std::vector<awst::WType const*> fields;
	if (auto const* arc4 = wtypeAs<awst::ARC4Struct>(wtype))
		for (auto const& field: arc4->fields()) fields.push_back(field.second);
	else if (auto const* tuple = wtypeAs<awst::ARC4Tuple>(wtype))
		fields = tuple->types();
	else return std::nullopt;
	if (count && fields.size() != *count) return std::nullopt;
	return fields;
}

bool isPackedBoolArray(ArrayType const* array, awst::WType const* wtype)
{
	return awst::arrayElementType(wtype) == awst::WType::arc4BoolType() && typeAs<BoolType>(underlyingType(array->baseType()));
}

/// In a bool helper: `if (!condition) return false`.
void failUnless(Expr condition, awst::SourceLocation const& loc, Statements& out)
{
	auto fail = awst::makeBlock(loc);
	fail->body.push_back(awst::makeReturnStatement(awst::makeFalse(loc), loc));
	out.push_back(awst::makeIfElse(awst::makeNot(std::move(condition), loc), std::move(fail), nullptr, loc));
}

/// Puya's ARC4FromBytes(validate) as a bool: `bytes` is exactly one canonical encoding
/// (exact size, tail offsets contiguous from the head). Never fails: every extract is
/// bounded first. Each dynamic wtype is one generated helper.
class Arc4ShapeCheck
{
public:
	Arc4ShapeCheck(TypeMapper& types, awst::SourceLocation const& loc): m_types(types), m_loc(loc) {}

	Expr valid(awst::WType const* wtype, Expr bytes)
	{
		auto const size = wtype == awst::WType::arc4BoolType() ? EncodedSize::fixed(1) : computeEncodedElementSize(wtype);
		if (size.kind == EncodedSize::Kind::Fixed)
			return awst::makeNumericCompare(awst::makeLen(std::move(bytes), m_loc), awst::NumericComparison::Eq,
				u64(size.bytes), m_loc);
		if (size.kind != EncodedSize::Kind::Dynamic) throw std::logic_error("ARC4 shape: unsupported wire type");
		auto& arts = m_types.artifacts();
		auto const id = outlinedHelper(arts, "arc4-shape@" + arts.wtypeKey(wtype),
			[&] { return "__puyasol_arc4_shape_" + std::to_string(arts.bufferSubroutines.size()); },
			{{"__bytes", awst::WType::bytesType(), m_loc}}, awst::WType::boolType(), /*_pure=*/false, m_loc,
			[&](awst::Block& body) {
				fill(wtype, awst::makeVarExpression("__bytes", awst::WType::bytesType(), m_loc), body.body);
				body.body.push_back(awst::makeReturnStatement(awst::makeTrue(m_loc), m_loc));
			},
			/*_outline=*/false);
		return awst::makeSubroutineCall(awst::SubroutineID{id}, awst::WType::boolType(), m_loc,
			{{"__bytes", std::move(bytes)}});
	}

private:
	TypeMapper& m_types;
	awst::SourceLocation m_loc;

	Expr u64(uint64_t value) const { return awst::makeIntegerConstant(value, m_loc); }
	Expr cmp(Expr a, awst::NumericComparison op, Expr b) const
	{
		return awst::makeNumericCompare(std::move(a), op, std::move(b), m_loc);
	}
	Expr add(Expr a, Expr b) const { return awst::makeUInt64BinOp(std::move(a), awst::UInt64BinaryOperator::Add, std::move(b), m_loc); }
	Expr mul(Expr a, uint64_t b) const { return awst::makeUInt64BinOp(std::move(a), awst::UInt64BinaryOperator::Mult, u64(b), m_loc); }
	Expr len(Expr const& bytes) const { return awst::makeLen(bytes, m_loc); }
	Expr pin(Statements& out, Expr value) const
	{
		return awst::makePinned(out, "__arc4_shape_", "AbiValidation.shape", std::move(value), m_loc);
	}
	/// `slice` = bytes[start:end] is valid; requires start <= end <= len(bytes).
	Expr validSlice(awst::WType const* wtype, Expr const& bytes, Expr start, Expr end)
	{
		return valid(wtype, awst::makeIntrinsicCall("substring3", awst::WType::bytesType(), m_loc,
			{bytes, std::move(start), std::move(end)}));
	}

	void fill(awst::WType const* wtype, Expr const& bytes, Statements& out)
	{
		auto const fields = aggregateFields(wtype);
		if (!fields) return array(wtype, bytes, out);

		// Head: packed bool runs, fixed members, 2-byte offsets of the dynamic ones.
		std::vector<std::pair<uint64_t, awst::WType const*>> tails; // offset position, member
		uint64_t const head = *walkArc4Head(*fields, [](uint64_t, size_t, uint64_t) { return true; },
			[&](size_t i, uint64_t offset, EncodedSize const& size) {
				if (size.kind == EncodedSize::Kind::Dynamic) tails.emplace_back(offset, (*fields)[i]);
				else if (size.kind != EncodedSize::Kind::Fixed)
					throw std::logic_error("ARC4 shape: member without a head size");
				return true;
			});
		failUnless(cmp(len(bytes), awst::NumericComparison::Gte, u64(head)), m_loc, out);
		failUnless(cmp(awst::makeExtractUInt16(bytes, u64(tails.front().first), m_loc),
			awst::NumericComparison::Eq, u64(head)), m_loc, out);
		Expr start = u64(head);
		for (size_t j = 0; j < tails.size(); ++j)
		{
			Expr end = len(bytes);
			if (j + 1 < tails.size())
			{
				end = pin(out, awst::makeExtractUInt16(bytes, u64(tails[j + 1].first), m_loc));
				failUnless(awst::makeBoolBinOp(cmp(end, awst::NumericComparison::Gte, start),
					awst::BinaryBooleanOperator::And, cmp(end, awst::NumericComparison::Lte, len(bytes)), m_loc), m_loc, out);
			}
			failUnless(validSlice(tails[j].second, bytes, start, end), m_loc, out);
			start = end;
		}
	}

	/// bytes / string / dynamic arrays (length header) and static arrays of dynamic elements.
	void array(awst::WType const* wtype, Expr const& bytes, Statements& out)
	{
		awst::WType const* element = awst::arrayElementType(wtype); // null: a byte
		bool const header = !wtypeAs<awst::ARC4StaticArray>(wtype);
		Expr count, data = bytes;
		if (header)
		{
			failUnless(cmp(len(bytes), awst::NumericComparison::Gte, u64(2)), m_loc, out);
			count = pin(out, awst::makeExtractUInt16(bytes, u64(0), m_loc));
			data = pin(out, awst::makeExtract(bytes, 2, 0, m_loc));
		}
		else count = u64(static_cast<uint64_t>(wtypeAs<awst::ARC4StaticArray>(wtype)->arraySize()));
		if (element == awst::WType::arc4BoolType())
			return failUnless(cmp(len(data), awst::NumericComparison::Eq, awst::makeUInt64BinOp(add(count, u64(7)),
				awst::UInt64BinaryOperator::FloorDiv, u64(8), m_loc)), m_loc, out);
		auto const size = element ? computeEncodedElementSize(element) : EncodedSize::fixed(1);
		if (size.kind == EncodedSize::Kind::Fixed)
			return failUnless(cmp(len(data), awst::NumericComparison::Eq, mul(count, size.bytes)), m_loc, out);
		if (size.kind != EncodedSize::Kind::Dynamic) throw std::logic_error("ARC4 shape: unsupported element");
		// Offsets: the first is the head size, each next one ends the previous element.
		auto start = pin(out, mul(count, 2));
		failUnless(cmp(len(data), awst::NumericComparison::Gte, start), m_loc, out);
		auto index = pin(out, u64(0));
		auto body = awst::makeBlock(m_loc);
		failUnless(cmp(awst::makeExtractUInt16(data, mul(index, 2), m_loc), awst::NumericComparison::Eq, start),
			m_loc, body->body);
		auto end = pin(body->body, awst::makeConditional(cmp(add(index, u64(1)), awst::NumericComparison::Lt, count),
			awst::makeExtractUInt16(data, add(mul(index, 2), u64(2)), m_loc), len(data), awst::WType::uint64Type(), m_loc));
		failUnless(awst::makeBoolBinOp(cmp(end, awst::NumericComparison::Gte, start),
			awst::BinaryBooleanOperator::And, cmp(end, awst::NumericComparison::Lte, len(data)), m_loc), m_loc, body->body);
		failUnless(validSlice(element, data, start, end), m_loc, body->body);
		body->body.push_back(awst::makeAssignmentStatement(start, end, m_loc));
		out.push_back(awst::makeCountedWhile(index, count, std::move(body), m_loc));
		failUnless(cmp(start, awst::NumericComparison::Eq, len(data)), m_loc, out);
	}
};

class Arc4Validator
{
public:
	/// `predicate`: inside a bool helper, a failed check returns false instead of failing.
	Arc4Validator(TypeMapper& types, awst::SourceLocation const& loc, bool predicate = false):
		m_types(types), m_loc(loc), m_predicate(predicate) {}

	/// Whether some ARC4 bit pattern of `wtype` is not a valid `type`.
	bool needed(Type const* type, awst::WType const* wtype) const
	{
		type = underlyingType(type);
		if (typeAs<BoolType>(type)) return wtype == awst::WType::arc4BoolType();
		if (auto const* enumeration = typeAs<EnumType>(type))
		{
			if (wtype == awst::WType::uint64Type()) return true;
			auto const* carrier = wtypeAs<awst::ARC4UIntN>(wtype);
			return carrier && (carrier->n() >= 64 || enumeration->numberOfMembers() < (uint64_t{1} << carrier->n()));
		}
		if (auto integer = SolIntType::fromSol(type))
		{
			if (wtype == awst::WType::uint64Type()) return integer->bits < 64;
			auto const* carrier = wtypeAs<awst::ARC4UIntN>(wtype);
			return carrier && static_cast<unsigned>(carrier->n()) > integer->bits;
		}
		if (auto members = aggregateMembers(type)) return neededAggregate(*members, wtype);
		if (auto const* array = typeAs<ArrayType>(type))
		{
			if (array->isByteArrayOrString()) return false;
			if (isPackedBoolArray(array, wtype)) return array->isDynamicallySized() || array->length() % 8 != 0;
			auto const* element = awst::arrayElementType(wtype);
			return element && needed(array->baseType(), element);
		}
		return false;
	}

	bool neededAggregate(Members const& members, awst::WType const* wtype) const
	{
		auto fields = aggregateFields(wtype, members.size());
		if (!fields) return false;
		// A run of 8k packed bools leaves no padding bits.
		bool found = false;
		walkArc4Head(*fields, [&](uint64_t, size_t, uint64_t bools) { found = found || bools % 8 != 0; return true; },
			[&](size_t i, uint64_t, EncodedSize const&) {
				found = found || needed(members[i], (*fields)[i]);
				return true;
			});
		return found;
	}

	/// A call of the shape's checks on `value`, if any.
	void check(Type const* type, Expr value, Statements& out)
	{
		if (!needed(type, value->wtype)) return;
		auto const* wtype = value->wtype;
		call("v" + shapeKey(type, wtype), wtype, std::move(value), out,
			[&](Expr self, Statements& body) { checks(type, std::move(self), body); });
	}

	void checkAggregate(Members const& members, Expr value, Statements& out)
	{
		if (!neededAggregate(members, value->wtype)) return;
		auto const* wtype = value->wtype;
		call("r" + membersKey(members, wtype), wtype, std::move(value), out,
			[&](Expr self, Statements& body) { aggregateChecks(members, std::move(self), body); });
	}

private:
	TypeMapper& m_types;
	awst::SourceLocation m_loc;
	bool m_predicate;

	void call(std::string const& key, awst::WType const* wtype, Expr value, Statements& out,
		std::function<void(Expr, Statements&)> const& fill)
	{
		auto& arts = m_types.artifacts();
		// Keyed by the wtype instance too: the helper's argument has that type.
		auto const* result = m_predicate ? awst::WType::boolType() : awst::WType::voidType();
		auto const id = outlinedHelper(arts, std::string(m_predicate ? "arc4-test:" : "arc4-check:") + key + "@"
				+ arts.wtypeKey(wtype),
			[&] { return std::string(m_predicate ? "__puyasol_arc4_test_" : "__puyasol_arc4_check_")
				+ std::to_string(arts.bufferSubroutines.size()); },
			{{"__value", wtype, m_loc}}, result, /*_pure=*/false, m_loc,
			[&](awst::Block& body) {
				fill(awst::makeVarExpression("__value", wtype, m_loc), body.body);
				if (m_predicate) body.body.push_back(awst::makeReturnStatement(awst::makeTrue(m_loc), m_loc));
			},
			/*_outline=*/false);
		auto call = awst::makeSubroutineCall(awst::SubroutineID{id}, result, m_loc, {{"__value", std::move(value)}});
		if (m_predicate) require(std::move(call), out);
		else out.push_back(awst::makeExpressionStatement(std::move(call), m_loc));
	}

	std::string shapeKey(Type const* type, awst::WType const* wtype) const
	{
		type = underlyingType(type);
		if (typeAs<BoolType>(type)) return "b";
		if (auto const* enumeration = typeAs<EnumType>(type)) return "e" + std::to_string(enumeration->numberOfMembers());
		if (auto integer = SolIntType::fromSol(type)) return (integer->isSigned ? "i" : "u") + std::to_string(integer->bits);
		if (auto members = aggregateMembers(type)) return membersKey(*members, wtype);
		if (auto const* array = typeAs<ArrayType>(type))
			return "a" + (array->isDynamicallySized() ? std::string("[]") : "[" + array->length().str() + "]")
				+ shapeKey(array->baseType(), awst::arrayElementType(wtype));
		return "_";
	}

	std::string membersKey(Members const& members, awst::WType const* wtype) const
	{
		auto fields = aggregateFields(wtype, members.size());
		std::string key = "(";
		for (size_t i = 0; fields && i < members.size(); ++i)
			key += shapeKey(members[i], (*fields)[i]) + ",";
		return key + ")";
	}

	Expr u64(uint64_t value) const { return awst::makeIntegerConstant(value, m_loc); }
	Expr big(solidity::bigint const& value) const { return awst::makeBiguintConstant(value.str(), m_loc); }
	Expr bytesOf(Expr const& value) const { return awst::makeAsBytes(value, m_loc); }
	void require(Expr condition, Statements& out) const
	{
		if (m_predicate) return failUnless(std::move(condition), m_loc, out);
		out.push_back(awst::makeAssertStatement(std::move(condition), m_loc));
	}
	/// (byte & mask) == 0
	Expr maskedZero(Expr byte, uint64_t mask) const
	{
		return awst::makeNumericCompare(awst::makeUInt64BinOp(std::move(byte), awst::UInt64BinaryOperator::BitAnd,
			u64(mask), m_loc), awst::NumericComparison::Eq, u64(0), m_loc);
	}
	Expr between(Expr value, awst::NumericComparison lowOp, Expr low, awst::NumericComparison highOp, Expr high) const
	{
		return awst::makeBoolBinOp(awst::makeNumericCompare(value, lowOp, std::move(low), m_loc),
			awst::BinaryBooleanOperator::Or, awst::makeNumericCompare(value, highOp, std::move(high), m_loc), m_loc);
	}

	void checks(Type const* type, Expr value, Statements& out)
	{
		type = underlyingType(type);
		auto const* wtype = value->wtype;
		// bool: ARC4's 0x00/0x80 (the low seven bits are padding).
		if (typeAs<BoolType>(type))
			return require(maskedZero(awst::makeBtoi(bytesOf(value), m_loc), 0x7f), out);
		// v < n; an empty revert, not a Panic.
		if (auto const* enumeration = typeAs<EnumType>(type))
		{
			auto number = wtype == awst::WType::uint64Type() ? value : awst::makeBtoi(bytesOf(value), m_loc);
			return require(awst::makeNumericCompare(std::move(number), awst::NumericComparison::Lt,
				u64(enumeration->numberOfMembers()), m_loc), out);
		}
		if (auto integer = SolIntType::fromSol(type))
			return integerChecks(*integer, std::move(value), out);
		if (auto members = aggregateMembers(type))
			return aggregateChecks(*members, std::move(value), out);
		if (auto const* array = typeAs<ArrayType>(type))
		{
			if (isPackedBoolArray(array, wtype)) return boolArrayPadding(array, std::move(value), out);
			auto item = awst::Local::fresh("__abi_item_", "AbiValidation.item", awst::arrayElementType(wtype)).at(m_loc);
			auto loop = awst::makeNode<awst::ForInLoop>(m_loc);
			loop->sequence = std::move(value);
			loop->items = item;
			loop->loopBody = awst::makeBlock(m_loc);
			check(array->baseType(), item, loop->loopBody->body);
			out.push_back(std::move(loop));
			return;
		}
		throw std::logic_error("ARC4 validation: unexpected checked type");
	}

	/// uintN / intN on a wider carrier: in range, or exactly sign-extended.
	void integerChecks(SolIntType const& integer, Expr value, Statements& out)
	{
		unsigned const bits = integer.bits;
		if (value->wtype == awst::WType::uint64Type())
		{
			if (!integer.isSigned)
				return require(awst::makeNumericCompare(value, awst::NumericComparison::Lte,
					u64((uint64_t{1} << bits) - 1), m_loc), out);
			uint64_t const max = (uint64_t{1} << (bits - 1)) - 1;
			return require(between(value, awst::NumericComparison::Lte, u64(max),
				awst::NumericComparison::Gte, u64(~max)), out);
		}
		auto const carrierBits = static_cast<unsigned>(wtypeAs<awst::ARC4UIntN>(value->wtype)->n());
		auto number = awst::makeEvalOnce(awst::makeReinterpretCast(bytesOf(value), awst::WType::biguintType(), m_loc), m_loc);
		if (!integer.isSigned)
			return require(awst::makeNumericCompare(number, awst::NumericComparison::Lt,
				big(solidity::bigint(1) << bits), m_loc), out);
		solidity::bigint const half = solidity::bigint(1) << (bits - 1);
		require(between(number, awst::NumericComparison::Lt, big(half),
			awst::NumericComparison::Gte, big((solidity::bigint(1) << carrierBits) - half)), out);
	}

	/// Struct / tuple: packed bool runs' padding bits, then each checked member.
	void aggregateChecks(Members const& members, Expr value, Statements& out)
	{
		auto fields = aggregateFields(value->wtype, members.size());
		if (!fields) throw std::logic_error("ARC4 validation: aggregate shape mismatch");
		auto const* arc4Struct = wtypeAs<awst::ARC4Struct>(value->wtype);
		walkArc4Head(*fields,
			[&](uint64_t offset, size_t, uint64_t bools) {
				if (bools % 8)
					require(maskedZero(awst::makeIntrinsicCall("getbyte", awst::WType::uint64Type(), m_loc,
						{bytesOf(value), u64(offset + (bools - 1) / 8)}), (uint64_t{1} << (8 - bools % 8)) - 1), out);
				return true;
			},
			[&](size_t i, uint64_t, EncodedSize const& size) {
				if (size.kind != EncodedSize::Kind::Dynamic && size.kind != EncodedSize::Kind::Fixed)
					throw std::logic_error("ARC4 validation: member without a head size");
				auto const* field = (*fields)[i];
				if (!needed(members[i], field)) return true;
				check(members[i], arc4Struct
					? Expr(awst::makeFieldExpression(value, arc4Struct->fields()[i].first, field, m_loc))
					: Expr(awst::makeTupleItem(value, static_cast<int>(i), field, m_loc)), out);
				return true;
			});
	}

	/// bool[N] / bool[]: ARC4 packs the bits; those past the length must be zero.
	void boolArrayPadding(ArrayType const* array, Expr value, Statements& out)
	{
		auto lastByte = [&] {
			return awst::makeIntrinsicCall("getbyte", awst::WType::uint64Type(), m_loc, {bytesOf(value),
				awst::makeUInt64BinOp(awst::makeLen(bytesOf(value), m_loc), awst::UInt64BinaryOperator::Sub, u64(1), m_loc)});
		};
		if (!array->isDynamicallySized())
		{
			uint64_t const used = static_cast<uint64_t>(array->length() % 8);
			return require(maskedZero(lastByte(), (uint64_t{1} << (8 - used)) - 1), out);
		}
		auto used = [&] {
			return awst::makeUInt64BinOp(awst::makeIntrinsicCall("extract_uint16", awst::WType::uint64Type(), m_loc,
				{bytesOf(value), u64(0)}), awst::UInt64BinaryOperator::Mod, u64(8), m_loc);
		};
		auto mask = awst::makeUInt64BinOp(awst::makeUInt64BinOp(u64(1), awst::UInt64BinaryOperator::LShift,
			awst::makeUInt64BinOp(u64(8), awst::UInt64BinaryOperator::Sub, used(), m_loc), m_loc),
			awst::UInt64BinaryOperator::Sub, u64(1), m_loc);
		require(awst::makeBoolBinOp(
			awst::makeNumericCompare(used(), awst::NumericComparison::Eq, u64(0), m_loc),
			awst::BinaryBooleanOperator::Or,
			awst::makeNumericCompare(awst::makeUInt64BinOp(lastByte(), awst::UInt64BinaryOperator::BitAnd,
				std::move(mask), m_loc), awst::NumericComparison::Eq, u64(0), m_loc), m_loc), out);
	}
};

} // namespace

void appendArc4Validation(TypeMapper& types, Type const* type, Expr value,
	awst::SourceLocation const& loc, Statements& out)
{
	if (value) Arc4Validator(types, loc).check(type, std::move(value), out);
}

void appendArc4Validation(TypeMapper& types, Members const& members, Expr tuple,
	awst::SourceLocation const& loc, Statements& out)
{
	if (tuple) Arc4Validator(types, loc).checkAggregate(members, std::move(tuple), out);
}

Expr arc4EncodingValid(TypeMapper& types, Members const& members, awst::WType const* wireType,
	Expr bytes, awst::SourceLocation const& loc)
{
	auto& arts = types.artifacts();
	// The checks follow the Solidity member types, not only the wire type.
	std::string key = "arc4-valid@" + arts.wtypeKey(wireType);
	for (auto const* member: members) key += "@" + member->richIdentifier();
	auto const id = outlinedHelper(arts, key,
		[&] { return "__puyasol_arc4_valid_" + std::to_string(arts.bufferSubroutines.size()); },
		{{"__bytes", awst::WType::bytesType(), loc}}, awst::WType::boolType(), /*_pure=*/false, loc,
		[&](awst::Block& body) {
			auto raw = awst::makeVarExpression("__bytes", awst::WType::bytesType(), loc);
			failUnless(Arc4ShapeCheck(types, loc).valid(wireType, raw), loc, body.body);
			Arc4Validator validator(types, loc, /*predicate=*/true);
			bool const single = members.size() == 1;
			if (single ? validator.needed(members.front(), wireType) : validator.neededAggregate(members, wireType))
			{
				auto wire = awst::makeVarExpression("__wire", wireType, loc);
				body.body.push_back(awst::makeAssignmentStatement(wire, awst::makeARC4FromBytes(raw, wireType, loc), loc));
				if (single) validator.check(members.front(), wire, body.body);
				else validator.checkAggregate(members, wire, body.body);
			}
			body.body.push_back(awst::makeReturnStatement(awst::makeTrue(loc), loc));
		},
		/*_outline=*/false);
	return awst::makeSubroutineCall(awst::SubroutineID{id}, awst::WType::boolType(), loc, {{"__bytes", std::move(bytes)}});
}

} // namespace puyasol::builder
