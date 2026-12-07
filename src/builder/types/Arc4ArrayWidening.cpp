#include "builder/types/Arc4ArrayWidening.h"
#include "builder/types/TypeCoercion.h"
#include "builder/types/SolIntType.h"
#include "builder/types/Arc4Defaults.h"
#include "builder/solc/SolcTypes.h"
#include "awst/NameGen.h"

namespace puyasol::builder
{

std::shared_ptr<awst::Expression> tryNarrowUInt64ToArc4UIntN(
	std::shared_ptr<awst::Expression> _value,
	awst::WType const* _targetType,
	awst::SourceLocation const& _loc)
{
	if (_value->wtype != awst::WType::uint64Type()) return nullptr;
	auto const* arc4 = wtypeAs<awst::ARC4UIntN>(_targetType);
	if (!arc4 || arc4->n() >= 64 || arc4->n() % 8 != 0) return nullptr;
	int const bytes = arc4->n() / 8;
	return awst::makeReinterpretCast(
		awst::makeExtract(awst::makeItob(std::move(_value), _loc), 8 - bytes, bytes, _loc),
		_targetType, _loc);
}

std::shared_ptr<awst::Expression> tryConvertArc4Array(
	std::shared_ptr<awst::Expression> _value,
	awst::WType const* _targetType,
	std::vector<std::shared_ptr<awst::Statement>>* _pre,
	awst::SourceLocation const& _loc)
{
	auto const* ss = wtypeAs<awst::ARC4StaticArray>(_value->wtype);
	auto const* sd = wtypeAs<awst::ARC4DynamicArray>(_value->wtype);
	auto const* ts = wtypeAs<awst::ARC4StaticArray>(_targetType);
	auto const* td = wtypeAs<awst::ARC4DynamicArray>(_targetType);
	if ((!ss && !sd) || (!ts && !td) || (sd && ts)) return nullptr;
	// The same layout under another type object: nothing to convert.
	if (awst::structurallyEquivalent(_value->wtype, _targetType)) return nullptr;
	if (ss && ts && ss->arraySize() > ts->arraySize()) return nullptr;
	auto const* sourceElem = ss ? ss->elementType() : sd->elementType();
	auto const* targetElem = ts ? ts->elementType() : td->elementType();
	bool const sameElement = awst::structurallyEquivalent(sourceElem, targetElem);
	if (ss && td) checkedSize<uint16_t>(ss->arraySize(), "ARC4 array length");
	// ConvertArray understands packed bools; a byte stride does not.
	if (sameElement && ss && td)
		return awst::makeConvertArray(std::move(_value), _targetType, _loc);
	auto const sourceStride = computeEncodedElementSize(sourceElem).fixedBytes<int>();
	auto const targetStride = computeEncodedElementSize(targetElem).fixedBytes<int>();
	// Elements without a fixed width need new head/tail offsets, not byte padding: each element is converted on
	// its own and Puya's array encoder lays them out (it also owns packed-bool layout).
	auto element = [&](std::shared_ptr<awst::Expression> const& source, std::shared_ptr<awst::Expression> index) {
		return TypeCoercion::coerceForAssignment(
			awst::makeIndexExpression(source, std::move(index), sourceElem, _loc), targetElem, _loc, _pre);
	};
	if (ss && (!sourceStride || !targetStride) && (ts ? ts->arraySize() : ss->arraySize()) <= 256)
	{
		auto source = awst::makeEvalOnce(std::move(_value), _loc);
		auto result = awst::makeNewArray(_targetType, _loc);
		for (int64_t i = 0; i < (ts ? ts->arraySize() : ss->arraySize()); ++i)
			result->values.push_back(i < ss->arraySize()
				? element(source, awst::makeIntegerConstant(i, _loc))
				: TypeCoercion::makeDefaultValue(targetElem, _loc));
		return result;
	}
	if (td && (!sourceStride || !targetStride))
	{
		// A dynamic target of such elements, from a source too long to unroll or of a length known at run time:
		// each converted element is appended.
		if (!_pre) return nullptr;
		std::string const id = std::to_string(awst::NameGen::next("Arc4ArrayWidening"));
		auto source = awst::makeVarExpression(awst::generatedName("__widen_src") + id, _value->wtype, _loc);
		auto out = awst::makeVarExpression(awst::generatedName("__widen_out") + id, _targetType, _loc);
		auto index = awst::makeVarExpression(awst::generatedName("__widen_i") + id, awst::WType::uint64Type(), _loc);
		_pre->push_back(awst::makeAssignmentStatement(source, std::move(_value), _loc));
		_pre->push_back(awst::makeAssignmentStatement(out, awst::makeNewArray(_targetType, _loc), _loc));
		_pre->push_back(awst::makeAssignmentStatement(index, awst::makeZero(_loc), _loc));
		auto body = awst::makeBlock(_loc);
		std::vector<std::shared_ptr<awst::Statement>> inner;
		auto converted = TypeCoercion::coerceForAssignment(
			awst::makeIndexExpression(source, index, sourceElem, _loc), targetElem, _loc, &inner);
		awst::appendAll(body->body, std::move(inner));
		body->body.push_back(awst::makeExpressionStatement(
			awst::makeArrayPushOne(out, std::move(converted), _targetType, _loc), _loc));
		auto length = ss ? std::shared_ptr<awst::Expression>{awst::makeIntegerConstant(ss->arraySize(), _loc)}
			: std::shared_ptr<awst::Expression>{awst::makeArrayLength(source, awst::WType::uint64Type(), _loc)};
		_pre->push_back(awst::makeCountedWhile(index, std::move(length), std::move(body), _loc));
		return out;
	}
	if (sameElement && ss && ts && sourceStride)
		return awst::makeReinterpretCast(awst::makeRightPad(
			awst::makeAsBytes(std::move(_value), _loc), EncodedSize::fixed(*sourceStride)
				.times(ts->arraySize() - ss->arraySize()).fixedBytes<int>().value(), _loc),
			_targetType, _loc);

	// Fixed-width elements: a short static source is unrolled, anything else (a dynamic source, a long static one,
	// an integer widening over more than four elements) goes through the stride loop, which converts each element
	// with the scalar/aggregate converter. solc checked that the element converts implicitly.
	auto const sourceInt = SolIntType::fromArc4(sourceElem);
	auto const targetInt = SolIntType::fromArc4(targetElem);
	bool const integerWiden = sourceInt && targetInt && sourceInt->bits < targetInt->bits
		&& sourceInt->isSigned == targetInt->isSigned;
	bool const unroll = ss && ss->arraySize() <= 256
		&& (ss->arraySize() <= 4 || !integerWiden || !_pre);
	if (!sourceStride || !targetStride || (!unroll && !_pre))
		return nullptr;
	unsigned const stride = *sourceStride;
	auto convert = [&](std::shared_ptr<awst::Expression> bytes) {
		return awst::makeAsBytes(TypeCoercion::coerceForAssignment(
			awst::makeReinterpretCast(std::move(bytes), sourceElem, _loc), targetElem, _loc), _loc);
	};
	auto padTail = [&](std::shared_ptr<awst::Expression> bytes) {
		if (ss && ts && ts->arraySize() > ss->arraySize())
			bytes = awst::makeRightPad(std::move(bytes),
				EncodedSize::fixed(*targetStride).times(ts->arraySize() - ss->arraySize())
					.fixedBytes<int>().value(), _loc);
		return awst::makeReinterpretCast(std::move(bytes), _targetType, _loc);
	};
	if (unroll)
	{
		auto source = awst::makeEvalOnce(awst::makeAsBytes(std::move(_value), _loc), _loc);
		std::vector<uint8_t> header;
		if (td) header = {static_cast<uint8_t>(ss->arraySize() >> 8),
			static_cast<uint8_t>(ss->arraySize())};
		std::shared_ptr<awst::Expression> bytes = awst::makeBytesConstant(std::move(header), _loc);
		for (int64_t i = 0; i < ss->arraySize(); ++i)
			bytes = awst::makeConcat(std::move(bytes),
				convert(awst::makeExtract(source, checkedSize<int>(i * stride, "array element offset"), stride, _loc)), _loc);
		return padTail(std::move(bytes));
	}

	std::string const id = std::to_string(awst::NameGen::next("Arc4ArrayWidening"));
	auto bytesVar = [&](std::string const& suffix) {
		return awst::makeVarExpression(awst::generatedName("__widen_") + suffix + id, awst::WType::bytesType(), _loc);
	};
	auto index = [&]() {
		return awst::makeVarExpression(awst::generatedName("__widen_i") + id, awst::WType::uint64Type(), _loc);
	};
	_pre->push_back(awst::makeAssignmentStatement(
		bytesVar("src"), awst::makeAsBytes(std::move(_value), _loc), _loc));
	auto length = ss ? awst::makeIntegerConstant(ss->arraySize(), _loc)
		: std::shared_ptr<awst::Expression>{awst::makeExtractUInt16(bytesVar("src"), awst::makeZero(_loc), _loc)};
	std::shared_ptr<awst::Expression> header = td
		? awst::makeExtract(awst::makeItob(length, _loc), 6, 2, _loc)
		: std::shared_ptr<awst::Expression>{awst::makeBytesConstant({}, _loc)};
	_pre->push_back(awst::makeAssignmentStatement(bytesVar("out"), std::move(header), _loc));
	_pre->push_back(awst::makeAssignmentStatement(index(), awst::makeZero(_loc), _loc));
	auto body = awst::makeBlock(_loc);
	auto offset = awst::makeUInt64BinOp(index(), awst::UInt64BinaryOperator::Mult,
		awst::makeIntegerConstant(stride, _loc), _loc);
	if (sd) offset = awst::makeUInt64BinOp(std::move(offset), awst::UInt64BinaryOperator::Add,
		awst::makeIntegerConstant(2, _loc), _loc);
	body->body.push_back(awst::makeAssignmentStatement(bytesVar("out"),
		awst::makeConcat(bytesVar("out"), convert(awst::makeExtract3(
			bytesVar("src"), std::move(offset), awst::makeIntegerConstant(stride, _loc), _loc)), _loc), _loc));
	_pre->push_back(awst::makeCountedWhile(index(), std::move(length), std::move(body), _loc));
	return padTail(bytesVar("out"));
}

} // namespace puyasol::builder
