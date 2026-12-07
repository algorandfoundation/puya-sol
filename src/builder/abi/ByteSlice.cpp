#include "builder/abi/ByteSlice.h"
#include "builder/abi/EvmValueCodec.h"
#include "builder/avm/BuildArtifacts.h"
#include "builder/types/TypeMapper.h"
#include "builder/types/TypeCoercion.h"

namespace puyasol::builder
{

std::shared_ptr<awst::Expression> readPaddedBytes(
	TypeMapper& types,
	std::shared_ptr<awst::Expression> _bytes,
	std::shared_ptr<awst::Expression> _offset,
	std::shared_ptr<awst::Expression> _length, awst::SourceLocation const& _loc)
{
	// This checked/padded slice is used at every calldata load and precompile
	// ingress. Keep its general bounds logic in one generated helper.
	std::string const id = "__puyasol_read_padded_bytes";
	auto call = awst::makeSubroutineCall(awst::SubroutineID{id}, awst::WType::bytesType(), _loc, {
		{std::nullopt, std::move(_bytes)},
		{std::nullopt, TypeCoercion::coerceScalar(std::move(_offset), awst::WType::biguintType(), _loc)},
		{std::nullopt, std::move(_length)}});
	outlinedHelper(types.artifacts(), id, [&] { return id; },
		{{"bytes", awst::WType::bytesType(), _loc}, {"offset", awst::WType::biguintType(), _loc},
			{"length", awst::WType::uint64Type(), _loc}},
		awst::WType::bytesType(), true, _loc, [&](awst::Block& body) {
		auto bytes = awst::makeVarExpression("bytes", awst::WType::bytesType(), _loc);
		auto len = awst::makeVarExpression("length", awst::WType::uint64Type(), _loc);
		auto off = awst::makeVarExpression("offset", awst::WType::biguintType(), _loc);
		auto size = awst::makeLen(bytes, _loc);
		auto start = awst::makeEvalOnce(awst::makeConditional(
			awst::makeNumericCompare(off, awst::NumericComparison::Lt, awst::makeUInt64ToBiguint(size, _loc), _loc),
			awst::makeBiguintToUInt64(off, _loc), size, awst::WType::uint64Type(), _loc), _loc);
		auto available = awst::makeUInt64BinOp(size, awst::UInt64BinaryOperator::Sub, start, _loc);
		auto count = awst::makeEvalOnce(awst::makeConditional(
			awst::makeNumericCompare(len, awst::NumericComparison::Lt, available, _loc),
			len, available, awst::WType::uint64Type(), _loc), _loc);
		auto result = awst::makeConcat(awst::makeExtract3(bytes, start, count, _loc),
			awst::makeBzero(awst::makeUInt64BinOp(len, awst::UInt64BinaryOperator::Sub, count, _loc), _loc), _loc);
		body.body.push_back(awst::makeReturnStatement(std::move(result), _loc));
	});
	return call;
}

std::shared_ptr<awst::Expression> calldataWord(
	TypeMapper& types, std::shared_ptr<awst::Expression> bytes,
	std::shared_ptr<awst::Expression> offset, awst::SourceLocation const& loc)
{
	return awst::makeAsBiguint(readPaddedBytes(types, std::move(bytes), std::move(offset),
		awst::makeIntegerConstant(32, loc), loc), loc);
}

std::shared_ptr<awst::Expression> calldataOffsetWord(
	TypeMapper& types, std::shared_ptr<awst::Expression> bytes,
	std::shared_ptr<awst::Expression> offset, awst::SourceLocation const& loc)
{
	std::string const id = "__puyasol_cd_offset";
	outlinedHelper(types.artifacts(), id, [&] { return id; },
		{{"bytes", awst::WType::bytesType(), loc}, {"offset", awst::WType::uint64Type(), loc}},
		awst::WType::uint64Type(), false, loc, [&](awst::Block& body) {
			auto word = awst::makeEvalOnce(awst::makeExtract3(awst::makeVarExpression("bytes", awst::WType::bytesType(), loc),
				awst::makeVarExpression("offset", awst::WType::uint64Type(), loc), awst::makeIntegerConstant(32, loc), loc), loc);
			auto value = checkedWordToUInt64(std::move(word), "calldata offset exceeds uint64", loc, body.body);
			body.body.push_back(awst::makeReturnStatement(std::move(value), loc));
		}, /*_outline=*/false);
	return awst::makeSubroutineCall(awst::SubroutineID{id}, awst::WType::uint64Type(), loc,
		{{std::nullopt, std::move(bytes)}, {std::nullopt, std::move(offset)}});
}

} // namespace puyasol::builder
