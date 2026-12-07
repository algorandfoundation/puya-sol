#include "builder/abi/SelectorSemantics.h"

#include "builder/solc/SolcFacts.h"
#include "builder/abi/CallBoundary.h"
#include "builder/types/ReturnWirePlan.h"
#include "builder/context/ContractContext.h"
#include "builder/types/TypeMapper.h"
#include "builder/types/EncodedSize.h"
#include "builder/solc/SolcTypes.h"

#include <libsolidity/ast/AST.h>

#include <set>

namespace puyasol::builder
{

using namespace solidity::frontend;

bool SelectorSemantics::enabled(TypeMapper const& _typeMapper)
{
	return _typeMapper.profile().evmSelectors;
}

std::shared_ptr<awst::Expression> SelectorSemantics::functionSelector(
	ContractContext& _ctx,
	FunctionType const& _function,
	std::string const& _arc4Signature,
	awst::SourceLocation const& _loc)
{
	if (!enabled(_ctx.typeMapper))
		return awst::makeMethodConstant(
			_arc4Signature, awst::WType::bytesType(), _loc);
	return awst::makeBytesConstant(SolcFacts::externalSelector(_function), _loc);
}

std::shared_ptr<awst::Expression> SelectorSemantics::eventSelector(
	ContractContext& _ctx,
	std::string const& _signature,
	awst::WType const* _targetType,
	awst::SourceLocation const& _loc)
{
	if (enabled(_ctx.typeMapper))
		return awst::makeBytesConstant(
			SolcFacts::signatureHash(_signature), _loc,
			awst::BytesEncoding::Base16, _targetType);
	auto hash = awst::makeIntrinsicCall("sha512_256", awst::WType::bytesType(), _loc,
		{awst::makeUtf8BytesConstant(_signature, _loc)});
	return awst::makeReinterpretCast(std::move(hash), _targetType, _loc);
}

std::string SelectorSemantics::eventSignature(
	ContractContext& _ctx, EventDefinition const& _event)
{
	return _event.name() + wtypeToABIName(eventType(_ctx.typeMapper, _event));
}

awst::ARC4Struct const* SelectorSemantics::eventType(TypeMapper& types, EventDefinition const& _event)
{
	std::vector<std::pair<std::string, awst::WType const*>> fields;
	std::set<std::string> names;
	for (auto const& parameter: _event.parameters())
		if (!parameter->name().empty()) names.insert(parameter->name());
	for (size_t i = 0; i < _event.parameters().size(); ++i)
	{
		auto const& parameter = *_event.parameters()[i];
		auto const element = eventField(types, parameter.type());
		// An unnamed parameter is `_<index>`, with underscores added while a declared name (`_1`) has it.
		std::string name = parameter.name();
		if (name.empty())
			for (name = "_" + std::to_string(i); !names.insert(name).second;) name += "_";
		fields.emplace_back(std::move(name), element.encoded ? element.wireType : types.mapToARC4Type(element.wireType));
	}
	return types.createType<awst::ARC4Struct>(_event.name(), std::move(fields), true);
}

ReturnWireElem SelectorSemantics::eventField(TypeMapper& types, Type const* type)
{
	return planReturnElement(types, type, abiReturnNativeType(types, type));
}

std::vector<SelectorRoute> SelectorSemantics::routes(ContractContext& _ctx)
{
	std::vector<SelectorRoute> result;

	std::set<std::string> seen;
	for (auto const& [_, function]: _ctx.currentContract.interfaceFunctionList(true))
	{
		if (!function) continue;
		std::string route = function->hasDeclaration()
			? SelectorSemantics::buildMethodSelector(_ctx, function->declaration(), *function) : std::string{};
		if (route.empty() || !seen.insert(route).second) continue;
		result.push_back({
			std::move(route), SolcFacts::externalSelector(*function)});
	}
	return result;
}

std::shared_ptr<awst::Expression> SelectorSemantics::runtimeSelector(
	ContractContext& _ctx,
	std::shared_ptr<awst::Expression> _routingSelector,
	awst::SourceLocation const& _loc)
{
	if (!enabled(_ctx.typeMapper))
		return _routingSelector;
	return translateRuntimeSelector(
		std::move(_routingSelector), routes(_ctx), _loc);
}

std::shared_ptr<awst::Expression> SelectorSemantics::translateRuntimeSelector(
	std::shared_ptr<awst::Expression> _routingSelector,
	std::vector<SelectorRoute> const& _routes,
	awst::SourceLocation const& _loc)
{
	if (_routes.empty())
		return _routingSelector;
	_routingSelector = awst::makeAsBytesIfNeeded(std::move(_routingSelector), _loc);
	auto route = awst::makeEvalOnce(std::move(_routingSelector), _loc);
	std::shared_ptr<awst::Expression> result = route;
	for (auto it = _routes.rbegin(); it != _routes.rend(); ++it)
	{
		auto matches = awst::makeBytesComparison(
			route, awst::EqualityComparison::Eq,
			awst::makeMethodConstant(
				it->arc4Signature, awst::WType::bytesType(), _loc),
			_loc);
		auto semantic = awst::makeBytesConstant(
			it->soliditySelector, _loc, awst::BytesEncoding::Base16,
			awst::WType::bytesType());
		result = awst::makeConditional(
			std::move(matches), std::move(semantic), std::move(result),
			awst::WType::bytesType(), _loc);
	}
	return result;
}

std::string SelectorSemantics::buildMethodSelector(
	ContractContext& _ctx,
	std::string const& _name,
	solidity::frontend::FunctionType const& _funcType)
{
	// A declaration without a definition (a public state variable's accessor):
	// the plan the generated getter route is built from.
	auto const plan = planAccessor(_ctx.typeMapper, _funcType);
	std::vector<awst::WType const*> params, rets;
	for (auto const& parameter: plan.parameters)
		params.push_back(parameter.wireType);
	for (auto const& element: plan.returns)
		rets.push_back(element.wireType);
	return builder::buildArc4Selector(_name, params, rets);
}

std::string SelectorSemantics::buildMethodSelector(
	ContractContext& _ctx,
	solidity::frontend::FunctionDefinition const* _func)
{
	std::vector<awst::WType const*> params, rets;
	for (auto const& parameter: _ctx.typeMapper.callBoundaryPlan(*_func).parameters)
		params.push_back(parameter.wireType);
	for (auto const& element: _ctx.typeMapper.functionReturnPlan(*_func).elements)
		rets.push_back(element.wireType);
	return builder::buildArc4Selector(_func->name(), params, rets);
}

std::string SelectorSemantics::buildMethodSelector(
	ContractContext& _ctx,
	solidity::frontend::Declaration const& _declaration,
	solidity::frontend::FunctionType const& _funcType)
{
	if (auto const* definition = dynamic_cast<solidity::frontend::FunctionDefinition const*>(&_declaration))
		return SelectorSemantics::buildMethodSelector(_ctx, definition);
	return SelectorSemantics::buildMethodSelector(_ctx, _declaration.name(), _funcType);
}

std::shared_ptr<awst::Expression> SelectorSemantics::routeSelector(
	ContractContext& _ctx,
	solidity::frontend::Declaration const& _declaration,
	solidity::frontend::FunctionType const& _funcType,
	awst::SourceLocation const& _loc)
{
	if (_ctx.typeMapper.profile().contractAbi == ContractAbi::Evm)
		return awst::makeBytesConstant(SolcFacts::externalSelector(_funcType), _loc);
	return awst::makeMethodConstant(
		SelectorSemantics::buildMethodSelector(_ctx, _declaration, _funcType), awst::WType::bytesType(), _loc);
}

std::string wtypeToABIName(awst::WType const* _type)
{
	// Match Puya's alias-aware name of the actual emitted wire type. Native
	// biguint is uint512 there; Solidity boundaries explicitly plan uintN.
	if (!_type || _type == awst::WType::voidType()) return "void";
	if (_type == awst::WType::boolType() || _type == awst::WType::arc4BoolType()) return "bool";
	if (_type == awst::WType::uint64Type() || _type == awst::WType::applicationType()) return "uint64";
	if (_type == awst::WType::biguintType()) return "uint512";
	if (_type == awst::WType::accountType()) return "address";
	if (_type == awst::WType::stringType()) return "string";
	if (auto length = awst::fixedBytesLength(_type))
		return "byte[" + std::to_string(*length) + "]";
	if (_type->kind() == awst::WTypeKind::Bytes) return "byte[]";
	if (auto const* integer = wtypeAs<awst::ARC4UIntN>(_type))
		return integer->arc4Alias().empty()
			? "uint" + std::to_string(integer->n()) : integer->arc4Alias();
	if (auto const* fixed = wtypeAs<awst::ARC4UFixedNxM>(_type))
		return "ufixed" + std::to_string(fixed->n()) + "x" + std::to_string(fixed->m());
	if (auto const* array = wtypeAs<awst::ARC4StaticArray>(_type))
		return array->arc4Alias().empty()
			? wtypeToABIName(array->elementType()) + "[" + std::to_string(array->arraySize()) + "]"
			: array->arc4Alias();
	if (auto const* array = wtypeAs<awst::ARC4DynamicArray>(_type))
		return array->arc4Alias().empty()
			? wtypeToABIName(array->elementType()) + "[]" : array->arc4Alias();

	std::vector<awst::WType const*> fields;
	if (auto const* structure = wtypeAs<awst::ARC4Struct>(_type))
		for (auto const& [name, type]: structure->fields()) fields.push_back(type);
	else if (auto const* tuple = wtypeAs<awst::ARC4Tuple>(_type))
		fields = tuple->types();
	else if (auto const* tuple = wtypeAs<awst::WTuple>(_type))
		fields = tuple->types();
	else
		throw SizeError("type has no ARC4 wire signature: " + _type->name());
	std::string result = "(";
	for (size_t i = 0; i < fields.size(); ++i)
	{
		if (i) result += ",";
		result += wtypeToABIName(fields[i]);
	}
	return result + ")";
}

std::string buildArc4Selector(
	std::string const& _name,
	std::vector<awst::WType const*> const& _params,
	std::vector<awst::WType const*> const& _rets)
{
	auto join = [](std::vector<awst::WType const*> const& _types) {
		std::string s;
		for (size_t i = 0; i < _types.size(); ++i)
			s += (i ? "," : "") + wtypeToABIName(_types[i]);
		return s;
	};
	std::string sel = _name + "(" + join(_params) + ")";
	if (_rets.size() > 1)
		return sel + "(" + join(_rets) + ")";
	return sel + (_rets.empty() ? std::string("void") : wtypeToABIName(_rets[0]));
}

} // namespace puyasol::builder
