#include "builder/program/ContractBuilder.h"
#include "builder/storage/slot/SlotHandleAccess.h"
#include "builder/avm/ExecutionContext.h"
#include "builder/abi/SelectorSemantics.h"
#include "builder/abi/CallBoundary.h"
#include "builder/solc/FunctionNames.h"
#include "builder/solc/SourceAnalysis.h"
#include "builder/solc/SolcFacts.h"
#include "builder/ast/calls/InnerCallHandlers.h"
#include "builder/calls/ApplicationCall.h"
#include "awst/Termination.h"
#include "awst/StatementWalk.h"
#include "awst/Visit.h"
#include "awst/NameGen.h"
#include "builder/program/AWSTBuilder.h"
#include "builder/abi/AbiValidation.h"
#include "builder/ast/SolStatement.h"
#include "builder/calls/CallResolver.h"
#include "builder/types/SolIntType.h"
#include "builder/types/Arc4Defaults.h"
#include "builder/memory/EvmMemoryCodec.h"
#include "builder/types/TypeCoercion.h"
#include "builder/yul/AssemblyBoundary.h"
#include "builder/abi/EvmValueCodec.h"
#include "builder/memory/CalldataReference.h"
#include "builder/types/CalldataLocals.h"
#include "builder/solc/SolcTypes.h"
#include "Logger.h"

#include <libsolidity/ast/ASTVisitor.h>

namespace puyasol::builder
{

using awst::blockAlwaysTerminates;

namespace {

void transformReturnValues(
	std::vector<std::shared_ptr<awst::Statement>>& statements,
	TypeMapper& typeMapper,
	std::vector<ReturnWireElem> const& plan,
	bool asmWrap,
	bool wire)
{
	awst::transformReturns(statements, [&](awst::ReturnStatement& ret, auto& prepend) {
		if (!ret.value) return;
		auto const loc = ret.value->sourceLocation;
		ret.value = encodeReturnValue(
			typeMapper, std::move(ret.value), plan, loc, prepend, asmWrap, wire);
	});
}

} // namespace

namespace
{
/// The ARC-4 parameter remap for an ABI-routed method: rewrite each remappable
/// arg's wtype to its ARC-4 form (except asm bodies) and record the decodes the
/// prologue must emit. The returned list feeds the decode renames and the
/// entry checks.
std::vector<ParamDecode> collectArc4ParamRemaps(
	TypeMapper& types, solidity::frontend::FunctionDefinition const& function,
	awst::ContractMethod& method, bool assembly)
{
	std::vector<ParamDecode> decodes;
	if (!method.arc4MethodConfig) return decodes;
	auto const& plan = types.callBoundaryPlan(function);
	for (size_t pi = 0; pi < plan.parameters.size(); ++pi)
	{
		auto const& parameter = plan.parameters[pi];
		auto& arg = method.args[pi];
		arg.wtype = parameter.abiNativeType ? parameter.abiNativeType : parameter.type;
		if (arg.wtype == parameter.wireType) continue;
		auto decode = parameter;
		decode.name = arg.name;
		decode.type = arg.wtype;
		decodes.push_back({std::move(decode), arg.sourceLocation});
		// Yul is built against native parameter names/types; wire renames
		// are applied after body construction.
		if (!assembly) arg.wtype = parameter.wireType;
	}
	return decodes;
}
} // namespace

// Rename remapped wire arguments once. Decode statements themselves are built
// later, once, at the method's entry (makeParamDecodeStatements).
void applyParamDecodeNames(
	std::vector<ParamDecode> const& paramDecodes,
	awst::ContractMethod& method)
{
	for (auto const& pd: paramDecodes)
		if (auto arg = std::ranges::find(method.args, pd.name, &awst::SubroutineArgument::name); arg != method.args.end())
		{
			arg->name = awst::generatedName("arc4_") + pd.name;
			arg->wtype = pd.wireType;
		}
}

std::vector<std::shared_ptr<awst::Statement>>
ContractBuilder::makeParamDecodeStatements(
	std::vector<ParamDecode> const& _paramDecodes)
{
	std::vector<std::shared_ptr<awst::Statement>> statements;
	statements.reserve(_paramDecodes.size());
	for (auto const& decode: _paramDecodes)
	{
		auto wireValue = awst::makeVarExpression(
			decode.wireName(), decode.wireType, decode.loc);
		statements.push_back(awst::makeAssignmentStatement(
			awst::makeVarExpression(
				decode.name, decode.type, decode.loc),
			decodeArgument(decode, std::move(wireValue), decode.loc), decode.loc));
	}
	return statements;
}

/// buildFunction phase: name/cref, documentation and the call-boundary plan's args.
void ContractBuilder::buildMethodSignature(
	awst::ContractMethod& method,
	solidity::frontend::FunctionDefinition const& _func,
	std::string const& _nameOverride)
{
	method.sourceLocation = makeLoc(_func.location());
	method.cref = m_contractId;
	if (!_nameOverride.empty())
		method.memberName = _nameOverride;
	else
		method.memberName = methodName(_func, m_overloadedNames.count(_func.name()) > 0);

	method.documentation = natspecDocumentation(_func.annotation(), {"notice", "dev"},
		makeLoc(_func.documentation() ? _func.documentation()->location() : _func.location()));

	auto const& plan = m_typeMapper.callBoundaryPlan(_func);
	for (auto const& parameter: plan.parameters)
		method.args.emplace_back(parameter.name, parameter.type,
			makeLoc(parameter.declaration->location()));
}

ParameterHolding parameterHolding(FunctionContext const& context,
	solidity::frontend::VariableDeclaration const& parameter,
	std::vector<awst::SubroutineArgument> const& frameArguments,
	std::vector<ParamDecode> const& decodes, awst::SourceLocation const& loc)
{
	using Expr = std::shared_ptr<awst::Expression>;
	ParameterHolding holding;
	holding.bodyName = context.scope.awstVarName(parameter);
	auto const argument = [&](std::string const& name) -> awst::SubroutineArgument const* {
		auto found = std::find_if(frameArguments.begin(), frameArguments.end(),
			[&](awst::SubroutineArgument const& a) { return a.name == name; });
		return name.empty() || found == frameArguments.end() ? nullptr : &*found;
	};
	auto const itself = [](awst::SubroutineArgument const& held) {
		return ParameterHolding::Argument{held.name, held.wtype,
			[name = held.name, type = held.wtype](std::string const&, awst::SourceLocation const& l) {
				return Expr(awst::makeVarExpression(name, type, l));
			}};
	};
	if (auto reference = CalldataReference::local(context.scope, parameter, loc))
	{
		for (auto const& coordinate: {reference->offset, reference->length, reference->data})
		{
			// A static array's length is a constant.
			auto const* variable = dynamic_cast<awst::VarExpression const*>(coordinate.get());
			if (!variable) continue;
			if (auto const* held = argument(variable->name)) holding.arguments.push_back(itself(*held));
			else holding.unpassed = variable->name;
		}
		return holding;
	}
	if (auto decode = std::find_if(decodes.begin(), decodes.end(),
			[&](ParamDecode const& d) { return d.declaration == &parameter; });
		decode != decodes.end())
	{
		holding.arguments.push_back({decode->wireName(), decode->wireType,
			[decode = *decode](std::string const& bodyName, awst::SourceLocation const& l) {
				return encodeArgument(decode, awst::makeVarExpression(bodyName, decode.type, l), l);
			}});
		if (decode->type && !decode->type->immutable()) holding.mutableValue = decode->type;
		return holding;
	}
	if (auto const* offset = argument(context.scope.bindings.arenaAggregates.get(parameter.id())))
	{
		holding.arguments.push_back(itself(*offset));
		return holding;
	}
	auto const* value = argument(holding.bodyName);
	if (!value) value = argument(parameter.name());
	if (!value) return holding;
	holding.arguments.push_back({value->name, value->wtype,
		[type = value->wtype](std::string const& bodyName, awst::SourceLocation const& l) {
			return Expr(awst::makeVarExpression(bodyName, type, l));
		}});
	if (value->wtype && !value->wtype->immutable()) holding.mutableValue = value->wtype;
	return holding;
}

CallableBody buildCallableBody(FunctionContext& context,
	solidity::frontend::FunctionDefinition const& function,
	std::vector<awst::SubroutineArgument> const& frameArguments, std::vector<ParamDecode> const& decodes)
{
	CallableBody built;
	auto& remaps = context.scope.bindings.paramRemaps;
	std::vector<std::shared_ptr<awst::Statement>> assignments;
	// The name each shadowed parameter has outside the body (a base constructor's parameter has one), if any.
	std::map<int64_t, std::optional<ParamRemap>> outside;
	// Which parameters are calldata coordinates is a fact of the frame, known before the body is lowered.
	declareCalldataFrame(context, function.body());
	// In the order of the parameter list: the copies are statements of the body.
	auto const assigned = assignedParameters(function, /*includeAssembly=*/false);
	for (auto const& declared: function.parameters())
	{
		auto const* parameter = declared.get();
		if (!assigned.contains(parameter) || parameter->name().empty()) continue;
		auto const loc = context.tr.makeLoc(parameter->location());
		auto const holding = parameterHolding(context, *parameter, frameArguments, decodes, loc);
		if (!holding.mutableValue) continue;
		std::string const local = parameter->name() + awst::kGeneratedMark + std::to_string(parameter->id());
		assignments.push_back(awst::makeAssignmentStatement(
			awst::makeVarExpression(local, holding.mutableValue, loc),
			awst::makeVarExpression(holding.bodyName, holding.mutableValue, loc), loc));
		auto const* remap = remaps.find(parameter->id());
		outside.emplace(parameter->id(), remap ? std::optional<ParamRemap>(*remap) : std::nullopt);
		remaps.set(parameter->id(), ParamRemap{local, holding.mutableValue});
		built.shadows.emplace(parameter, local);
	}
	built.body = buildBlock(context, function.body());
	for (auto const& [id, remap]: outside)
		if (remap) remaps.set(id, *remap);
		else remaps.erase(id);
	if (built.body) awst::prependAll(built.body->body, assignments);
	return built;
}

// ── Body finishing ──

void appendCalldataReturnBindings(
	std::vector<std::shared_ptr<awst::Statement>>& _out,
	std::string const& _name,
	std::shared_ptr<awst::Expression> const& _value,
	bool _narrow,
	bool _withLength,
	awst::SourceLocation const& _loc)
{
	auto const* coordinate = CalldataLocals::coordinateType(_narrow);
	_out.push_back(awst::makeAssignmentStatement(CalldataLocals::offset(_name, _loc, _narrow),
		awst::makeTupleItem(_value, 0, coordinate, _loc), _loc));
	if (_withLength)
		_out.push_back(awst::makeAssignmentStatement(CalldataLocals::length(_name, _loc, _narrow),
			awst::makeTupleItem(_value, 1, coordinate, _loc), _loc));
	_out.push_back(awst::makeAssignmentStatement(CalldataLocals::data(_name, _loc),
		awst::makeTupleItem(_value, 2, awst::WType::bytesType(), _loc), _loc));
}

std::string threadedResultName(int _chain, size_t _index)
{
	return awst::generatedName("__ret_") + std::to_string(_chain) + "_" + std::to_string(_index);
}

namespace
{
/// Zero-init named returns (Solidity implicit init) and allocate the head of
/// every arena-backed memory return, binding its __blobagg_off_<id> base,
/// inserting the statements at the front of `_body`.
void emitNamedReturnInits(
	awst::Block& _body,
	solidity::frontend::FunctionDefinition const& _func,
	TypeMapper& _typeMapper,
	awst::SourceLocation const& _loc)
{
	using solidity::frontend::VariableDeclaration;
	auto const& retParams = _func.returnParameters();
	std::vector<std::shared_ptr<awst::Statement>> inits;
	for (auto const& rp: retParams)
	{
		if (_typeMapper.program().elidedMemoryReturnInitializers.contains(rp->id())) continue;
		if (rp->name().empty() && rp->referenceLocation() != VariableDeclaration::Location::Memory)
			continue;
		if (rp->referenceLocation() == VariableDeclaration::Location::CallData)
		{
			bool const narrow = _typeMapper.program().narrowCalldata;
			appendCalldataReturnBindings(inits, rp->name(),
				TypeCoercion::makeDefaultValue(calldataReferenceType(narrow), _loc), narrow, /*_withLength=*/true, _loc);
			continue;
		}
		// A storage named return holds a slot handle (slot 0 until assigned).
		if (rp->referenceLocation() == VariableDeclaration::Location::Storage)
		{
			inits.push_back(awst::makeAssignmentStatement(
				awst::makeVarExpression(rp->name(), _typeMapper.mapCarrier(*rp), _loc),
				awst::makeBiguintConstant("0", _loc), _loc));
			continue;
		}
		auto value = defaultDeclarationValue(_typeMapper, *rp, _loc, inits);
		auto name = _typeMapper.program().memoryRepresentation.usesPointer(*rp)
			? awst::generatedName("__blobagg_off_") + std::to_string(rp->id()) : rp->name();
		if (!name.empty())
			inits.push_back(awst::makeAssignmentStatement(
				awst::makeVarExpression(name, value->wtype, _loc), value, _loc));
	}
	awst::prependAll(_body.body, inits);
}

/// How emitImplicitReturn finishes the value a method returns.
struct ImplicitReturnShape
{
	/// Build-time wire encoding of the synthesized value.
	bool encodeReturns = false;
	std::vector<ReturnWireElem> const* returnPlan = nullptr;
	bool asmWrap = false;
	/// Under modifiers: the chain whose links thread the method's results. The body is that chain's innermost
	/// link and receives every result as an argument.
	std::optional<int> chain;
};

/// Append the implicit fall-through return when `_body` can fall off the end:
/// the named-return values (a single enum one range-checked), unnamed ones as
/// the default zero or, under modifiers (`chain`), as the value the body's link received.
void emitImplicitReturn(
	awst::Block& _body,
	awst::WType const* _returnType,
	solidity::frontend::FunctionDefinition const& _func,
	TypeMapper& _typeMapper,
	FunctionContext const& _fnCtx,
	ImplicitReturnShape const& _shape,
	awst::SourceLocation const& _loc)
{
	using solidity::frontend::VariableDeclaration;
	if (_returnType == awst::WType::voidType() || blockAlwaysTerminates(_body))
		return;

	auto const& retParams = _func.returnParameters();
	bool hasNamedReturns = false;
	for (auto const& rp: retParams)
		if (!rp->name().empty())
			hasNamedReturns = true;

	auto const* tupleType = retParams.size() > 1 ? wtypeAs<awst::WTuple>(_returnType) : nullptr;
	// The results returned as the whole Yul word: a named one's word, an unnamed one's default.
	auto const words = wordResultPositions(_fnCtx);
	auto resultValue = [&](size_t index) -> std::shared_ptr<awst::Expression> {
		auto const& rp = *retParams[index];
		if (index < words.size() && words[index])
		{
			if (rp.name().empty()) return awst::makeBiguintConstant("0", _loc);
			if (auto name = assemblyWordName(_fnCtx.scope, rp); !name.empty())
				return awst::makeVarExpression(name, awst::WType::biguintType(), _loc);
			return awst::makeAsBiguint(valueToEvmWord(_typeMapper, rp.type(),
				awst::makeVarExpression(rp.name(), _typeMapper.map(rp.type()), _loc), _loc), _loc);
		}
		auto const* native = rp.referenceLocation() == VariableDeclaration::Location::Storage
			? _typeMapper.functionReturnPlan(_func).elements[index].nativeType : _typeMapper.map(rp.type());
		auto const* outgoing = tupleType ? tupleType->types().at(index) : _returnType;
		bool const pointer = _typeMapper.program().memoryRepresentation.usesPointer(rp);
		auto offset = [&] { return awst::makeVarExpression(
			awst::generatedName("__blobagg_off_") + std::to_string(rp.id()), awst::WType::uint64Type(), _loc); };
		if (pointer && outgoing == awst::WType::uint64Type()) return offset();
		// A body that falls off the end leaves an unnamed result as it was. Without modifiers that is the
		// default. Under modifiers the body is a link that receives the result: the previous run's value under
		// legacy, the modifier's input under IR (ReturnThreading types it this way).
		if (rp.name().empty() && _shape.chain)
			return awst::makeVarExpression(threadedResultName(*_shape.chain, index),
				SolIntType::fromSolOrEnum(rp.type()) ? native : outgoing, _loc);
		if (rp.name().empty()) return TypeCoercion::makeDefaultValue(tupleType ? native : outgoing, _loc);
		if (auto word = readAssemblyScalar(_fnCtx.scope, _typeMapper, rp, _loc, _body.body)) return word;
		if (auto reference = CalldataReference::local(_fnCtx.scope, rp, _loc))
		{
			auto value = isCalldataReferenceType(outgoing) ? reference->pack(_loc)
				: reference->read(_fnCtx.tr.contractCtx, _loc);
			_fnCtx.tr.contractCtx.appendEffectsTo(_body.body);
			return value;
		}
		if (pointer) return materializeEvmMemoryValue(_typeMapper, rp.type(), native, offset(), _loc);
		return awst::makeVarExpression(rp.name(), native, _loc);
	};
	auto retStmt = awst::makeReturnStatement(nullptr, _loc);
	if (retParams.size() == 1) retStmt->value = resultValue(0);
	else
	{
		auto tuple = awst::makeTupleExpression(nullptr, _loc);
		std::vector<awst::WType const*> types;
		for (size_t i = 0; i < retParams.size(); ++i)
		{
			tuple->items.push_back(resultValue(i));
			types.push_back(tuple->items.back()->wtype);
		}
		// Preserve native component types until the shared return conversion.
		tuple->wtype = _typeMapper.createType<awst::WTuple>(
			std::move(types), tupleType ? tupleType->names() : std::nullopt);
		retStmt->value = std::move(tuple);
	}
	// Validate the actual returned word (including an assembly-visible scalar)
	// before encoding; the ordinary named variable may no longer be current.
	if (hasNamedReturns && retParams.size() == 1 && !(words.size() == 1 && words.front()))
		retStmt->value = TypeCoercion::checkedEnum(
			std::move(retStmt->value), retParams[0]->type(), _loc, &_body.body);

	// Build-time encoding: the synthesized implicit return is the SECOND return
	// construction site (SolReturnStatement is the first, for explicit returns);
	// encode it here too so it matches the wire method.returnType. The value is
	// a named var (scalar) or a tuple of named vars; snapshot the tuple before
	// adapting any component.
	if (_shape.encodeReturns && retStmt->value)
	{
		std::vector<std::shared_ptr<awst::Statement>> prepend;
		retStmt->value = encodeReturnValue(
			_typeMapper, std::move(retStmt->value), *_shape.returnPlan,
			_loc, prepend, /*asmWrap=*/_shape.asmWrap);
		awst::appendAll(_body.body, prepend);
	}

	_body.body.push_back(std::move(retStmt));
}
} // namespace

/// buildFunction phase: ABI entry checks (AbiValidation.h) on the wire arguments.
void ContractBuilder::prependAbiEntryChecks(
	awst::ContractMethod& method,
	solidity::frontend::FunctionDefinition const& _func)
{
	// Canonical EVM decoders already own their input checks. Native ARC4
	// needs guards for solc widths narrower than its uint64 carrier.
	if (!method.arc4MethodConfig || m_typeMapper.profile().contractAbi == ContractAbi::Evm)
		return;
	// One check per wire argument (args are 1:1 with the parameters here).
	std::vector<std::shared_ptr<awst::Statement>> checks;
	for (size_t pi = 0; pi < _func.parameters().size() && pi < method.args.size(); ++pi)
	{
		auto const& arg = method.args[pi];
		appendArc4Validation(m_typeMapper, _func.parameters()[pi]->type(),
			awst::makeVarExpression(arg.name, arg.wtype, arg.sourceLocation), arg.sourceLocation, checks);
	}
	if (checks.empty()) return;

	// Keep the existing callable (including modifier chain) free of ABI
	// validation. Internal calls retain its wire signature and name; only
	// the external ARC4 wrapper receives untrusted carrier values.
	auto wrapper = awst::ContractMethod(method.cref,
		"__puyasol_abi_entry_" + std::to_string(_func.id()),
		method.returnType, method.args, method.sourceLocation);
	wrapper.documentation = method.documentation;
	wrapper.arc4MethodConfig = std::move(method.arc4MethodConfig);
	method.arc4MethodConfig.reset();
	wrapper.body->body = std::move(checks);
	auto call = awst::makeSubroutineCall(
		awst::InstanceMethodTarget{method.memberName}, method.returnType, method.sourceLocation);
	for (auto const& arg: method.args)
		awst::pushCallArg(call->args, awst::makeVarExpression(arg.name, arg.wtype, arg.sourceLocation));
	if (method.returnType == awst::WType::voidType())
	{
		wrapper.body->body.push_back(awst::makeExpressionStatement(std::move(call), method.sourceLocation));
		wrapper.body->body.push_back(awst::makeReturnStatement(nullptr, method.sourceLocation));
	}
	else wrapper.body->body.push_back(awst::makeReturnStatement(std::move(call), method.sourceLocation));
	m_modifierSubroutines.push_back(std::move(method));
	method = std::move(wrapper);
}

std::string ContractBuilder::budgetName(solidity::frontend::FunctionDefinition const& _function)
{
	if (_function.isFallback()) return "fallback";
	if (_function.isReceive()) return "receive";
	return _function.name();
}

std::string ContractBuilder::budgetSignature(std::string const& _name,
	std::vector<solidity::frontend::Type const*> const& _parameterTypes)
{
	using namespace solidity::frontend;
	// canonicalName asserts on an internal function type, nested ones included.
	std::function<bool(Type const*)> hasFunction = [&](Type const* t) {
		if (dynamic_cast<FunctionType const*>(t)) return true;
		if (auto const* array = dynamic_cast<ArrayType const*>(t))
			return !array->isByteArrayOrString() && hasFunction(array->baseType());
		auto const* mapping = dynamic_cast<MappingType const*>(t);
		return mapping && hasFunction(mapping->valueType());
	};
	std::string signature = _name + "(";
	for (size_t i = 0; i < _parameterTypes.size(); ++i)
		signature += (i ? "," : "") + (hasFunction(_parameterTypes[i])
			? _parameterTypes[i]->toString(true) : _parameterTypes[i]->canonicalName());
	return signature + ")";
}

void prependEnsureBudget(awst::Block& _body, std::map<std::string, uint64_t> const& _ensureBudget,
	std::string const& _name, std::vector<solidity::frontend::Type const*> const& _parameterTypes,
	awst::SourceLocation const& _loc)
{
	if (_ensureBudget.empty()) return;
	auto it = _ensureBudget.find(ContractBuilder::budgetSignature(_name, _parameterTypes));
	if (it == _ensureBudget.end()) it = _ensureBudget.find(_name);
	if (it != _ensureBudget.end() && it->second > 0)
		_body.body.insert(_body.body.begin(), awst::makeEnsureBudgetStatement(
			awst::makeIntegerConstant(it->second, _loc), awst::makeZero(_loc), _loc));
}

/// buildFunction phase: --delegatable library guard and the non-payable group assert.
void ContractBuilder::maybePrependNonPayable(
	awst::ContractMethod& method,
	solidity::frontend::FunctionDefinition const& _func)
{
	bool const library = m_exprBuilder->currentContract.isLibrary();
	// --delegatable library app: like solc's library call guard, a state-
	// changing function only runs delegated. No view/pure entry can reach one
	// internally, so the guard needs no router gate.
	using solidity::frontend::StateMutability;
	if (m_typeMapper.program().delegatable && library
		&& method.arc4MethodConfig.has_value() && method.body
		&& _func.stateMutability() != StateMutability::View && _func.stateMutability() != StateMutability::Pure)
		method.body->body.insert(method.body->body.begin(), ExecutionContext::requireDelegated(m_typeMapper.program(), method.sourceLocation));

	// Non-payable check: assert no preceding PaymentTxn has non-zero amount.
	// Skipped for internal/private, receive() (implicitly payable) and, as
	// solc does, library functions. A fallback has no ARC4 config: its routes
	// (bare call, unmatched selector) reach the body directly, so the guard
	// is kept there.
	if (!_func.isPayable() && !_func.isReceive() && !library)
		prependNonPayableCheck(method, /*_routed=*/_func.isFallback());
}

/// buildFunction phase: the ABI-entry tail both paths end with: ensure-budget, entry checks, guards. An entry that
/// forwards to the private carrier leaves the budget to it: the carrier is the start of the function's body.
void ContractBuilder::finishAbiEntry(
	awst::ContractMethod& method,
	solidity::frontend::FunctionDefinition const& _func,
	bool _ensureBudget)
{
	solidity::frontend::TypePointers parameterTypes;
	for (auto const& parameter: _func.parameters()) parameterTypes.push_back(parameter->type());
	if (_ensureBudget)
		prependEnsureBudget(*method.body, m_ensureBudget, budgetName(_func), parameterTypes, method.sourceLocation);
	prependAbiEntryChecks(method, _func);
	maybePrependNonPayable(method, _func);
}

/// buildFunction phase: the body of an ABI entry whose function has a private carrier. It decodes the arguments,
/// calls the carrier and encodes what the carrier returns.
void ContractBuilder::buildForwardingEntry(
	awst::ContractMethod& method,
	solidity::frontend::FunctionDefinition const& _func,
	std::vector<ParamDecode> const& paramDecodes,
	bool funcHasInlineAssembly,
	bool arc4Returns)
{
	auto const& signature = m_typeMapper.functionReturnPlan(_func);
	auto const& boundary = m_typeMapper.callBoundaryPlan(_func);
	// Capture before any Solidity code, including modifiers. Internal calls
	// use the same implementation with their caller's frame instead.
	std::vector<awst::SubroutineArgument> nativeArgs;
	for (auto const& parameter: boundary.parameters)
		nativeArgs.emplace_back(parameter.name, parameter.abiNativeType ? parameter.abiNativeType : parameter.type, method.sourceLocation);
	// EVM profile: the router hands over the frame; the wrapper only forwards it.
	if (boundary.entryFrame)
	{
		appendCalldataParameters(boundary, nativeArgs, method.sourceLocation);
		appendCalldataParameters(boundary, method.args, method.sourceLocation);
	}
	m_functionCtx.emplace(*m_tr, _func, nativeArgs, signature.nativeType);
	auto scope = m_exprBuilder->pushScopeRaii(&m_functionCtx->scope);
	method.body = awst::makeBlock(method.sourceLocation);
	method.body->body = makeParamDecodeStatements(paramDecodes);
	// The body is the carrier's: only the calldata it is handed is built here.
	prepareCalldataFrame(*m_functionCtx, _func.body(), method.body->body);
	if (!boundary.entryFrame) appendCalldataParameters(boundary, nativeArgs, method.sourceLocation);
	auto call = awst::makeSubroutineCall(awst::InstanceMethodTarget{
		CallResolver::baseImplementationName(*m_exprBuilder, _func)},
		signature.callerType, method.sourceLocation);
	for (size_t i = 0; i < nativeArgs.size(); ++i)
	{
		auto const& argument = nativeArgs[i];
		std::shared_ptr<awst::Expression> value = awst::makeVarExpression(argument.name, argument.wtype, argument.sourceLocation);
		// The carrier takes the whole word: a decoded argument's is clean.
		if (i < boundary.parameters.size() && boundary.parameters[i].word)
			value = awst::makeAsBiguint(valueToEvmWord(m_typeMapper, boundary.parameters[i].declaration->type(),
				std::move(value), method.sourceLocation), method.sourceLocation);
		if (boundary.blobParams.contains(i))
		{
			auto const* declaration = boundary.parameters[i].declaration;
			// A decoded ABI argument is one value.
			value = spillEvmMemoryValue(m_typeMapper, declaration->type(), value,
				awst::generatedName("__abi_memory_") + std::to_string(declaration->id()),
				method.sourceLocation, method.body->body, OneValue::held(), true);
			if (!value) throw SizeError("Cannot allocate ABI memory parameter");
		}
		awst::pushCallArg(call->args, std::move(value));
	}
	std::shared_ptr<awst::Expression> value = materializeReferenceResult(m_typeMapper, m_functionCtx->returnSolTypes(),
		std::move(call), method.sourceLocation, method.body->body, /*valueBoundary=*/true);
	// A result the carrier returns as the whole word is encoded as solc does: cleaned.
	std::vector<bool> words;
	for (auto const& element: signature.callerElements) words.push_back(element.word);
	value = convertAssemblyWords(m_typeMapper, m_functionCtx->returnSolTypes(), words, {}, std::move(value),
		method.sourceLocation, method.body->body);
	if (signature.nativeType == awst::WType::voidType())
	{
		method.body->body.push_back(awst::makeExpressionStatement(std::move(value), method.sourceLocation));
		value = nullptr;
	}
	else value = encodeReturnValue(m_typeMapper, std::move(value), signature.elements,
		method.sourceLocation, method.body->body, funcHasInlineAssembly, arc4Returns);
	method.returnType = signature.wireType;
	method.body->body.push_back(awst::makeReturnStatement(std::move(value), method.sourceLocation));
	applyParamDecodeNames(paramDecodes, method);
	finishAbiEntry(method, _func, /*_ensureBudget=*/false);
}

awst::ContractMethod ContractBuilder::buildFunction(
	solidity::frontend::FunctionDefinition const& _func,
	std::string const& _nameOverride,
	bool _asInternalCopy
)
{
	// Callers pass implemented, non-constructor functions of concrete contracts.
	solAssert(_func.isImplemented() && !_func.isConstructor(), "buildFunction of an unimplemented function or constructor");
	awst::ContractMethod method;
	bool const funcHasInlineAssembly =
		m_typeMapper.analysis().callablesWithInlineAssembly.count(_func.id()) != 0;
	buildMethodSignature(method, _func, _nameOverride);
	if (_asInternalCopy || !_func.isPartOfExternalInterface())
		if (!_func.isFallback() && !_func.isReceive())
			appendCalldataParameters(m_typeMapper.callBoundaryPlan(_func),
				method.args, method.sourceLocation);

	auto const& signature = m_typeMapper.functionReturnPlan(_func);
	// An internal copy is reached only by internal calls: it returns their
	// carriers (callerType, equal to internalType for an internal function).
	method.returnType = _asInternalCopy || !_func.isPartOfExternalInterface() ? signature.callerType : signature.nativeType;

	// method.pure stays false: Solidity pure may still revert, while puya pure
	// licenses deleting unused calls (with their bounds checks, e.g. `x[s:e]`).

	// ARC4 method config for public/external functions. Suppressed for
	// internal copies (super/Base.f() impls): every ABI-entry behavior below
	// (entry checks, param remap, wire-return encoding, budget, not-payable
	// assert) gates on this config.
	if (!_asInternalCopy)
		method.arc4MethodConfig = buildARC4Config(_func, method.sourceLocation);
	bool const arc4Returns = method.arc4MethodConfig && m_typeMapper.profile().contractAbi != ContractAbi::Evm;

	// ARC4 methods: remap param types to ARC4; stash decode ops for deferred
	// insertion (collectArc4ParamRemaps above).
	auto paramDecodes = collectArc4ParamRemaps(
		m_typeMapper, _func, method, funcHasInlineAssembly);
	if (method.arc4MethodConfig
		&& CallResolver::needsPrivateCarrier(*m_exprBuilder, _func)
		&& !_func.isFallback() && !_func.isReceive())
	{
		buildForwardingEntry(method, _func, paramDecodes, funcHasInlineAssembly, arc4Returns);
		return method;
	}

	m_functionCtx.emplace(*m_tr, _func, method.args, method.returnType);
	auto functionScope = m_exprBuilder->pushScopeRaii(&m_functionCtx->scope);

	// ABI return encoding belongs at construction time. Plain methods encode
	// each source return immediately; modifier methods first normalize native
	// values for chain threading, then encode only the outer wrapper return.
	auto const& returnPlan = method.arc4MethodConfig ? signature.elements : signature.callerElements;
	bool const anyWork = std::any_of(returnPlan.begin(), returnPlan.end(),
		[](auto const& p) { return p.encoded || p.masked; });
	bool const encodeReturnsAtBuildTime = arc4Returns && _func.modifiers().empty() && anyWork;
	if (encodeReturnsAtBuildTime)
	{
		// SolReturnStatement encodes each return in place. Asm bodies are unchecked
		// (Yul wraps mod 2^256): the encoder wraps `value % 2^N` before encoding.
		m_functionCtx->returnWirePlan = returnPlan;
		m_functionCtx->returnAsmWrap = funcHasInlineAssembly;
		m_functionCtx->encodeReturnsAtBuildTime = true;
	}

	m_functionCtx->frameIsProgram =
		_func.visibility() == solidity::frontend::Visibility::Internal
		|| _func.visibility() == solidity::frontend::Visibility::Private
		// fallback/receive are ONLY router-dispatched (Solidity has no
		// `this.fallback()` form), so an asm `return(o,s)` inside them ends
		// the whole call. Without the halt the router's post-call void
		// carrier lands AFTER the fallback's own answer log and, as the
		// LAST log, clobbers it (callers would decode an empty answer).
		|| _func.isFallback() || _func.isReceive();
	// Legacy runs a function and its modifiers in one frame. A fallback that re-points its calldata parameter under a
	// modifier that can run the body more than once is handed its calldata, and the parameter's coordinates, by the
	// chain's entry, so that each run starts where the last one left the parameter.
	if (_func.isFallback() && !m_typeMapper.profile().viaIRSequencing && !_func.parameters().empty()
		&& m_typeMapper.program().callablesWithCalldata.contains(_func.id())
		&& SolcFacts::repeatsBody(_func, &m_exprBuilder->currentContract))
	{
		auto const* parameter = _func.parameters().front().get();
		m_functionCtx->fallbackCalldataHandedIn = !parameter->name().empty()
			&& (assignedParameters(_func).contains(parameter)
				|| SolcFacts::assignedInModifierArguments(_func).contains(parameter));
	}
	auto const built = buildCallableBody(*m_functionCtx, _func, method.args, paramDecodes);
	method.body = built.body;
	m_functionCtx->callableId = 0;
	m_functionCtx->frameIsProgram = false;

	// For a CHAIN-lowered modifier'd function the return params are THREADED
	// in/out as call args (buildModifierChain), so the OUTER method owns their
	// defaults and allocation effects; repeating them would reset them on every `_;`.
	if (_func.modifiers().empty())
		emitNamedReturnInits(*method.body, _func, m_typeMapper, method.sourceLocation);

	// The chain's links are built last, but the body already names the results they thread.
	std::optional<int> const chain = _func.modifiers().empty()
		? std::nullopt : std::optional<int>(awst::NameGen::next("ModifierChainBuilder.modChainCounter"));
	emitImplicitReturn(*method.body, method.returnType, _func, m_typeMapper, *m_functionCtx,
		{.encodeReturns = encodeReturnsAtBuildTime, .returnPlan = &returnPlan, .asmWrap = funcHasInlineAssembly,
			.chain = chain},
		method.sourceLocation);

	// Plain-method return sites are already encoded. Modifier chains must keep
	// native values until every before/after-placeholder action has run.
	if (encodeReturnsAtBuildTime)
		method.returnType = signature.wireType;
	else if (method.body && !returnPlan.empty())
	{
		// Only returned values cross the promoted/wire boundary: named return locals keep their solc-mapped type,
		// which the modifier chain's native input/output locals rely on.
		auto plan = returnPlan;
		if (!method.arc4MethodConfig || (arc4Returns && _func.modifiers().empty()))
			for (auto& item: plan)
			{
				item.isSigned = false;
				item.encoded = false;
				item.masked = false;
			}
		transformReturnValues(method.body->body, m_typeMapper, plan, funcHasInlineAssembly, /*wire=*/false);
	}

	applyParamDecodeNames(paramDecodes, method);

	// Modifiers → a per-modifier SUBROUTINE CHAIN (mirrors solc's IR modifier lowering,
	// `IRGenerator::generateModifier`): `__mod{i}_N` + `__body_N` subs, each threading the
	// return params in/out and taking the parameters as decoded values. This
	// avoids textual expansion entirely: each `_` builds a fresh call to the
	// next member. The entry decodes the ABI parameters once, as for an unmodified method.
	std::vector<std::shared_ptr<awst::Statement>> deferredDecodes = makeParamDecodeStatements(paramDecodes);
	if (!_func.modifiers().empty())
	{
		{
			// The chain's links run in this function's frame: their memory
			// decisions (ContractContext::preserveMemoryObjects) are the
			// function's, as the memory representation planned its modifier
			// locals. The cleared id would select the program-wide default.
			solidity::ScopedSaveAndRestore frameOwner(m_functionCtx->callableId, _func.id());
			buildModifierChain(_func, method, paramDecodes, built.shadows, chain);
		}
		if (arc4Returns && anyWork)
		{
			// Native normalization already handled signed extension, masking,
			// and assembly wrap. The dispatch boundary only needs ARC4 encoding.
			auto dispatchPlan = returnPlan;
			for (auto& item: dispatchPlan)
			{
				item.isSigned = false;
				item.masked = false;
			}
			transformReturnValues(
				method.body->body, m_typeMapper, dispatchPlan,
				/*asmWrap=*/false, /*wire=*/true);
			method.returnType = signature.wireType;
		}
	}

	awst::prependAll(method.body->body, deferredDecodes);
	finishAbiEntry(method, _func, /*_ensureBudget=*/true);
	return method;
}


std::optional<awst::ARC4MethodConfig> ContractBuilder::buildARC4Config(
	solidity::frontend::FunctionDefinition const& _func,
	awst::SourceLocation const& _loc
)
{
	using namespace solidity::frontend;

	auto vis = _func.visibility();

	if (vis == Visibility::Private || vis == Visibility::Internal)
		return std::nullopt;
	// fallback and receive are reached through the bare-call and unmatched-
	// selector routes (SelectorRouter), never as ARC4 methods.
	if (_func.isFallback() || _func.isReceive())
		return std::nullopt;

	return awst::ARC4MethodConfig(awst::makeAbiMethodConfig(_func.name(), _loc,
		_func.stateMutability() == StateMutability::View || _func.stateMutability() == StateMutability::Pure));
}


} // namespace puyasol::builder
