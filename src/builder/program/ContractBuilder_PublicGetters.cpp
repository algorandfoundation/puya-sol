#include "builder/program/ContractBuilder.h"
#include "awst/NameGen.h"
#include "builder/storage/slot/EvmSlotLowering.h"
#include "Logger.h"
#include "builder/program/AWSTBuilder.h"
#include "builder/solc/StateVarWalker.h"
#include "builder/abi/AbiValidation.h"
#include "builder/abi/CallBoundary.h"
#include "builder/types/TypeCoercion.h"
#include "builder/types/SolIntType.h"
#include "builder/abi/EvmValueCodec.h"
#include "builder/solc/SolcTypes.h"

#include <libsolidity/ast/ASTVisitor.h>

namespace puyasol::builder
{

namespace
{

using Expr = std::shared_ptr<awst::Expression>;

Expr packGetterValues(TypeMapper& types, std::vector<Expr> values,
	awst::SourceLocation const& loc,
	std::optional<std::vector<std::string>> names = std::nullopt, std::string structName = "tuple")
{
	if (values.size() == 1) return std::move(values.front());
	std::vector<awst::WType const*> fields;
	for (auto const& value: values) fields.push_back(value->wtype);
	auto tuple = awst::makeTupleExpression(
		types.createType<awst::WTuple>(std::move(fields), std::move(names), std::move(structName)), loc);
	tuple->items = std::move(values);
	return tuple;
}

/// Physical readers return native values; this one boundary owns cleanup,
/// signed extension, and wire encoding for every getter shape.
Expr finishGetterRead(TypeMapper& types, solidity::frontend::FunctionType const& getter,
	AccessorPlan const& plan, Expr value, std::vector<std::shared_ptr<awst::Statement>>& pre,
	awst::SourceLocation const& loc, std::string structName)
{
	auto const& returns = getter.returnParameterTypes();
	auto values = returns.size() == 1 ? std::vector<Expr>{std::move(value)}
		: awst::tupleItems(std::move(value), loc, &pre);
	for (size_t i = 0; i < returns.size(); ++i)
		values[i] = encodeReturnElement(
			valueFromArc4(types, returns[i], std::move(values[i]), loc), plan.returns[i], loc,
			false, types.profile().contractAbi != ContractAbi::Evm);
	return packGetterValues(types, std::move(values), loc, getter.returnParameterNames(), std::move(structName));
}

// ── buildPublicStateVariableGetters readers ─────────────────────────────
// solc's accessor `v(a0, …, an)` reads `v[a0]…[an]` and returns the leaf, or
// the struct members the accessor exposes. Each parameter steps one level the
// way an index expression does in that layout.

Expr getterArg(awst::ContractMethod const& getter, size_t i, awst::SourceLocation const& loc)
{
	return awst::makeVarExpression(getter.args[i].name, getter.args[i].wtype, loc);
}

/// The type one accessor parameter indexes to; nullptr past the declared chain.
solidity::frontend::Type const* indexedType(solidity::frontend::Type const* container)
{
	if (auto const* mapping = typeAs<solidity::frontend::MappingType>(container))
		return mapping->valueType();
	if (auto const* array = typeAs<solidity::frontend::ArrayType>(container);
		array && !array->isByteArrayOrString())
		return array->baseType();
	return nullptr;
}

/// EvmSlotLowering::indexAddr per parameter, then the
/// leaf (or each exposed member) at its word address.
Expr buildSlotAccessorRead(ContractContext& ctx, TypeMapper& tm,
	solidity::frontend::VariableDeclaration const& var, awst::ContractMethod const& getter,
	awst::Block& body, awst::SourceLocation const& loc)
{
	EvmSlotLowering low(ctx, *ctx.currentScope, loc);
	auto addr = low.addrForStateVar(var);
	solidity::frontend::Type const* type = var.type();
	for (size_t i = 0; addr && i < getter.args.size(); ++i)
	{
		auto const* container = type;
		type = indexedType(container);
		addr = type ? low.indexAddr(std::move(*addr), getterArg(getter, i, loc), container) : std::nullopt;
	}
	Expr value;
	auto const* structType = typeAs<solidity::frontend::StructType>(type);
	if (addr && structType)
	{
		auto const& names = var.functionType(false)->returnParameterNames();
		// Every member is read at the struct's first slot: computed once when more than one is read.
		auto const base = names.size() > 1 ? ctx.emitSequencedOperand({}, std::move(addr->slot), true, loc) : addr->slot;
		std::vector<Expr> members;
		for (auto const& name: names)
		{
			auto const* member = structType->memberType(name);
			members.push_back(low.readAny(low.memberAddr(base, structType, name, member), member));
		}
		value = packGetterValues(tm, std::move(members), loc);
	}
	else if (addr)
		value = low.readAny(*addr, type);
	awst::appendAll(body.body, ctx.takePreEffects());
	awst::appendAll(body.body, ctx.takePostEffects());
	if (!value)
		Logger::instance().warning("skipping auto-getter for public state variable '"
			+ var.name() + "' (shape not yet supported; write an explicit getter)", loc);
	return value;
}

/// Compile-time constant getter: return the initializer value directly.
std::shared_ptr<awst::Expression> buildConstantGetterRead(
	ContractContext& exprBuilder,
	solidity::frontend::VariableDeclaration const& var,
	awst::WType const* returnType,
	awst::Block& body,
	awst::SourceLocation const& loc)
{
	// Compile-time constant: return directly (solc refuses a constant without an initializer).
	std::shared_ptr<awst::Expression> readExpr = exprBuilder.buildExpr(*var.value());
	// The statements the initializer queued (an encoding into memory, the pinned operand of a hash) set what the
	// value reads: they run here, not in whichever body drains the queue next.
	exprBuilder.appendEffectsTo(body.body);
	if (!readExpr)
		readExpr = TypeCoercion::makeDefaultValue(returnType, loc);
	return TypeCoercion::coerceScalar(std::move(readExpr), returnType, loc);
}

/// Immutable or transient getter (value types only): read its named binding.
std::shared_ptr<awst::Expression> buildSimpleGetterRead(
	TypeMapper& tm,
	StorageMapper& sm,
	TransientStorage& ts,
	solidity::frontend::VariableDeclaration const& var,
	awst::SourceLocation const& loc)
{
	// Transient vars read through TransientStorage.
	if (var.referenceLocation() == solidity::frontend::VariableDeclaration::Location::Transient
		&& ts.isTransient(var))
		return ts.buildRead(var, loc);
	// Use original storage type (not promoted return type).
	return sm.createStateRead(sm.immutableKey(var), tm.map(var.type()), loc, true);
}

/// ABI entry checks (AbiValidation.h) on the getter's wire keys, as an explicit function's.
void prependGetterAbiChecks(
	TypeMapper& types,
	solidity::frontend::TypePointers const& solParamTypes,
	AccessorPlan const& plan,
	awst::Block& body,
	awst::SourceLocation const& loc)
{
	if (types.profile().contractAbi == ContractAbi::Evm) return;
	std::vector<std::shared_ptr<awst::Statement>> checks;
	for (size_t i = 0; i < solParamTypes.size() && i < plan.parameters.size(); ++i)
		appendArc4Validation(types, solParamTypes[i], awst::makeVarExpression(plan.parameters[i].wireName(),
			plan.parameters[i].wireType, loc), loc, checks);
	awst::prependAll(body.body, checks);
}

/// Getter keys arrive as ARC4 wire values at the key's declared width, as an
/// explicit function's parameters do; the decodes rebind the native names.
std::vector<ParamDecode> getterParamDecodes(AccessorPlan const& plan, awst::SourceLocation const& loc)
{
	std::vector<ParamDecode> decodes;
	for (auto const& parameter: plan.parameters)
		if (parameter.wireType != parameter.type)
			decodes.push_back(ParamDecode{parameter, loc});
	return decodes;
}

/// The ARC-56 struct name of a getter that returns several values, a struct's members: the struct's own name when
/// it returns every member (the same definition), else `<struct>Getter` (solc's getter leaves out mappings and
/// arrays), so that no two definitions share a name. Under the EVM profile the ARC-56 lists no methods, and the
/// default name keeps the getter's EVM return tail shared with other tuples of its shape (evmRetTailKey).
std::string getterStructName(TypeMapper& _types, solidity::frontend::VariableDeclaration const& _var, size_t _returned)
{
	using namespace solidity::frontend;
	if (_types.profile().contractAbi == ContractAbi::Evm) return "tuple";
	Type const* type = _var.type();
	while (true)
		if (auto const* mapping = typeAs<MappingType>(type)) type = mapping->valueType();
		else if (auto const* array = typeAs<ArrayType>(type); array && !array->isByteArrayOrString())
			type = array->baseType();
		else break;
	auto const* structure = typeAs<StructType>(type);
	if (!structure) return "tuple";
	auto const& name = _types.map(structure)->name();
	return _returned == structure->structDefinition().members().size() ? name : name + "Getter";
}

} // namespace

void ContractBuilder::buildPublicStateVariableGetters(
	solidity::frontend::ContractDefinition const& _contract,
	awst::Contract& _contractNode,
	std::set<std::string>& _translatedFunctions)
{
	forEachStateVar(_contract, [&](auto const* var)
	{
		if (!var->isPartOfExternalInterface())
			return;
		if (_translatedFunctions.count(var->name()))
			return; // explicit getter already exists

		// Getter type: param types (mapping keys, array indices) + return types (struct filtering).
		auto getterFuncType = var->functionType(/*_internal=*/false);
		if (!getterFuncType)
			return;

		_translatedFunctions.insert(var->name());

		auto loc = makeLoc(var->location());

		awst::ContractMethod getter(m_contractId, var->name(), awst::WType::voidType(), {}, loc);
		getter.pure = var->isConstant();

		getter.arc4MethodConfig = awst::makeAbiMethodConfig(var->name(), loc, /*readonly=*/true);
		getter.documentation = natspecDocumentation(var->annotation(), {"notice", "dev"},
			var->documentation() ? makeLoc(var->documentation()->location()) : loc);

		// The accessor's boundary: the selector (SelectorSemantics) reads the same plan.
		auto const plan = planAccessor(m_typeMapper, *getterFuncType);
		auto const& solParamTypes = getterFuncType->parameterTypes();
		for (auto const& parameter: plan.parameters)
			getter.args.emplace_back(parameter.name, parameter.type, loc);

		auto const& solReturnNames = getterFuncType->returnParameterNames();
		solAssert(!plan.returns.empty(), "a getter that returns nothing (solc rejects it)");
		std::vector<awst::WType const*> returnTypes;
		for (auto const& element: plan.returns)
			returnTypes.push_back(element.nativeType);
		auto const structName = getterStructName(m_typeMapper, *var, returnTypes.size());
		getter.returnType = returnTypes.size() == 1 ? returnTypes.front()
			: m_typeMapper.createType<awst::WTuple>(std::move(returnTypes), solReturnNames, structName);

		auto body = getter.body;

		std::shared_ptr<awst::Expression> readExpr;
		// Transient vars are NOT in the storage layout (slot space is
		// persistent storage only); they take the transient
		// getter below.
		if (!var->isConstant() && !var->immutable()
			&& var->referenceLocation()
				!= solidity::frontend::VariableDeclaration::Location::Transient)
		{
			readExpr = buildSlotAccessorRead(
				*m_exprBuilder, m_typeMapper, *var, getter, *body, loc);
			if (!readExpr)
				return;   // unsupported shape (warning already logged)
		}
		else if (var->isConstant())
			readExpr = buildConstantGetterRead(
				*m_exprBuilder, *var, getter.returnType, *body, loc);
		else
		{
			// Immutables and transient variables are value types (solc refuses others): no keys.
			solAssert(getter.args.empty(), "a keyed getter outside the storage layout");
			readExpr = buildSimpleGetterRead(
				m_typeMapper, m_storageMapper, m_transientStorage, *var, loc);
		}

		prependGetterAbiChecks(m_typeMapper, solParamTypes, plan, *body, loc);
		readExpr = finishGetterRead(m_typeMapper, *getterFuncType, plan, std::move(readExpr), body->body, loc,
			structName);
		getter.returnType = readExpr->wtype;

		body->body.push_back(awst::makeReturnStatement(std::move(readExpr), loc));

		auto decodes = getterParamDecodes(plan, loc);
		applyParamDecodeNames(decodes, getter);
		awst::prependAll(getter.body->body, makeParamDecodeStatements(decodes));

		prependEnsureBudget(*getter.body, m_ensureBudget, var->name(), solParamTypes, loc);
		prependNonPayableCheck(getter); // getters are always view/non-payable

		_contractNode.methods.push_back(std::move(getter));
	});
}

} // namespace puyasol::builder
