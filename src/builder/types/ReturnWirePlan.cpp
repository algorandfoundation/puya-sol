#include "builder/types/ReturnWirePlan.h"
#include "builder/solc/FunctionNames.h"
#include "builder/solc/SourceAnalysis.h"
#include "builder/types/TypeMapper.h"
#include "builder/types/SolIntType.h"
#include "builder/types/Arc4Defaults.h"
#include "builder/types/TypeCoercion.h"
#include "builder/solc/SolcTypes.h"
#include "builder/types/Arc4ArrayWidening.h"

#include <libsolidity/ast/AST.h>

namespace puyasol::builder
{

awst::WType const* calldataReferenceType(bool narrow)
{
	static awst::WTuple const wide({awst::WType::biguintType(), awst::WType::biguintType(), awst::WType::bytesType()},
		std::vector<std::string>{"__calldata_offset", "__calldata_length", "__calldata_data"});
	static awst::WTuple const narrowType({awst::WType::uint64Type(), awst::WType::uint64Type(), awst::WType::bytesType()},
		std::vector<std::string>{"__calldata_offset", "__calldata_length", "__calldata_data"});
	return narrow ? &narrowType : &wide;
}

bool isCalldataReferenceType(awst::WType const* type)
{
	return type == calldataReferenceType(false) || type == calldataReferenceType(true);
}

awst::WType const* abiReturnNativeType(
	TypeMapper& types, solidity::frontend::Type const* solType)
{
	if (auto integer = SolIntType::fromSolOrEnum(solType); integer && integer->isSigned)
		return awst::WType::biguintType();
	return types.map(solType);
}

ReturnWireElem planReturnElement(
	TypeMapper& types,
	solidity::frontend::Type const* solType,
	awst::WType const* nativeType)
{
	ReturnWireElem item;
	item.nativeType = item.wireType = nativeType;
	auto integer = SolIntType::fromSolOrEnum(solType);
	if (nativeType == awst::WType::biguintType())
	{
		item.isSigned = integer && integer->isSigned;
		item.bits = integer ? integer->bits : 256u;
		item.wireType = types.createType<awst::ARC4UIntN>(
			static_cast<int>(item.isSigned ? 256u : item.bits));
		item.encoded = true;
	}
	else if (integer && !integer->isSigned && integer->bits < 64)
	{
		// Unsigned sub-word: mask the native uint64 to the declared width and
		// publish that width (arc4.uintN) like solc's ABI, instead of uint64.
		item.masked = true;
		item.bits = integer->bits;
		item.wireType = types.createType<awst::ARC4UIntN>(static_cast<int>(item.bits));
		item.encoded = true;
	}
	return item;
}

/// `<f>Return`; an overload of the emitted contract adds its parameter tags (`f_u256_Return`),
/// so two overloads' named results stay two ARC-56 structs.
std::string returnTupleName(TypeMapper const& types, solidity::frontend::FunctionDefinition const& function)
{
	using namespace solidity::frontend;
	bool overloaded = false;
	FunctionType const own(function);
	for (auto const* base: types.program().contract().annotation().linearizedBaseContracts)
		for (auto const* other: base->definedFunctions())
			overloaded |= other != &function && !other->isConstructor() && other->name() == function.name()
				&& !own.hasEqualParameterTypes(FunctionType(*other));
	std::string name = overloadedName(function, overloaded);
	for (auto& c: name)
		if (c == '(' || c == ',' || c == ')') c = '_';
	return name + "Return";
}

FunctionReturnPlan const& TypeMapper::functionReturnPlan(
	solidity::frontend::FunctionDefinition const& function)
{
	using solidity::frontend::VariableDeclaration;
	if (auto it = m_returnPlans.find(function.id()); it != m_returnPlans.end())
		return it->second;

	FunctionReturnPlan plan;
	auto const& returns = function.returnParameters();
	std::vector<awst::WType const*> nativeTypes, wireTypes;
	std::vector<std::string> names;
	bool allNamed = true;
	for (auto const& parameter: returns)
	{
		// A storage return (public library functions too) is its slot handle.
		auto const* native = function.isPartOfExternalInterface()
			&& parameter->referenceLocation() != VariableDeclaration::Location::Storage
			? abiReturnNativeType(*this, parameter->type()) : mapCarrier(*parameter);
		plan.elements.push_back(planReturnElement(*this, parameter->type(), native));
		nativeTypes.push_back(native);
		wireTypes.push_back(plan.elements.back().wireType);
		names.push_back(parameter->name());
		allNamed &= !parameter->name().empty();
	}
	if (returns.empty())
		plan.nativeType = plan.wireType = awst::WType::voidType();
	else if (returns.size() == 1)
	{
		plan.nativeType = nativeTypes.front();
		plan.wireType = wireTypes.front();
	}
	else
	{
		// Solidity return tuples are positional. Retain optional AWST field
		// names only for a fully named list; repeated empty names are invalid.
		bool const encoded = wireTypes != nativeTypes;
		plan.nativeType = allNamed
			? createType<awst::WTuple>(std::move(nativeTypes), std::move(names), returnTupleName(*this, function))
			: createType<awst::WTuple>(std::move(nativeTypes));
		// A list no element of which changes on the wire goes out as the native tuple, names included: every
		// shape of entry then publishes the same ARC-56 struct for it.
		plan.wireType = encoded ? createType<awst::WTuple>(std::move(wireTypes)) : plan.nativeType;
	}
	// The EVM router owns serialization; its callee need not round-trip ARC4.
	if (profile().contractAbi == ContractAbi::Evm) plan.wireType = plan.nativeType;
	plan.internalType = plan.nativeType;
	plan.internalElements = plan.elements;
	std::vector<awst::WType const*> internalTypes;
	bool pointers = false, words = false;
	for (size_t i = 0; i < returns.size(); ++i)
	{
		auto& element = plan.internalElements[i];
		// A word inline assembly wrote leaves through an internal call as it is (ProgramPlan::wordBoundaries);
		// the ABI entry cleans it (`elements`).
		if (program().wordBoundaries.contains(returns[i]->id()))
		{
			element = ReturnWireElem{};
			element.nativeType = element.wireType = awst::WType::biguintType();
			element.word = true;
			words = true;
			internalTypes.push_back(element.nativeType);
			continue;
		}
		if (returns[i]->referenceLocation() == VariableDeclaration::Location::Memory
			// A frame that hands back the bytes of its own Yul return decodes them into values (ARC4
			// profile, public library calls): keep values. No internal call reaches such a function, so
			// no caller loses the identity of a returned object, and its named return locals still
			// retain their memory identity while the body executes.
			&& !program().yulReturnEndsFrame(function)
			&& program().memoryRepresentation.usesPointer(*returns[i]))
		{
			element = planReturnElement(*this, returns[i]->type(), awst::WType::uint64Type());
			pointers = true;
		}
		else if (returns[i]->referenceLocation() == VariableDeclaration::Location::CallData)
		{
			element = planReturnElement(*this, returns[i]->type(), calldataReferenceType(program().narrowCalldata));
			pointers = true;
		}
		internalTypes.push_back(element.nativeType);
	}
	if (pointers || words) plan.internalType = internalTypes.size() == 1 ? internalTypes.front()
		: createType<awst::WTuple>(std::move(internalTypes));
	// Internal calls never cross the ABI: a promoted signed result stays at
	// the uint64 carrier its body computes and its caller's expressions use.
	plan.callerType = plan.internalType;
	plan.callerElements = plan.internalElements;
	std::vector<awst::WType const*> callerTypes;
	bool promoted = false;
	for (size_t i = 0; i < returns.size(); ++i)
	{
		auto& element = plan.callerElements[i];
		if (element.isSigned && element.bits <= 64 && element.nativeType == awst::WType::biguintType())
		{
			element = planReturnElement(*this, returns[i]->type(), map(returns[i]->type()));
			promoted = true;
		}
		callerTypes.push_back(element.nativeType);
	}
	if (promoted) plan.callerType = callerTypes.size() == 1 ? callerTypes.front()
		: createType<awst::WTuple>(std::move(callerTypes));
	return m_returnPlans.emplace(function.id(), std::move(plan)).first->second;
}

std::shared_ptr<awst::Expression> encodeReturnElement(
	std::shared_ptr<awst::Expression> _value,
	ReturnWireElem const& _plan,
	awst::SourceLocation const& _loc,
	bool _asmWrap,
	bool _wire
)
{
	if (!_value)
		return _value;
	auto native = [&](std::shared_ptr<awst::Expression> value) {
		if (_plan.nativeType && awst::isNumericWType(_plan.nativeType)
			&& awst::isNumericWType(value->wtype) && value->wtype != _plan.nativeType)
			return TypeCoercion::coerceScalar(std::move(value), _plan.nativeType, _loc);
		return value;
	};
	if (_plan.masked)
	{
		// Unsigned sub-word: mask the native uint64 to the declared width,
		// then at the wire boundary encode it as arc4.uint<bits>.
		_value = awst::makeMaskToBits(std::move(_value), static_cast<int>(_plan.bits), _loc);
		if (!_wire || !_plan.encoded || !_plan.wireType
			|| _plan.wireType == _plan.nativeType)
			return _value;
		// The mask bounds the value: take its low bytes, no runtime width check.
		if (auto narrowed = tryNarrowUInt64ToArc4UIntN(_value, _plan.wireType, _loc))
			return narrowed;
		return awst::makeARC4Encode(std::move(_value), _plan.wireType, _loc);
	}
	if (!_plan.encoded)
		return _wire ? _value : native(std::move(_value));
	if (_plan.isSigned)
	{
		// Signed: sign-extend the (uint64-held) value to 256-bit two's complement,
		// then ARC4-encode to arc4.uint256 at the wire boundary.
		_value = IntCoercion::signExtendToUint256(std::move(_value), _plan.bits, _loc);
		if (!_wire)
			return _value;
		return awst::makeARC4Encode(std::move(_value), _plan.wireType, _loc);
	}
	// Yul unsigned results wrap at their declared width in either return pass
	// (a Yul word is already below 2^256: every Yul op wraps).
	if (_asmWrap && _value->wtype == awst::WType::biguintType() && _plan.bits < 256)
		_value = IntCoercion::maskUnsignedToWidth(std::move(_value), _plan.bits, _loc);
	if (!_wire)
		return native(std::move(_value));
	// Sub-word unsigned already masked by the native pass (dispatch plan clears
	// `masked`): only the arc4.uint<bits> encode remains.
	if (_value->wtype == awst::WType::biguintType()
		|| (_value->wtype == awst::WType::uint64Type() && _plan.wireType
		&& _plan.wireType != _plan.nativeType
		&& _plan.wireType->kind() == awst::WTypeKind::ARC4UIntN))
		return awst::makeARC4Encode(std::move(_value), _plan.wireType, _loc);
	return _value;
}

std::shared_ptr<awst::Expression> encodeReturnValue(
	TypeMapper& _typeMapper,
	std::shared_ptr<awst::Expression> _value,
	std::vector<ReturnWireElem> const& _plan,
	awst::SourceLocation const& _loc,
	std::vector<std::shared_ptr<awst::Statement>>& _prepend,
	bool _asmWrap,
	bool _wire
)
{
	if (_plan.empty() || !_value)
		return _value;
	if (_plan.size() == 1)
		return encodeReturnElement(
			std::move(_value), _plan[0], _loc, _asmWrap, _wire);

	bool anyWork = false;
	auto const* sourceTuple = wtypeAs<awst::WTuple>(_value->wtype);
	for (size_t i = 0; i < _plan.size(); ++i)
	{
		auto const& p = _plan[i];
		auto const* actual = sourceTuple ? sourceTuple->types().at(i) : nullptr;
		// Internal pointer-return wrappers can still require numeric carrier
		// conversion after their ABI encoding flags have been cleared.
		bool const nativeMismatch = !_wire && actual && p.nativeType
			&& actual != p.nativeType && awst::isNumericWType(actual)
			&& awst::isNumericWType(p.nativeType);
		if ((_wire && (p.encoded || p.masked))
			|| (!_wire && (p.isSigned || p.masked
				|| (_asmWrap && p.encoded))) || nativeMismatch)
		{
			anyWork = true;
			break;
		}
	}
	if (!anyWork)
		return _value;

	std::vector<awst::WType const*> wireTypes;
	for (auto const& p: _plan)
		wireTypes.push_back(_wire ? p.wireType : p.nativeType);
	auto items = awst::tupleItems(std::move(_value), _loc, &_prepend);
	solAssert(items.size() == _plan.size(), "a return tuple does not match its wire plan");
	auto tuple = awst::makeTupleExpression(
		_typeMapper.createType<awst::WTuple>(std::move(wireTypes)), _loc);
	for (size_t i = 0; i < items.size(); ++i)
		tuple->items.push_back(encodeReturnElement(
			std::move(items[i]), _plan[i], _loc, _asmWrap, _wire));
	return tuple;
}

} // namespace puyasol::builder
