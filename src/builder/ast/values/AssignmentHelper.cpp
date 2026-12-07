/// @file AssignmentHelper.cpp
/// Compound assignment via builder pattern + ARC4 encoding of stored values.

#include "builder/ast/values/AssignmentHelper.h"
#include "builder/ast/values/SolValueBuilders.h"
#include "builder/avm/BuilderOps.h"
#include "Logger.h"
#include "builder/types/Arc4ArrayWidening.h"
#include "builder/types/Arc4Defaults.h"
#include "builder/types/TypeCoercion.h"
#include "builder/types/TypeMapper.h"
#include "builder/solc/SolcTypes.h"
#include "awst/NameGen.h"

#include <libsolidity/ast/TypeProvider.h>
#include <libsolidity/ast/Types.h>

namespace puyasol::builder
{

std::shared_ptr<awst::Expression> AssignmentHelper::computeCompound(
	ContractContext& _ctx,
	solidity::frontend::Token _op,
	solidity::frontend::Type const* _targetSolType,
	std::shared_ptr<awst::Expression> _current,
	solidity::frontend::Type const* _rhsSolType,
	std::shared_ptr<awst::Expression> _rhs,
	awst::SourceLocation const& _loc)
{
	if (auto binOp = binaryOpFor(_op))
		if (auto result = binaryOperation(_ctx, _targetSolType, _current, _rhsSolType, _rhs, *binOp, _loc))
			return result;
	Logger::instance().error(std::string("internal: no builder for compound operator ")
		+ solidity::langutil::TokenTraits::toString(_op), _loc);
	return _current;
}

std::shared_ptr<awst::Expression> AssignmentHelper::arc4EncodeForType(
	ContractContext& _ctx,
	std::shared_ptr<awst::Expression> _value,
	awst::WType const* _target,
	awst::SourceLocation const& _loc)
{
	// Skip encode if types match structurally (TypeMapper may not intern pointers;
	// double-encoding would corrupt an ARC4 aggregate).
	if (_value->wtype == _target || !builder::isArc4EncodedType(_target)
		|| awst::structurallyEquivalent(_value->wtype, _target))
		return _value;

	// Full recursive values and their finite projections have the same solc
	// identity, but different encodings. Repack their fields/elements instead
	// of retagging bytes or leaking a projection into the full-type cache.
	auto const* sourceSol = _ctx.typeMapper.solcAggregateFor(_value->wtype);
	auto const* targetSol = _ctx.typeMapper.solcAggregateFor(_target);
	using solidity::frontend::TypeProvider;
	using solidity::frontend::DataLocation;
	if (sourceSol && targetSol
		&& *TypeProvider::withLocationIfReference(DataLocation::Memory, sourceSol)
			== *TypeProvider::withLocationIfReference(DataLocation::Memory, targetSol))
	{
		if (auto const* targetStruct = wtypeAs<awst::ARC4Struct>(_target))
		{
			auto source = awst::makeEvalOnce(std::move(_value), _loc);
			auto result = awst::makeNewStruct(_target, _loc);
			for (auto const& [name, type]: targetStruct->fields())
			{
				auto const* fieldType = awst::structFieldType(source->wtype, name);
				solAssert(fieldType, "struct conversion: the source has no field `" + name + "`");
				std::shared_ptr<awst::Expression> field = awst::makeFieldExpression(source, name, fieldType, _loc);
				// An opaque recursive field stores the complete encoded subtree.
				if (type == awst::WType::bytesType() && isArc4EncodedType(fieldType))
					field = awst::makeAsBytes(std::move(field), _loc);
				else if (fieldType == awst::WType::bytesType() && isArc4EncodedType(type))
					field = awst::makeReinterpretCast(std::move(field), type, _loc);
				else
					field = arc4EncodeForType(_ctx, std::move(field), type, _loc);
				result->values.emplace(name, std::move(field));
			}
			return result;
		}
		auto const* targetElement = awst::arrayElementType(_target);
		auto const* sourceElement = awst::arrayElementType(_value->wtype);
		if (targetElement && sourceElement)
		{
			if (auto const* literal = dynamic_cast<awst::NewArray const*>(_value.get()))
			{
				auto result = awst::makeNewArray(_target, _loc);
				for (auto const& element: literal->values)
					result->values.push_back(arc4EncodeForType(_ctx, element, targetElement, _loc));
				return result;
			}
			std::string const id = std::to_string(awst::NameGen::next("RecursiveProjection"));
			auto const* arrayType = _ctx.typeMapper.createType<awst::ARC4DynamicArray>(targetElement);
			auto result = awst::makeVarExpression(awst::generatedName("__projection_out_") + id, arrayType, _loc);
			_ctx.queuePreEffect(awst::makeAssignmentStatement(
				result, awst::makeNewArray(arrayType, _loc), _loc));
			auto item = awst::makeVarExpression(awst::generatedName("__projection_item_") + id, sourceElement, _loc);
			auto lowered = _ctx.lowerOperand([&] {
				return arc4EncodeForType(_ctx, item, targetElement, _loc);
			});
			auto loop = awst::makeNode<awst::ForInLoop>(_loc);
			loop->sequence = std::move(_value);
			loop->items = std::move(item);
			loop->loopBody = awst::makeBlock(_loc);
			loop->loopBody->body = std::move(lowered.effects.pre);
			loop->loopBody->body.push_back(awst::makeExpressionStatement(
				awst::makeArrayPushOne(result, std::move(lowered.value), arrayType, _loc), _loc));
			solAssert(lowered.effects.post.empty(), "an array element's conversion left statements to run after it");
			_ctx.queuePreEffect(std::move(loop));
			return awst::makeConvertArray(std::move(result), _target, _loc);
		}
	}

	// A string literal as raw bytes, so it can be ARC4-encoded or stored as byte array elements.
	if (auto const* literal = dynamic_cast<awst::StringConstant const*>(_value.get()))
		_value = awst::makeBytesConstant(std::vector<uint8_t>(literal->value.begin(), literal->value.end()), _loc);

	// Representation-only callers share the conversion emitter used by the
	// typed convertValue. No speculative source bindings on a failed match.
	if (awst::arrayElementType(_value->wtype) && awst::arrayElementType(_target))
		return builder::TypeCoercion::coerceForAssignment(
			std::move(_value), _target, _loc, &_ctx.preEffects());

	// Native signed values use canonical 256-bit two's complement, while a
	// signed ARC4 field carries only its declared N bits. Puya's uintN encoder
	// checks overflow, so strip the sign fill before encoding that wire value.
	if (auto const* integer = wtypeAs<awst::ARC4UIntN>(_target);
		integer && integer->isSigned() && integer->n() < 256
		&& _value->wtype == awst::WType::biguintType())
		_value = builder::IntCoercion::maskUnsignedToWidth(std::move(_value), integer->n(), _loc);

	// Narrowing: uint64 → arc4.uintN (N < 64).
	if (auto narrowed = builder::tryNarrowUInt64ToArc4UIntN(
			_value, _target, _loc))
		return narrowed;

	// bytes/string → dynamic ARC4 byte-array (arc4.string / arc4.dynamic_bytes / uint8[]):
	// puya rejects makeARC4Encode(bytes, arc4.string) ("cannot encode bytes to (len+utf8[])").
	// Build [uint16 len][raw bytes] directly and reinterpret.
	// e.g. `string[] s; s[0] = "hi"` hits this path.
	// (Inverse of the abi.encode string-element fix in encodeFromArc4Bytes.)
	if (_target->kind() == awst::WTypeKind::ARC4DynamicArray
		&& _value->wtype && _value->wtype->kind() == awst::WTypeKind::Bytes)
	{
		auto const* da = static_cast<awst::ARC4DynamicArray const*>(_target);
		if (da->elementType()
			&& ::puyasol::builder::computeEncodedElementSize(da->elementType()).fixedBytes() == 1)
			return awst::makeArc4DynamicBytes(std::move(_value), _target, _loc);
	}

	// Fixed bytes / function pointers already have the static array's byte encoding.
	if (_target->kind() == awst::WTypeKind::ARC4StaticArray
		&& _value->wtype->kind() == awst::WTypeKind::Bytes)
		return awst::makeARC4FromBytes(std::move(_value), _target, _loc);
	return awst::makeARC4Encode(std::move(_value), _target, _loc);
}

} // namespace puyasol::builder
