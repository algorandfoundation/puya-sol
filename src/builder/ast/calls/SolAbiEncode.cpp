#include "builder/ast/calls/SolAbiEncode.h"
#include "Logger.h"
#include "builder/ast/MemoryOperand.h"
#include "builder/ast/ResolvedOperand.h"
#include "builder/memory/MemoryReference.h"
#include "awst/NameGen.h"
#include "builder/ast/exprs/SolIndexAccess.h"
#include "builder/ast/SolMemberAccess.h"
#include "builder/memory/EvmAbiMemoryEncode.h"
#include "builder/abi/EvmValueCodec.h"
#include "builder/memory/EvmMemoryCodec.h"
#include "builder/solc/SolcFacts.h"
#include "builder/types/ConversionPlan.h"
#include "builder/storage/slot/EvmSlotLowering.h"
#include "builder/types/TypeMapper.h"
#include "builder/memory/EvmMemoryAccess.h"
#include "builder/solc/SolcTypes.h"

#include <libsolidity/ast/TypeProvider.h>
#include <algorithm>

namespace puyasol::builder
{
using namespace solidity::frontend;

namespace
{
/// An operand encoded as `_encoded` decodes as `_parameter` to its own value.
bool decodesAs(Type const* _encoded, Type const* _parameter)
{
	auto memory = [](Type const* type) { return TypeProvider::withLocationIfReference(DataLocation::Memory, type); };
	if (*memory(_encoded) == *memory(_parameter)) return true;
	auto address = [](Type const* type) { return typeAs<AddressType>(type) || typeAs<ContractType>(type); };
	if (address(_encoded) && address(_parameter)) return true;
	bool const sameKind = (typeAs<IntegerType>(_encoded) && typeAs<IntegerType>(_parameter))
		|| (typeAs<FixedBytesType>(_encoded) && typeAs<FixedBytesType>(_parameter));
	return sameKind && _encoded->isImplicitlyConvertibleTo(*_parameter);
}

/// `X.f.selector` (a function or public getter, not an error or a runtime
/// pointer): the expression `.selector` reads, else null.
Expression const* staticFunctionSelector(Expression const& _argument)
{
	auto const* member = SolcFacts::expressionAs<MemberAccess>(&_argument);
	if (!member || member->memberName() != "selector")
		return nullptr;
	auto const* type = member->expression().annotation().type;
	if (auto const* meta = typeAs<TypeType>(type)) type = meta->actualType();
	auto const* function = typeAs<FunctionType>(type);
	if (!function || !function->hasDeclaration())
		return nullptr;
	auto const& declaration = function->declaration();
	bool const named = dynamic_cast<FunctionDefinition const*>(&declaration)
		|| dynamic_cast<VariableDeclaration const*>(&declaration);
	return named ? &member->expression() : nullptr;
}
}

std::shared_ptr<awst::Expression> SolAbiEncode::toAwst()
{
	return build(false);
}

std::shared_ptr<awst::Expression> SolAbiEncode::toReferenceAwst()
{
	return build(true);
}

std::shared_ptr<awst::Expression> SolAbiEncode::toRouteAwst(
	std::vector<Type const*> const& _parameters, std::vector<std::shared_ptr<awst::Expression>>& _values)
{
	return build(false, &_parameters, &_values);
}

namespace
{
/// The word-level emitters one encoding shares.
struct Words
{
	using Expr = std::shared_ptr<awst::Expression>;
	ContractContext& ctx;
	awst::SourceLocation const& loc;
	std::vector<std::shared_ptr<awst::Statement>>& out;
	Expr u64(uint64_t n) const { return awst::makeIntegerConstant(n, loc); }
	Expr add(Expr a, Expr b) const
	{
		return awst::makeUInt64BinOp(std::move(a), awst::UInt64BinaryOperator::Add, std::move(b), loc);
	}
	Expr sub(Expr a, Expr b) const
	{
		return awst::makeUInt64BinOp(std::move(a), awst::UInt64BinaryOperator::Sub, std::move(b), loc);
	}
	Expr word(Expr n) const { return awst::makeUInt64Word(std::move(n), loc); }
	void write(Expr at, Expr bytes, bool unaligned = true) const
	{
		EvmMemoryAccess::writeMemWordDirect(ctx.typeMapper, std::move(at), std::move(bytes), loc, out, unaligned);
	}
	Expr pin(Expr value) const { return ctx.emitSequencedOperand({}, std::move(value), true, loc); }
};
} // namespace

struct SolAbiEncode::Encoding
{
	using Expr = std::shared_ptr<awst::Expression>;
	Encoding(FunctionType::Kind _kind, std::vector<std::shared_ptr<awst::Statement>>& _out): kind(_kind), out(_out) {}
	FunctionType::Kind kind;
	bool reference = false;
	bool packed = false; ///< abi.encodePacked, bytes.concat, string.concat
	bool hasSelector = false; ///< abi.encodeCall, abi.encodeWithSelector, abi.encodeWithSignature
	bool bounded = false; ///< the size follows from the types alone
	bool valueEncoding = false; ///< bounded, and raw memory addresses are unobservable
	std::vector<std::shared_ptr<awst::Statement>>& out; ///< the statements that precede the expression
	Arguments arguments; ///< the operands' sources
	std::vector<Type const*> types; ///< the operands' encoding types
	std::vector<MemoryEncodeOperand> operands;
	Expr selector, signature;
	Type const* signatureType = nullptr;
	bool signatureInMemory = false, signatureCaptured = false;

	/// A storage aggregate beside an argument that runs code is read once every
	/// argument ran (solc encodes then): its handle is captured instead.
	bool capturesStorage(Expression const& _source) const
	{
		return ResolvedOperand::namesStorageAggregate(_source)
			&& std::any_of(arguments.begin(), arguments.end(),
				[&](auto const& _other) { return _other.get() != &_source && SolcFacts::mayRunCode(*_other); });
	}
};

namespace
{
std::shared_ptr<awst::Expression> captureSlot(ContractContext& _ctx, Context& _scope, awst::SourceLocation const& _loc,
	Expression const& _source, bool& _captured)
{
	if (auto slot = ResolvedOperand(_ctx, _scope, SolcFacts::unparenthesized(_source), _loc).slot(false))
		return slot;
	_captured = false; // already reported; falls back to the value
	return nullptr;
}
} // namespace

std::shared_ptr<awst::Expression> SolAbiEncode::build(bool reference,
	std::vector<Type const*> const* _parameters, std::vector<std::shared_ptr<awst::Expression>>* _values)
{
	auto encoding = planEncoding(reference);
	evaluateSelector(encoding);
	captureOperands(encoding, _parameters, _values);
	// All argument effects precede encoding. Keep pointers captured above but
	// read their contents now, so a later argument's mutation remains visible.
	if (encoding.valueEncoding)
		return encodeValue(encoding);
	return encodeArena(encoding);
}

SolAbiEncode::Encoding SolAbiEncode::planEncoding(bool _reference)
{
	using Kind = FunctionType::Kind;
	auto const kind = dynamic_cast<FunctionType const&>(*m_call.expression().annotation().type).kind();
	Encoding encoding(kind, m_ctx.preEffects());
	encoding.reference = _reference;
	encoding.packed = kind == Kind::ABIEncodePacked || kind == Kind::BytesConcat || kind == Kind::StringConcat;
	if (kind == Kind::ABIEncodePacked && m_ctx.typeMapper.profile().addressWidth() == AddressWidth::Account)
		for (auto const& argument: m_call.arguments())
			// Through a user-defined value type too (`type Addr is address`): it encodes as what it wraps.
			if (auto const* type = underlyingType(argument->annotation().type);
				typeAs<AddressType>(type) || typeAs<ContractType>(type))
				Logger::instance().error("abi.encodePacked(address): an address is the 32-byte AVM account under "
					"the ARC-4 profile, with no 20-byte packed form (--contract-abi evm gives 160-bit "
					"addresses)", m_loc);
	encoding.hasSelector = kind == Kind::ABIEncodeCall || kind == Kind::ABIEncodeWithSelector || kind == Kind::ABIEncodeWithSignature;
	encoding.bounded = SolcFacts::isBoundedMemoryEncoding(m_call);
	encoding.valueEncoding = encoding.bounded && !m_ctx.preserveMemoryObjects();
	return encoding;
}

void SolAbiEncode::evaluateSelector(Encoding& e)
{
	using Expr = std::shared_ptr<awst::Expression>;
	using Kind = FunctionType::Kind;
	Words const w{m_ctx, m_loc, e.out};
	if (e.kind == Kind::ABIEncodeCall)
	{
		AbiCall facts(m_call);
		e.selector = w.pin(SolMemberAccess::selectorOf(m_ctx, *facts.target, awst::WType::bytesType(), m_loc, true));
		e.arguments = facts.arguments;
		e.types = facts.type->parameterTypes();
		return;
	}
	e.arguments.assign(m_arguments.begin() + (e.hasSelector ? 1 : 0), m_arguments.end());
	if (e.kind == Kind::ABIEncodeWithSelector)
	{
		// `X.f.selector` written here is solc's selector, as in abi.encodeCall,
		// so the payload is EVM calldata in the ARC4 profile too.
		if (auto const* named = staticFunctionSelector(*m_arguments[0]))
			e.selector = w.pin(SolMemberAccess::selectorOf(m_ctx, *named, awst::WType::bytesType(), m_loc, true));
		else
		{
			auto const* type = TypeProvider::fixedBytes(4);
			e.selector = w.pin(convertValue(m_arguments[0]->annotation().type, type, m_ctx.typeMapper.map(type),
				ConversionContext::AbiArgument, CallOperands::evaluate(m_ctx, *m_arguments[0], m_loc), m_loc));
		}
	}
	else if (e.kind == Kind::ABIEncodeWithSignature)
	{
		e.signatureType = m_arguments[0]->annotation().type;
		if (auto const* literal = typeAs<StringLiteralType>(e.signatureType))
			e.selector = awst::makeBytesConstant(SolcFacts::externalSelector(literal->value()), m_loc, awst::BytesEncoding::Base16);
		else
		{
			e.signatureInMemory = e.signatureType->dataStoredIn(DataLocation::Memory);
			e.signatureCaptured = e.capturesStorage(*m_arguments[0]);
			e.signature = CallOperands::evaluate(m_ctx, *m_arguments[0], m_loc, [&]() -> Expr {
				if (e.signatureInMemory)
					return ResolvedOperand(m_ctx, m_scope, *m_arguments[0], m_loc).address(e.signatureType).offset;
				if (e.signatureCaptured)
					if (auto slot = captureSlot(m_ctx, m_scope, m_loc, *m_arguments[0], e.signatureCaptured)) return slot;
				return EvmSlotLowering::materializeRefValue(m_ctx, m_ctx.buildExpr(*m_arguments[0]),
					e.signatureType, awst::WType::stringType(), m_loc);
			});
		}
	}
	for (auto const& argument: e.arguments)
	{
		auto const* type = argument->annotation().type;
		if (auto const* mobile = type->mobileType()) type = mobile;
		e.types.push_back(type);
	}
}

void SolAbiEncode::captureOperands(Encoding& e, std::vector<Type const*> const* _parameters,
	std::vector<std::shared_ptr<awst::Expression>>* _values)
{
	using Expr = std::shared_ptr<awst::Expression>;
	Words const w{m_ctx, m_loc, e.out};
	std::vector<bool> storageCaptured(e.arguments.size());
	for (size_t i = 0; i < e.arguments.size(); ++i)
	{
		auto const& source = *e.arguments[i];
		auto const* sourceType = source.annotation().type;
		bool memory = !sourceType->isValueType() && sourceType->dataStoredIn(DataLocation::Memory)
			&& !(e.valueEncoding && i + 1 == e.arguments.size());
		bool literal = typeAs<StringLiteralType>(sourceType);
		bool captured = e.capturesStorage(source);
		auto value = CallOperands::evaluate(m_ctx, source, m_loc, [&]() -> Expr {
			if (memory) return ResolvedOperand(m_ctx, m_scope, source, m_loc).address(sourceType).offset;
			if (captured)
				if (auto slot = captureSlot(m_ctx, m_scope, m_loc, source, captured)) return slot;
			auto const* target = m_ctx.typeMapper.map(e.types[i]);
			if (literal && typeAs<ArrayType>(e.types[i]))
				return awst::makeReinterpretCast(m_ctx.buildExpr(source), target, m_loc);
			return EvmSlotLowering::convertOperand(m_ctx, m_scope, m_ctx.buildExpr(source), sourceType, e.types[i],
				target, ConversionContext::AbiArgument, m_loc);
		});
		storageCaptured[i] = captured;
		e.operands.push_back({memory ? sourceType : e.types[i], e.types[i], std::move(value), memory, literal});
	}
	for (size_t i = 0; i < e.arguments.size(); ++i)
		if (storageCaptured[i])
		{
			auto const* sourceType = e.arguments[i]->annotation().type;
			auto const* target = m_ctx.typeMapper.map(e.types[i]);
			e.operands[i].value = EvmSlotLowering::convertOperand(m_ctx, m_scope, std::move(e.operands[i].value),
				sourceType, e.types[i], target, ConversionContext::AbiArgument, m_loc);
		}
	// A native route takes the operands themselves, not a decode of the EVM
	// words just encoded from them. Memory is read once all ran.
	if (_parameters && e.operands.size() == _parameters->size()
		&& std::equal(e.operands.begin(), e.operands.end(), _parameters->begin(),
			[](auto const& operand, auto const* parameter) { return decodesAs(operand.encodingType, parameter); }))
		for (size_t i = 0; i < e.operands.size(); ++i)
		{
			auto const& operand = e.operands[i];
			auto const* parameter = (*_parameters)[i];
			auto value = operand.memory
				? w.pin(MemoryReference::readArenaValue(m_ctx, operand.value, operand.sourceType, m_loc)) : operand.value;
			_values->push_back(convertValue(operand.sourceType, parameter, m_ctx.typeMapper.map(parameter),
				ConversionContext::AbiArgument, std::move(value), m_loc, &e.out));
		}
}

void SolAbiEncode::hashSignature(Encoding& e, std::shared_ptr<awst::Expression> _temporary)
{
	Words const w{m_ctx, m_loc, e.out};
	auto bytes = e.signatureInMemory ? MemoryReference::readArenaValue(m_ctx, e.signature, e.signatureType, m_loc)
		: e.signatureCaptured ? EvmSlotLowering::materializeRefValue(m_ctx, m_scope, e.signature, e.signatureType,
			awst::WType::stringType(), m_loc)
		: e.signature;
	bytes = w.pin(awst::makeAsBytes(std::move(bytes), m_loc));
	if (_temporary)
	{
		// Legacy hashes a packed copy above the committed result without
		// advancing the FMP. Its writes remain observable to assembly.
		EvmMemoryAccess::writeMemFixedDirect(m_ctx.typeMapper, _temporary, bytes, m_loc, e.out);
		w.write(w.add(_temporary, awst::makeLen(bytes, m_loc)), awst::makeBzero(32, m_loc));
	}
	e.selector = w.pin(awst::makeExtract(awst::makeKeccak256(std::move(bytes), m_loc), 0, 4, m_loc));
}

std::shared_ptr<awst::Expression> SolAbiEncode::encodeValue(Encoding& e)
{
	using Expr = std::shared_ptr<awst::Expression>;
	// Size proof is independent of memory identity. Arguments have all run;
	// materialize retained pointers now so later argument mutations stay visible.
	if (e.signature) hashSignature(e, nullptr);
	std::vector<Expr> values;
	for (auto const& operand: e.operands)
	{
		auto value = operand.value;
		if (operand.memory)
			value = convertValue(operand.sourceType, operand.encodingType, m_ctx.typeMapper.map(operand.encodingType),
				ConversionContext::AbiArgument, MemoryReference::readArenaValue(
					m_ctx, value, operand.sourceType, m_loc), m_loc, &e.out);
		values.push_back(std::move(value));
	}
	Expr encoded;
	if (!e.packed) encoded = encodeEvmAbi(m_ctx.typeMapper, e.types, std::move(values), m_loc, e.out);
	else
	{
		encoded = awst::makeBytesConstant({}, m_loc);
		for (size_t i = 0; i < values.size(); ++i)
		{
			auto const* type = underlyingType(e.types[i]);
			auto value = std::move(values[i]);
			if (isWordType(type))
			{
				auto width = type->fullEncodingType(false, true, true)->calldataEncodedSize(false);
				value = valueToEvmWord(m_ctx.typeMapper, type, std::move(value), m_loc);
				if (width < 32) value = awst::makeExtract(std::move(value), type->leftAligned() ? 0 : 32 - width, width, m_loc);
			}
			else if (auto const* array = typeAs<ArrayType>(type); e.operands[i].literal
				|| (array && array->isByteArrayOrString() && e.arguments[i]->annotation().type->dataStoredIn(DataLocation::CallData)))
				value = awst::makeAsBytes(std::move(value), m_loc);
			else value = encodeEvmAbi(m_ctx.typeMapper, {type}, {std::move(value)}, m_loc, e.out);
			encoded = awst::makeConcat(std::move(encoded), std::move(value), m_loc);
		}
	}
	if (e.hasSelector) encoded = awst::makeConcat(e.selector, std::move(encoded), m_loc);
	if (!e.reference) return encoded;
	// Alias/return conventions may still require an arena object even when
	// raw addresses are unobservable. Store the bounded result in one pass.
	auto reference = spillEvmMemoryValue(m_ctx.typeMapper, m_solType, std::move(encoded),
		awst::NameGen::local("__abi_result_", "SolAbiEncode"), m_loc, e.out, OneValue::builtFrom(m_ctx.typeMapper, m_call));
	if (!reference) throw std::logic_error("Cannot preserve bounded ABI encoding reference");
	return reference;
}

std::shared_ptr<awst::Expression> SolAbiEncode::encodeArena(Encoding& e)
{
	using Expr = std::shared_ptr<awst::Expression>;
	Words const w{m_ctx, m_loc, e.out};
	if (e.signature && m_ctx.viaIRSequencing()) hashSignature(e, nullptr);
	int id = awst::NameGen::next("SolAbiEncode");
	std::string name = awst::generatedName("__abi_result_") + std::to_string(id);
	Expr base = awst::makeVarExpression(name, awst::WType::uint64Type(), m_loc);
	awst::appendAll(e.out, EvmMemoryAccess::emitMemoryAlloc(m_ctx.typeMapper, w.u64(0), name, m_loc));
	auto payload = w.add(base, w.u64(32));
	if (e.hasSelector && m_ctx.viaIRSequencing())
		w.write(payload, awst::makeConcat(e.selector, awst::makeBzero(28, m_loc), m_loc));
	// Scalar/literal operands cannot alias the output. Reuse the bytes being
	// written for this immediate consumer, while preserving every arena effect.
	Expr forwarded;
	// Raw writers can forge FMP below 0x80: the final header/FMP stores can
	// then overlap the encoded payload. Such contexts must read the final arena.
	bool const forward = !e.reference && e.bounded && !m_ctx.rawMemoryWriterInContext()
		&& std::all_of(e.operands.begin(), e.operands.end(), [](auto const& operand) {
			return !operand.memory && (operand.literal || isWordType(underlyingType(operand.encodingType)));
		});
	auto end = encodeEvmAbiToMemory(m_ctx.typeMapper, std::move(e.operands),
		w.add(base, w.u64(e.hasSelector ? 36 : 32)), e.packed, m_loc, e.out, forward ? &forwarded : nullptr);
	end = w.pin(std::move(end));
	// Legacy solc reloads FMP after encoding: a forged allocation overlapping
	// 0x40 can change the result pointer while its payload is being written.
	if (!m_ctx.viaIRSequencing())
		awst::appendAll(e.out, EvmMemoryAccess::emitMemoryAlloc(m_ctx.typeMapper, w.u64(0), name, m_loc));
	w.write(base, w.word(w.sub(end, payload)), false);
	Expr next = end;
	if (m_ctx.viaIRSequencing())
		next = w.add(base, awst::makeUInt64BinOp(w.add(w.sub(end, base), w.u64(31)),
			awst::UInt64BinaryOperator::BitAnd, w.u64(~uint64_t{31}), m_loc));
	// No capacity check: a payload past the arena already failed its write (slot 256).
	next = w.pin(std::move(next));
	w.write(w.u64(64), w.word(next), false);
	if (e.signature && !m_ctx.viaIRSequencing()) hashSignature(e, next);
	if (e.hasSelector && !m_ctx.viaIRSequencing())
	{
		auto previous = EvmMemoryAccess::readMemWordDirect(m_ctx.typeMapper, payload, m_loc);
		w.write(payload, awst::makeConcat(e.selector, awst::makeExtract(std::move(previous), 4, 28, m_loc), m_loc));
	}
	if (forwarded) return e.hasSelector ? awst::makeConcat(e.selector, std::move(forwarded), m_loc) : forwarded;
	return e.reference ? base : MemoryReference::readArenaValue(m_ctx, base, m_solType, m_loc);
}
} // namespace puyasol::builder
