#include "builder/memory/CalldataReference.h"
#include "builder/types/CalldataLocals.h"
#include "builder/ast/calls/SolInternalCall.h"
#include "builder/abi/ByteSlice.h"
#include "builder/abi/EvmAbiDecode.h"
#include "builder/abi/EvmValueCodec.h"
#include "builder/context/ContractContext.h"
#include "builder/calls/CallOperands.h"
#include "builder/solc/SourceAnalysis.h"
#include "builder/solc/SolcFacts.h"
#include "builder/types/TypeCoercion.h"
#include "builder/solc/SolcTypes.h"

#include <libsolidity/ast/AST.h>

namespace puyasol::builder
{
using namespace solidity::frontend;
using Expr = CalldataReference::Expr;
namespace
{
bool narrow(Expr const& coordinate) { return coordinate->wtype == awst::WType::uint64Type(); }
Expr word(uint64_t value, bool narrow, awst::SourceLocation const& loc)
{
	return awst::makeIntegerConstant(value, loc, CalldataLocals::coordinateType(narrow));
}
Expr plus(Expr left, Expr right, awst::SourceLocation const& loc)
{
	if (narrow(left)) return awst::makeUInt64BinOp(std::move(left), awst::UInt64BinaryOperator::Add, std::move(right), loc);
	return awst::makeBigUIntBinOp(std::move(left), awst::BigUIntBinaryOperator::Add, std::move(right), loc);
}
/// A pointer: uint64 coordinates are bounded by the entry and tail checks;
/// Yul-written 256-bit words wrap like EVM arithmetic.
Expr add(Expr left, Expr right, awst::SourceLocation const& loc)
{
	if (narrow(left)) return plus(std::move(left), std::move(right), loc);
	return awst::makeBigUIntBinOp(plus(std::move(left), std::move(right), loc),
		awst::BigUIntBinaryOperator::Mod, makePow256(loc), loc);
}
Expr mul(Expr left, Expr right, awst::SourceLocation const& loc)
{
	if (narrow(left)) return awst::makeUInt64BinOp(std::move(left), awst::UInt64BinaryOperator::Mult, std::move(right), loc);
	return awst::makeBigUIntBinOp(std::move(left), awst::BigUIntBinaryOperator::Mult, std::move(right), loc);
}
/// A Solidity index or bound as a coordinate: one at or past 2^64 is out of
/// range for every narrow reference.
Expr coordinate(ContractContext& ctx, Expression const& expression, bool narrow, awst::SourceLocation const& loc)
{
	auto value = CallOperands::evaluate(ctx, expression, loc);
	if (narrow) return IntCoercion::checkedIndexToUint64(ctx.preEffects(), std::move(value), loc);
	return TypeCoercion::coerceScalar(std::move(value), awst::WType::biguintType(), loc);
}
ArrayType const* arrayType(Type const* type)
{
	if (auto const* slice = typeAs<ArraySliceType>(type)) return &slice->arrayType();
	return typeAs<ArrayType>(type);
}
void require(ContractContext& ctx, Expr condition, awst::SourceLocation const& loc, char const* message)
{
	ctx.queuePreExpression(awst::makeAssert(std::move(condition), loc, message), loc);
}
Expr staticLength(ArrayType const* array, bool narrow, awst::SourceLocation const& loc)
{
	return awst::makeIntegerConstant(array->length().str(), loc, CalldataLocals::coordinateType(narrow));
}
CalldataReference atHead(ContractContext& ctx, Type const* type, Expr data, Expr base, Expr head,
	awst::SourceLocation const& loc)
{
	bool const isNarrow = narrow(head);
	if (!data) data = CalldataLocals::blob(loc);
	CalldataReference result{type, head, nullptr, data};
	if (type->isDynamicallyEncoded())
	{
		// solc's access_calldata_tail validates the tail before exposing its
		// pointer. Static scalar loads instead retain calldataload zero padding.
		auto relative = ctx.emitSequencedOperand({}, isNarrow ? calldataOffsetWord(ctx.typeMapper, data, head, loc)
			: calldataWord(ctx.typeMapper, data, head, loc), true, loc);
		auto end = TypeCoercion::coerceScalar(awst::makeLen(data, loc), head->wtype, loc);
		auto absolute = plus(base, relative, loc);
		require(ctx, awst::makeNumericCompare(plus(absolute, word(type->calldataEncodedTailSize(), isNarrow, loc), loc),
			awst::NumericComparison::Lte, end, loc), loc, "invalid calldata tail");
		result.offset = ctx.emitSequencedOperand({}, absolute, true, loc);
		if (CalldataReference::hasLength(type))
		{
			// solc: a length word above 2^64-1 reverts (calldataOffsetWord asserts it when narrow).
			result.length = ctx.emitSequencedOperand({}, isNarrow ? calldataOffsetWord(ctx.typeMapper, data, result.offset, loc)
				: calldataWord(ctx.typeMapper, data, result.offset, loc), true, loc);
			result.offset = add(result.offset, word(32, isNarrow, loc), loc);
			if (!isNarrow)
				require(ctx, awst::makeNumericCompare(result.length, awst::NumericComparison::Lte,
					awst::makeBiguintConstant("18446744073709551615", loc), loc), loc, "invalid calldata length");
			auto extent = mul(result.length, word(arrayType(type)->calldataStride(), isNarrow, loc), loc);
			require(ctx, awst::makeNumericCompare(plus(result.offset, std::move(extent), loc), awst::NumericComparison::Lte, end, loc),
				loc, "calldata tail too short");
		}
	}
	if (auto const* array = arrayType(type); array && !array->isDynamicallySized())
		result.length = staticLength(array, isNarrow, loc);
	return result;
}
}

bool CalldataReference::hasLength(Type const* type)
{
	for (auto const& [name, part]: type->stackItems()) if (name == "length") return true;
	return false;
}

std::optional<CalldataReference> CalldataReference::local(Context const& scope,
	VariableDeclaration const& declaration, awst::SourceLocation const& loc)
{
	auto const name = scope.awstVarName(declaration);
	if (declaration.referenceLocation() != VariableDeclaration::Location::CallData
		|| !scope.function || !scope.function->hasCalldataFrame
		|| !scope.function->calldataDeclarations.contains(declaration.id())) return std::nullopt;
	bool const isNarrow = scope.function->tr.typeMapper.program().narrowCalldata;
	CalldataReference result{declaration.type(),
		CalldataLocals::offset(name, loc, isNarrow), nullptr,
		CalldataLocals::data(name, loc)};
	if (hasLength(result.type))
		result.length = CalldataLocals::length(name, loc, isNarrow);
	else if (auto const* array = arrayType(result.type))
		result.length = staticLength(array, isNarrow, loc);
	return result;
}

std::optional<CalldataReference> CalldataReference::resolve(ContractContext& ctx,
	Expression const& source, awst::SourceLocation const& loc)
{
	if (!ctx.scope().function || !ctx.scope().function->hasCalldataFrame) return std::nullopt;
	bool const isNarrow = ctx.typeMapper.program().narrowCalldata;
	auto const& node = SolcFacts::unparenthesized(source);
	if (auto const* call = SolcFacts::expressionAs<FunctionCall>(&node);
		call && node.annotation().type->dataStoredIn(DataLocation::CallData))
	{
		if (*call->annotation().kind == FunctionCallKind::TypeConversion && call->arguments().size() == 1)
			if (auto reference = resolve(ctx, *call->arguments().front(), loc))
			{
				reference->type = node.annotation().type;
				return reference;
			}
		if (auto const* function = typeAs<FunctionType>(call->expression().annotation().type);
			function && function->kind() == FunctionType::Kind::Internal)
			return unpack(node.annotation().type, ctx.emitSequencedOperand({},
				SolInternalCall(ctx, *call).toReferenceAwst(), true, loc), loc);
	}
	if (auto const* declaration = SolcFacts::referencedVariable(&node))
		return local(ctx.scope(), *declaration, loc);
	if (auto const* assignment = SolcFacts::expressionAs<Assignment>(&node))
		if (auto const* declaration = SolcFacts::referencedVariable(&assignment->leftHandSide());
			declaration && declaration->referenceLocation() == VariableDeclaration::Location::CallData)
			if (auto reference = resolve(ctx, assignment->rightHandSide(), loc))
			{
				reference->bind(ctx, *declaration, loc);
				return local(ctx.scope(), *declaration, loc);
			}
	if (auto const* conditional = SolcFacts::expressionAs<Conditional>(&node);
		conditional && node.annotation().type->dataStoredIn(DataLocation::CallData))
	{
		auto select = ctx.lowerSelect(*conditional, [&](Expression const& expression) {
			auto reference = resolve(ctx, expression, loc);
			if (!reference) throw std::runtime_error("Cannot resolve conditional calldata reference");
			return reference->pack(loc);
		}, loc);
		return unpack(node.annotation().type, ctx.emitConditional(std::move(select.condition),
			std::move(select.whenTrue), std::move(select.whenFalse), calldataReferenceType(isNarrow), loc), loc);
	}
	if (auto const* member = SolcFacts::expressionAs<MemberAccess>(&node))
	{
		if (auto const* magic = typeAs<MagicType>(member->expression().annotation().type);
			magic && magic->kind() == MagicType::Kind::Message && member->memberName() == "data")
		{
			auto data = ctx.emitSequencedOperand({}, ctx.buildExpr(node), true, loc);
			return CalldataReference{node.annotation().type, word(0, isNarrow, loc),
				TypeCoercion::coerceScalar(awst::makeLen(data, loc), CalldataLocals::coordinateType(isNarrow), loc), data};
		}
		if (auto const* structure = typeAs<StructType>(member->expression().annotation().type))
			if (auto base = resolve(ctx, member->expression(), loc))
				return atHead(ctx, node.annotation().type, base->data, base->offset,
					add(base->offset, word(structure->calldataOffsetOfMember(member->memberName()), narrow(base->offset), loc), loc), loc);
	}
	if (auto const* index = SolcFacts::expressionAs<IndexAccess>(&node); index && index->indexExpression())
		if (auto base = resolve(ctx, index->baseExpression(), loc))
		{
			auto const* array = arrayType(base->type);
			if (!array) return std::nullopt;
			base->offset = ctx.emitSequencedOperand({}, base->offset, true, loc);
			base->length = ctx.emitSequencedOperand({}, base->length, true, loc);
			base->data = ctx.emitSequencedOperand({}, base->data, true, loc);
			bool const baseNarrow = narrow(base->offset);
			auto i = coordinate(ctx, *index->indexExpression(), baseNarrow, loc);
			require(ctx, awst::makeNumericCompare(i, awst::NumericComparison::Lt, base->length, loc), loc, "array index out of bounds");
			auto position = add(base->offset, mul(i, word(array->calldataStride(), baseNarrow, loc), loc), loc);
			auto result = atHead(ctx, node.annotation().type, base->data, base->offset, position, loc);
			result.packedByte = array->isByteArrayOrString();
			return result;
		}
	if (auto const* slice = SolcFacts::expressionAs<IndexRangeAccess>(&node))
		if (auto base = resolve(ctx, slice->baseExpression(), loc))
		{
			base->offset = ctx.emitSequencedOperand({}, base->offset, true, loc);
			base->length = ctx.emitSequencedOperand({}, base->length, true, loc);
			base->data = ctx.emitSequencedOperand({}, base->data, true, loc);
			bool const baseNarrow = narrow(base->offset);
			auto bound = [&](Expression const* expression, Expr fallback) {
				return expression ? coordinate(ctx, *expression, baseNarrow, loc) : fallback;
			};
			auto start = bound(slice->startExpression(), word(0, baseNarrow, loc));
			auto end = bound(slice->endExpression(), base->length);
			require(ctx, awst::makeNumericCompare(start, awst::NumericComparison::Lte, end, loc), loc, "slice starts after end");
			require(ctx, awst::makeNumericCompare(end, awst::NumericComparison::Lte, base->length, loc), loc, "slice exceeds length");
			base->offset = add(base->offset, mul(start, word(arrayType(base->type)->calldataStride(), baseNarrow, loc), loc), loc);
			base->length = baseNarrow ? Expr(awst::makeUInt64BinOp(end, awst::UInt64BinaryOperator::Sub, start, loc))
				: Expr(awst::makeBigUIntBinOp(end, awst::BigUIntBinaryOperator::Sub, start, loc));
			return base;
		}
	return std::nullopt;
}

CalldataReference::Expr CalldataReference::pack(awst::SourceLocation const& loc) const
{
	return awst::makeTupleExpression(calldataReferenceType(narrow(offset)), loc,
		{offset, length ? length : word(0, narrow(offset), loc), data ? data : CalldataLocals::blob(loc)});
}

std::optional<CalldataReference> CalldataReference::unpack(Type const* type, Expr value,
	awst::SourceLocation const& loc)
{
	if (!isCalldataReferenceType(value->wtype)) return std::nullopt;
	bool const isNarrow = value->wtype == calldataReferenceType(true);
	auto const* coordinates = CalldataLocals::coordinateType(isNarrow);
	CalldataReference result{type, awst::makeTupleItem(value, 0, coordinates, loc),
		awst::makeTupleItem(value, 1, coordinates, loc),
		awst::makeTupleItem(value, 2, awst::WType::bytesType(), loc)};
	if (auto const* array = arrayType(type); array && !array->isDynamicallySized())
		result.length = staticLength(array, isNarrow, loc);
	return result;
}

void CalldataReference::bind(ContractContext& ctx, VariableDeclaration const& declaration,
	awst::SourceLocation const& loc) const
{
	auto const name = ctx.scope().awstVarName(declaration);
	// Freeze both coordinates before changing either side of a rebinding.
	auto off = ctx.emitSequencedOperand({}, offset, true, loc);
	auto len = hasLength(declaration.type()) ? ctx.emitSequencedOperand({}, length, true, loc) : nullptr;
	auto bytes = ctx.emitSequencedOperand({}, data ? data : CalldataLocals::blob(loc), true, loc);
	ctx.queuePreEffect(awst::makeAssignmentStatement(
		CalldataLocals::offset(name, loc, narrow(offset)), off, loc));
	if (len) ctx.queuePreEffect(awst::makeAssignmentStatement(
		CalldataLocals::length(name, loc, narrow(offset)), len, loc));
	ctx.queuePreEffect(awst::makeAssignmentStatement(
		CalldataLocals::data(name, loc), bytes, loc));
	ctx.scope().function->calldataDeclarations.insert(declaration.id());
}

Expr CalldataReference::read(ContractContext& ctx, awst::SourceLocation const& loc) const
{
	if (isWordType(type))
	{
		// A narrow coordinate is in bounds (entry and tail checks): a plain slice.
		auto source = data ? data : CalldataLocals::blob(loc);
		auto size = awst::makeIntegerConstant(packedByte ? 1 : 32, loc);
		auto bytes = narrow(offset) ? awst::makeExtract3(std::move(source), offset, std::move(size), loc)
			: readPaddedBytes(ctx.typeMapper, std::move(source), offset, std::move(size), loc);
		if (packedByte) bytes = awst::makeRightPad(std::move(bytes), 31, loc);
		return valueFromEvmWord(ctx.typeMapper, type, std::move(bytes), loc,
			ctx.preEffects(), PaddingPolicy::Validate);
	}
	return readCalldataValue(ctx.typeMapper, data ? data : CalldataLocals::blob(loc), type, offset, length, loc, ctx.preEffects());
}

} // namespace puyasol::builder
