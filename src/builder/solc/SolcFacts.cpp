#include "builder/solc/SolcFacts.h"
#include "builder/solc/PreparedAssembly.h"
#include "builder/solc/SolcTypes.h"
#include "builder/solc/SolcConstFold.h"
#include "AvmLimits.h"
#include "Logger.h"

#include <map>

#include <libsolidity/ast/AST.h>
#include <libsolidity/ast/CallGraph.h>
#include <libsolidity/ast/ASTVisitor.h>
#include <libsolidity/ast/Types.h>
#include <libsolidity/ast/TypeProvider.h>
#include <libsolutil/CommonData.h>
#include <libsolutil/Exceptions.h>
#include <libsolutil/Keccak256.h>
#include <libsolutil/Numeric.h>

#include <algorithm>
#include <set>
#include <functional>
#include <variant>
#include <vector>

namespace puyasol::builder
{

AbiCall::AbiCall(solidity::frontend::FunctionCall const& call)
{
	using namespace solidity::frontend;
	if (call.arguments().size() != 2) throw std::logic_error("Invalid solc encodeCall arity");
	target = call.arguments()[0].get();
	auto const* function = typeAs<FunctionType>(target->annotation().type);
	type = function ? function->asExternallyCallableFunction(false) : nullptr;
	if (!type) throw std::logic_error("encodeCall target has no externally callable solc type");
	// Inline arrays also use TupleExpression; only solc's TupleType denotes
	// multiple call arguments. Match TypeChecker::typeCheckABIEncodeCallFunction.
	if (typeAs<TupleType>(call.arguments()[1]->annotation().type))
	{
		auto const* tuple = SolcFacts::expressionAs<TupleExpression>(call.arguments()[1].get());
		if (!tuple) throw std::logic_error("encodeCall tuple is not inline");
		arguments.assign(tuple->components().begin(), tuple->components().end());
	}
	else arguments.push_back(call.arguments()[1]);
	if (arguments.size() != type->parameterTypes().size())
		throw std::logic_error("encodeCall arguments disagree with solc parameter types");
	for (auto const& argument: arguments)
		if (!argument) throw std::logic_error("Missing encodeCall argument");
}

bool SolcFacts::isMemoryEncoding(solidity::frontend::FunctionCall const& call)
{
	using namespace solidity::frontend;
	auto const* type = typeAs<FunctionType>(call.expression().annotation().type);
	if (!type) return false;
	using Kind = FunctionType::Kind;
	switch (type->kind())
	{
	case Kind::BytesConcat:
	case Kind::StringConcat:
	case Kind::ABIEncode:
	case Kind::ABIEncodePacked:
	case Kind::ABIEncodeWithSelector:
	case Kind::ABIEncodeWithSignature:
	case Kind::ABIEncodeCall: return true;
	default: return false;
	}
}

bool SolcFacts::isBoundedMemoryEncoding(solidity::frontend::FunctionCall const& call)
{
	using namespace solidity::frontend;
	using Kind = FunctionType::Kind;
	if (!isMemoryEncoding(call)) return false;
	auto kind = dynamic_cast<FunctionType const&>(*call.expression().annotation().type).kind();
	bool packed = kind == Kind::ABIEncodePacked || kind == Kind::BytesConcat || kind == Kind::StringConcat;
	bool selector = kind == Kind::ABIEncodeCall || kind == Kind::ABIEncodeWithSelector || kind == Kind::ABIEncodeWithSignature;
	auto arguments = call.arguments();
	std::vector<Type const*> types;
	if (kind == Kind::ABIEncodeCall)
	{
		AbiCall facts(call);
		arguments = std::move(facts.arguments);
		types = facts.type->parameterTypes();
	}
	else
	{
		if (selector) arguments.erase(arguments.begin());
		for (auto const& argument: arguments) types.push_back(argument->annotation().type);
	}
	// A calldata bytes or string value is one AVM value: what one application argument holds. The result is one too.
	constexpr uint64_t calldataValueBytes = avm::maxAvmBytesSize;
	uint64_t remaining = avm::maxAvmBytesSize - (selector ? 4 : 0);
	uint64_t calldataUses = 0;
	for (size_t i = 0; i < types.size(); ++i)
	{
		auto const* type = types[i]->fullEncodingType(false, true, true);
		if (!type) return false;
		uint64_t size;
		auto const* bytes = typeAs<ArrayType>(type);
		bool const byteArray = bytes && bytes->isByteArrayOrString();
		if (!type->isDynamicallyEncoded())
			size = type->calldataEncodedSize(!packed || !type->isValueType());
		else if (auto const* literal = typeAs<StringLiteralType>(arguments[i]->annotation().type); literal && byteArray)
			size = packed ? literal->value().size() : 64 + ((literal->value().size() + 31) / 32) * 32;
		else if (byteArray && arguments[i]->annotation().type->dataStoredIn(DataLocation::CallData))
		{
			++calldataUses;
			size = packed ? 0 : 64 + 31; // head and padding; the data is bounded below
		}
		else return false;
		if (size > remaining) return false;
		remaining -= size;
	}
	return calldataUses * calldataValueBytes <= remaining;
}

solidity::frontend::Expression const& SolcFacts::unparenthesized(
	solidity::frontend::Expression const& expression)
{
	using namespace solidity::frontend;
	if (auto const* tuple = dynamic_cast<TupleExpression const*>(&expression);
		tuple && !tuple->isInlineArray() && tuple->components().size() == 1 && tuple->components()[0])
		return unparenthesized(*tuple->components()[0]);
	return expression;
}

solidity::frontend::VariableDeclaration const* SolcFacts::referencedVariable(
	solidity::frontend::Expression const* _expression)
{
	auto const* id = expressionAs<solidity::frontend::Identifier>(_expression);
	return id ? dynamic_cast<solidity::frontend::VariableDeclaration const*>(id->annotation().referencedDeclaration) : nullptr;
}

solidity::frontend::FunctionDefinition const* SolcFacts::userDefinedOperator(
	solidity::frontend::Expression const& _expression)
{
	using namespace solidity::frontend;
	auto const function = [](auto const* operation) -> FunctionDefinition const* {
		return operation && operation->annotation().userDefinedFunction.set()
			? *operation->annotation().userDefinedFunction : nullptr;
	};
	if (auto const* binary = expressionAs<BinaryOperation>(&_expression)) return function(binary);
	return function(expressionAs<UnaryOperation>(&_expression));
}

solidity::frontend::Expression const* SolcFacts::constantInitializer(
	solidity::frontend::Expression const& _expression)
{
	using namespace solidity::frontend;
	auto const* variable = dynamic_cast<VariableDeclaration const*>(
		ASTNode::referencedDeclaration(unparenthesized(_expression)));
	return variable && variable->isConstant() && variable->value() ? variable->value().get() : nullptr;
}

solidity::frontend::Expression const& SolcFacts::functionExpression(
	solidity::frontend::Expression const& expression)
{
	auto const& source = unparenthesized(expression);
	if (auto const* options = dynamic_cast<solidity::frontend::FunctionCallOptions const*>(&source))
		return functionExpression(options->expression());
	return source;
}

std::vector<solidity::frontend::FunctionCallOptions const*> SolcFacts::callOptions(
	solidity::frontend::Expression const& expression)
{
	std::vector<solidity::frontend::FunctionCallOptions const*> result;
	auto const* source = &unparenthesized(expression);
	while (auto const* options = dynamic_cast<solidity::frontend::FunctionCallOptions const*>(source))
	{
		result.insert(result.begin(), options);
		source = &unparenthesized(options->expression());
	}
	return result;
}

bool SolcFacts::hasEtherUnit(solidity::frontend::Expression const& _expression)
{
	namespace sf = solidity::frontend;
	struct Scan: sf::ASTConstVisitor
	{
		bool found = false;
		bool visit(sf::Literal const& _literal) override
		{
			found |= _literal.subDenomination() == sf::Literal::SubDenomination::Ether
				|| _literal.subDenomination() == sf::Literal::SubDenomination::Gwei;
			return false;
		}
	} scan;
	_expression.accept(scan);
	return scan.found;
}

bool SolcFacts::mayRunCode(solidity::frontend::Expression const& _expression)
{
	namespace sf = solidity::frontend;
	struct Scan: sf::ASTConstVisitor
	{
		bool found = false;
		bool visit(sf::FunctionCall const& _call) override
		{
			found = found || *_call.annotation().kind == sf::FunctionCallKind::FunctionCall;
			return !found;
		}
		bool visit(sf::Assignment const&) override { return !(found = true); }
		bool visit(sf::UnaryOperation const& _unary) override
		{
			auto const op = _unary.getOperator();
			found = found || op == sf::Token::Inc || op == sf::Token::Dec || op == sf::Token::Delete
				|| (_unary.annotation().userDefinedFunction.set() && *_unary.annotation().userDefinedFunction);
			return !found;
		}
		// A user-defined operator calls its (pure) function, which can write memory in assembly.
		bool visit(sf::BinaryOperation const& _binary) override
		{
			found = found || (_binary.annotation().userDefinedFunction.set() && *_binary.annotation().userDefinedFunction);
			return !found;
		}
	} scan;
	_expression.accept(scan);
	return scan.found;
}

std::optional<std::string> SolcFacts::namedSignature(solidity::frontend::Expression const& _data)
{
	namespace sf = solidity::frontend;
	auto const* encoder = expressionAs<sf::FunctionCall>(&unparenthesized(_data));
	auto const* builtin = encoder ? typeAs<sf::FunctionType>(encoder->expression().annotation().type) : nullptr;
	if (!builtin || encoder->arguments().empty()) return std::nullopt;
	auto const& first = *encoder->arguments()[0];
	sf::FunctionType const* named = nullptr;
	switch (builtin->kind())
	{
	case sf::FunctionType::Kind::ABIEncodeCall:
		named = typeAs<sf::FunctionType>(first.annotation().type);
		break;
	case sf::FunctionType::Kind::ABIEncodeWithSelector:
		if (auto const* selector = expressionAs<sf::MemberAccess>(&first); selector && selector->memberName() == "selector")
			named = typeAs<sf::FunctionType>(selector->expression().annotation().type);
		break;
	case sf::FunctionType::Kind::ABIEncodeWithSignature:
		if (auto const* literal = typeAs<sf::StringLiteralType>(first.annotation().type)) return literal->value();
		break;
	default:
		break;
	}
	if (named && named->hasDeclaration()) return named->externalSignature();
	return std::nullopt;
}

bool SolcFacts::isArrayPush(solidity::frontend::Expression const& _callee)
{
	auto const* function = dynamic_cast<solidity::frontend::FunctionType const*>(_callee.annotation().type);
	return function && function->kind() == solidity::frontend::FunctionType::Kind::ArrayPush;
}

bool SolcFacts::isThis(solidity::frontend::Expression const& expression)
{
	using namespace solidity::frontend;
	auto const& source = unparenthesized(expression);
	if (auto const* cast = dynamic_cast<solidity::frontend::FunctionCall const*>(&source);
		cast && cast->annotation().kind.set()
		&& *cast->annotation().kind == FunctionCallKind::TypeConversion
		&& cast->arguments().size() == 1
		&& (typeAs<AddressType>(source.annotation().type)
			|| typeAs<ContractType>(source.annotation().type)))
		return isThis(*cast->arguments()[0]);
	auto const* declaration = dynamic_cast<MagicVariableDeclaration const*>(ASTNode::referencedDeclaration(source));
	return declaration && declaration->name() == "this";
}

std::vector<solidity::frontend::Expression const*> SolcFacts::callArguments(
	solidity::frontend::FunctionCall const& call)
{
	using namespace solidity::frontend;
	std::vector<solidity::frontend::Expression const*> arguments;
	auto const* type = typeAs<FunctionType>(call.expression().annotation().type);
	if (type && type->hasBoundFirstArgument())
		arguments.push_back(&dynamic_cast<MemberAccess const&>(functionExpression(call.expression())).expression());
	for (auto const& argument: call.sortedArguments()) arguments.push_back(argument.get());
	return arguments;
}

bool SolcFacts::hasAbiForm(solidity::frontend::Type const* type)
{
	return type && type->interfaceType(false).get();
}

bool SolcFacts::storageCopyChecksOverlap(solidity::frontend::Type const* _to, solidity::frontend::Type const* _from)
{
	using namespace solidity::frontend;
	auto const* to = dynamic_cast<ReferenceType const*>(_to);
	auto const* from = dynamic_cast<ReferenceType const*>(_from);
	// solc asks only where it stores to a storage place, and asserts what holds there: the two types are of one
	// category and hold no mapping. A storage pointer is no place (assigning to one copies nothing), and a
	// pointer's type may hold a mapping.
	return to && from && !to->isPointer() && to->category() == from->category()
		&& to->copyRequiresRuntimeOverlapGuard(*from);
}

bool SolcFacts::isDynamicallyEncoded(solidity::frontend::Type const* type)
{
	using namespace solidity::frontend;
	if (!type) return false;
	if (hasAbiForm(type)) return type->isDynamicallyEncoded();
	if (auto const* array = typeAs<ArrayType>(type))
		return array->isDynamicallySized() || isDynamicallyEncoded(array->baseType());
	if (auto const* structure = typeAs<StructType>(type))
	{
		if (structure->recursive()) return true;
		for (auto const& member: structure->structDefinition().members())
			if (!typeAs<MappingType>(member->type()) && isDynamicallyEncoded(member->type())) return true;
	}
	return false;
}

std::vector<solidity::frontend::Expression const*> SolcFacts::referenceSources(
	solidity::frontend::Expression const& expression,
	std::function<bool(solidity::frontend::Type const*)> const& _selects)
{
	using namespace solidity::frontend;
	std::vector<solidity::frontend::Expression const*> result;
	std::function<void(solidity::frontend::Expression const&)> walk = [&](auto const& parenthesized) {
		if (_selects && !_selects(parenthesized.annotation().type)) return;
		// Parentheses are no container: `(v.c)` is `v.c` itself, whatever its type (the value-type skip below is
		// for the elements of real tuples and inline arrays, which are copied).
		auto const& value = unparenthesized(parenthesized);
		if (auto const* member = dynamic_cast<MemberAccess const*>(&value))
			return walk(member->expression());
		if (auto const* index = dynamic_cast<IndexAccess const*>(&value))
			return walk(index->baseExpression());
		if (auto const* range = dynamic_cast<IndexRangeAccess const*>(&value))
			return walk(range->baseExpression());
		if (auto const* conditional = dynamic_cast<Conditional const*>(&value))
		{
			walk(conditional->trueExpression());
			return walk(conditional->falseExpression());
		}
		if (auto const* tuple = dynamic_cast<TupleExpression const*>(&value))
		{
			// A value-typed element of a real tuple or inline array (`[s.a, s.b]`) is
			// copied, not referenced: its base is no source of the tuple.
			for (auto const& component: tuple->components())
				if (component && !(component->annotation().type && component->annotation().type->isValueType()))
					walk(*component);
			return;
		}
		// `a = b` as a value is the reference both sides now share.
		if (auto const* assignment = dynamic_cast<Assignment const*>(&value);
			assignment && assignment->assignmentOperator() == Token::Assign)
		{
			walk(assignment->leftHandSide());
			return walk(assignment->rightHandSide());
		}
		if (auto const* call = dynamic_cast<solidity::frontend::FunctionCall const*>(&value);
			call && call->annotation().kind.set() && *call->annotation().kind == FunctionCallKind::TypeConversion
			&& call->arguments().size() == 1)
			return walk(*call->arguments()[0]);
		result.push_back(&value);
	};
	walk(expression);
	return result;
}

std::vector<solidity::frontend::Expression const*> SolcFacts::retainedMemoryArguments(
	solidity::frontend::Expression const& expression)
{
	using namespace solidity::frontend;
	std::vector<solidity::frontend::Expression const*> result;
	auto shared = [&](auto const* source) {
		auto const* type = source->annotation().type;
		if (!type || type->isValueType() || !type->dataStoredIn(DataLocation::Memory)) return false;
		if (auto const* call = expressionAs<solidity::frontend::FunctionCall>(source))
		{
			if (call->annotation().kind.set() && *call->annotation().kind == FunctionCallKind::StructConstructorCall)
				return !retainedMemoryArguments(*call).empty();
			if (auto const* function = typeAs<FunctionType>(call->expression().annotation().type);
				function && function->kind() == FunctionType::Kind::ObjectCreation) return false;
		}
		return true;
	};
	auto retain = [&](auto const& arguments) {
		for (auto const& argument: arguments)
			if (auto const* type = argument->annotation().type;
				type && !type->isValueType() && type->dataStoredIn(DataLocation::Memory))
			{
				auto roots = referenceSources(*argument);
				if (std::any_of(roots.begin(), roots.end(), shared)) result.push_back(argument.get());
			}
	};
	if (auto const* call = expressionAs<solidity::frontend::FunctionCall>(&expression);
		call && call->annotation().kind.set() && *call->annotation().kind == FunctionCallKind::StructConstructorCall)
		retain(call->sortedArguments());
	else if (auto const* tuple = expressionAs<TupleExpression>(&expression); tuple && tuple->isInlineArray())
		retain(tuple->components());
	return result;
}

solidity::frontend::FunctionDefinition const* SolcFacts::resolveFunction(
	solidity::frontend::Expression const& expression,
	solidity::frontend::ContractDefinition const* mostDerived)
{
	using namespace solidity::frontend;
	auto const& callee = functionExpression(expression);
	auto const* function = dynamic_cast<solidity::frontend::FunctionDefinition const*>(
		ASTNode::referencedDeclaration(callee));
	if (!function)
		return nullptr;

	// ASTNode::resolveFunctionCall and IRGeneratorForStatements use this same
	// lookup for direct calls and function values. Keep expression identity:
	// modifiers from different bases may name the same referenced declaration.
	if (auto const* member = dynamic_cast<MemberAccess const*>(&callee))
	{
		auto const& lookup = member->annotation().requiredLookup;
		solAssert(lookup.set(), "Missing solc function lookup fact");
		if (*lookup == VirtualLookup::Super)
		{
			auto const* type = typeAs<TypeType>(member->expression().annotation().type);
			auto const* owner = type ? typeAs<ContractType>(type->actualType()) : nullptr;
			solAssert(mostDerived && owner && owner->isSuper(), "Missing solc super context");
			auto const* start = owner->contractDefinition().superContract(*mostDerived);
			solAssert(start, "Missing solc super successor");
			auto const* resolved = resolveVirtualIn(*function, *mostDerived, start);
			solAssert(resolved, "Missing solc super target");
			return resolved;
		}
		solAssert(*lookup == VirtualLookup::Static, "Unexpected solc member lookup");
	}
	else if (auto const* identifier = dynamic_cast<solidity::frontend::Identifier const*>(&callee))
	{
		solAssert(identifier->annotation().requiredLookup.set()
			&& *identifier->annotation().requiredLookup == VirtualLookup::Virtual,
			"Unexpected solc identifier lookup");
		if (mostDerived && function->virtualSemantics())
			if (auto const* resolved = resolveVirtualIn(*function, *mostDerived))
				return resolved;
	}
	return function;
}

solidity::frontend::FunctionDefinition const* SolcFacts::resolveVirtualIn(
	solidity::frontend::FunctionDefinition const& _function,
	solidity::frontend::ContractDefinition const& _host,
	solidity::frontend::ContractDefinition const* _searchStart)
{
	using namespace solidity::frontend;
	if (_function.isFallback()) return _host.fallbackFunction();
	if (_function.isReceive()) return _host.receiveFunction();
	if (_function.isConstructor() || _function.isFree() || _function.libraryFunction()
		|| (!_searchStart && !_function.virtualSemantics()))
		return &_function;
	auto const& bases = _host.annotation().linearizedBaseContracts;
	if (!_function.annotation().contract
		|| std::find(bases.begin(), bases.end(), _function.annotation().contract) == bases.end())
		return nullptr;
	// solc's own search (AST.cpp FunctionDefinition::resolveVirtual), without its final
	// same-data-location assertion.
	auto const* wanted = TypeProvider::function(_function)->asExternallyCallableFunction(false);
	bool searching = _searchStart != nullptr;
	for (auto const* contract: bases)
	{
		if (searching && contract != _searchStart) continue;
		searching = false;
		for (auto const* candidate: contract->definedFunctions(_function.name()))
			if ((candidate->isImplemented() || !_searchStart)
				&& FunctionType(*candidate).asExternallyCallableFunction(false)->hasEqualParameterTypes(*wanted))
				return candidate;
	}
	return nullptr;
}

bool SolcFacts::internalSignatureMatches(
	solidity::frontend::FunctionDefinition const& _function,
	solidity::frontend::FunctionType const& _type)
{
	if (!_function.isOrdinary()) return false;
	auto const* candidate = _function.functionType(true);
	return candidate && candidate->hasEqualParameterTypes(_type)
		&& candidate->hasEqualReturnTypes(_type);
}

solidity::frontend::FunctionDefinition const* SolcFacts::resolveInternalCall(
	solidity::frontend::FunctionCall const& call,
	solidity::frontend::ContractDefinition const* mostDerived)
{
	using namespace solidity::frontend;
	if (!call.annotation().kind.set()
		|| *call.annotation().kind != FunctionCallKind::FunctionCall)
		return nullptr;
	auto const* type = typeAs<FunctionType>(call.expression().annotation().type);
	if (!type || (type->kind() != FunctionType::Kind::Internal
		&& type->kind() != FunctionType::Kind::DelegateCall))
		return nullptr;
	auto const* function = resolveFunction(call.expression(), mostDerived);
	if (function && type->kind() == FunctionType::Kind::DelegateCall
		&& (!function->annotation().contract || !function->annotation().contract->isLibrary()))
		return nullptr;
	return function;
}

bool SolcFacts::runsInLinkedLibrary(solidity::frontend::FunctionDefinition const& _function,
	std::set<std::string> const& _linked)
{
	using namespace solidity::frontend;
	auto const* library = _function.annotation().contract;
	return library && library->isLibrary() && _linked.contains(library->name())
		&& (_function.visibility() == Visibility::External || _function.visibility() == Visibility::Public);
}

bool SolcFacts::runsLibraryInPlace(solidity::frontend::FunctionCall const& _call, std::set<std::string> const& _linked)
{
	using namespace solidity::frontend;
	auto const* type = dynamic_cast<FunctionType const*>(_call.expression().annotation().type);
	if (!type || type->kind() != FunctionType::Kind::DelegateCall) return false;
	auto const* function = libraryCallee(_call);
	return !function || !runsInLinkedLibrary(*function, _linked);
}

solidity::frontend::FunctionDefinition const* SolcFacts::libraryCallee(solidity::frontend::FunctionCall const& _call)
{
	using namespace solidity::frontend;
	auto const* member = expressionAs<MemberAccess>(&functionExpression(_call.expression()));
	return member ? dynamic_cast<FunctionDefinition const*>(member->annotation().referencedDeclaration) : nullptr;
}

void SolcFacts::forEachBaseConstructorCall(solidity::frontend::ContractDefinition const& _host,
	std::function<void(solidity::frontend::FunctionDefinition const&,
		std::vector<solidity::frontend::Expression const*> const&)> const& _visit)
{
	using namespace solidity::frontend;
	for (auto const& [constructor, node]: _host.annotation().baseConstructorArguments)
	{
		auto const* invocation = dynamic_cast<ModifierInvocation const*>(node);
		auto const* arguments = invocation ? invocation->arguments()
			: dynamic_cast<InheritanceSpecifier const&>(*node).arguments();
		if (!arguments || arguments->empty()) continue;
		std::vector<solidity::frontend::Expression const*> expressions;
		for (auto const& argument: *arguments) expressions.push_back(argument.get());
		_visit(*constructor, expressions);
	}
}

void SolcFacts::forEachConstantInitializer(solidity::frontend::ASTNode const& _root,
	NodeSet<solidity::frontend::VariableDeclaration>& _seen,
	std::function<void(solidity::frontend::Expression const&)> const& _visit)
{
	namespace sf = solidity::frontend;
	struct Scan: sf::ASTConstVisitor
	{
		NodeSet<sf::VariableDeclaration>& seen;
		std::vector<sf::VariableDeclaration const*> found;
		explicit Scan(NodeSet<sf::VariableDeclaration>& _set): seen(_set) {}
		void named(sf::Declaration const* _declaration)
		{
			auto const* variable = dynamic_cast<sf::VariableDeclaration const*>(_declaration);
			if (variable && variable->isConstant() && variable->value() && seen.insert(variable).second)
				found.push_back(variable);
		}
		bool visit(sf::Identifier const& _identifier) override
		{
			named(_identifier.annotation().referencedDeclaration);
			return true;
		}
		bool visit(sf::MemberAccess const& _member) override
		{
			named(_member.annotation().referencedDeclaration);
			return true;
		}
	} scan(_seen);
	_root.accept(scan);
	// An initializer can name further constants: `found` grows while its entries are walked.
	for (size_t i = 0; i < scan.found.size(); ++i)
	{
		auto const& initializer = *scan.found[i]->value();
		_visit(initializer);
		initializer.accept(scan);
	}
}

solidity::frontend::ModifierDefinition const* SolcFacts::logicSigMarker(
	solidity::frontend::ContractDefinition const& contract)
{
	using namespace solidity::frontend;
	for (auto const* base: contract.annotation().linearizedBaseContracts)
		if (base->sourceUnitName() == "libs/AVM.sol" && base->name() == "LogicSig"
			&& base->abstract() && base->functionModifiers().size() == 1)
		{
			auto const* marker = base->functionModifiers().front();
			if (marker->name() == "logicsig" && marker->parameters().empty()
				&& marker->isImplemented() && marker->body().statements().size() == 1
				&& dynamic_cast<PlaceholderStatement const*>(marker->body().statements()[0].get()))
				return marker;
		}
	return nullptr;
}

bool SolcFacts::marksLogicSig(solidity::frontend::FunctionDefinition const& function,
	solidity::frontend::ContractDefinition const& host)
{
	auto const* marker = logicSigMarker(host);
	if (!marker) return false;
	for (auto const& invocation: function.modifiers())
		if (resolveModifier(*invocation, &host) == marker) return true;
	return false;
}

namespace
{
/// The placeholders of a modifier's body, and whether one sits inside a loop.
struct PlaceholderScan: solidity::frontend::ASTConstVisitor
{
	unsigned placeholders = 0;
	bool inLoop = false;
	bool visit(solidity::frontend::PlaceholderStatement const&) override { ++placeholders; inLoop = inLoop || loops; return false; }
	bool visit(solidity::frontend::ForStatement const&) override { ++loops; return true; }
	void endVisit(solidity::frontend::ForStatement const&) override { --loops; }
	bool visit(solidity::frontend::WhileStatement const&) override { ++loops; return true; }
	void endVisit(solidity::frontend::WhileStatement const&) override { --loops; }
private:
	unsigned loops = 0;
};
}

bool SolcFacts::endsAtPlaceholder(solidity::frontend::ModifierDefinition const& _modifier)
{
	using namespace solidity::frontend;
	if (!_modifier.isImplemented()) return false;
	auto const& statements = _modifier.body().statements();
	if (statements.empty() || !dynamic_cast<PlaceholderStatement const*>(statements.back().get())) return false;
	PlaceholderScan scan;
	_modifier.body().accept(scan);
	return scan.placeholders == 1;
}

bool SolcFacts::repeatsPlaceholder(solidity::frontend::ModifierDefinition const& _modifier)
{
	if (!_modifier.isImplemented()) return false;
	PlaceholderScan scan;
	_modifier.body().accept(scan);
	return scan.placeholders > 1 || scan.inLoop;
}

bool SolcFacts::repeatsBody(solidity::frontend::FunctionDefinition const& _function,
	solidity::frontend::ContractDefinition const* _host)
{
	for (auto const& invocation: _function.modifiers())
		if (auto const* modifier = resolveModifier(*invocation, _host); modifier && repeatsPlaceholder(*modifier))
			return true;
	return false;
}

NodeSet<solidity::frontend::VariableDeclaration> SolcFacts::assignedInModifierArguments(
	solidity::frontend::FunctionDefinition const& _function,
	solidity::frontend::ModifierInvocation const* _invocation)
{
	using namespace solidity::frontend;
	struct Scan: ASTConstVisitor
	{
		NodeSet<VariableDeclaration> parameters, written;
		bool visit(Identifier const& _identifier) override
		{
			auto const* variable = dynamic_cast<VariableDeclaration const*>(_identifier.annotation().referencedDeclaration);
			if (_identifier.annotation().willBeWrittenTo && parameters.contains(variable)) written.insert(variable);
			return false;
		}
	} scan;
	for (auto const& parameter: _function.parameters()) scan.parameters.insert(parameter.get());
	for (auto const& invocation: _function.modifiers())
		if (auto const* arguments = invocation->arguments(); arguments && (!_invocation || invocation.get() == _invocation))
			for (auto const& argument: *arguments) argument->accept(scan);
	return std::move(scan.written);
}

solidity::frontend::ModifierDefinition const* SolcFacts::resolveModifier(
	solidity::frontend::ModifierInvocation const& invocation,
	solidity::frontend::ContractDefinition const* mostDerived)
{
	using namespace solidity::frontend;
	auto const* modifier = dynamic_cast<ModifierDefinition const*>(
		invocation.name().annotation().referencedDeclaration);
	if (!modifier)
		return nullptr;
	auto const& lookup = invocation.name().annotation().requiredLookup;
	solAssert(lookup.set(), "Missing solc modifier lookup fact");
	switch (*lookup)
	{
	case VirtualLookup::Static: return modifier;
	case VirtualLookup::Virtual:
	{
		// solc's lookup asserts when the host does not inherit the modifier's contract.
		auto const* owner = dynamic_cast<ContractDefinition const*>(modifier->scope());
		if (!mostDerived || !modifier->virtualSemantics() || !owner) return modifier;
		auto const& bases = mostDerived->annotation().linearizedBaseContracts;
		if (std::find(bases.begin(), bases.end(), owner) == bases.end()) return modifier;
		return &modifier->resolveVirtual(*mostDerived);
	}
	case VirtualLookup::Super:
		solAssert(false, "Solc does not permit super modifier lookup");
	}
	return nullptr;
}

std::vector<solidity::frontend::InlineAssembly const*> SolcFacts::creationAssemblies(
	solidity::frontend::ContractDefinition const& _contract)
{
	namespace sf = solidity::frontend;
	struct Scan: sf::ASTConstVisitor
	{
		std::vector<sf::InlineAssembly const*> found;
		bool visit(sf::InlineAssembly const& _assembly) override
		{
			found.push_back(&_assembly);
			return false;
		}
	} scan;
	auto const& graph = _contract.annotation().creationCallGraph;
	if (!graph.set() || !*graph)
		return {};
	// solc keys every reachable caller, leaf functions included.
	for (auto const& [node, _]: (*graph)->edges)
		if (auto const* callable = std::get_if<sf::CallableDeclaration const*>(&node))
			(*callable)->accept(scan);
	return scan.found;
}


std::vector<uint8_t> SolcFacts::externalSelector(
	solidity::frontend::FunctionType const& _function)
{
	auto bytes = solidity::toBigEndian(_function.externalIdentifier());
	return {bytes.end() - 4, bytes.end()};
}

std::vector<solidity::frontend::Type const*> SolcFacts::abiTypes(
	std::vector<solidity::frontend::Type const*> const& _types)
{
	using namespace solidity::frontend;
	std::vector<Type const*> types;
	for (auto const* type: _types)
		types.push_back(type->dataStoredIn(DataLocation::Storage) ? TypeProvider::uint256() : type);
	return types;
}

std::vector<uint8_t> SolcFacts::externalSelector(std::string const& _signature)
{
	auto hash = solidity::util::keccak256(_signature).asBytes();
	return {hash.begin(), hash.begin() + 4};
}

std::vector<uint8_t> SolcFacts::signatureHash(std::string const& _signature)
{
	return solidity::util::keccak256(_signature).asBytes();
}

std::vector<uint8_t> SolcFacts::interfaceId(
	solidity::frontend::ContractDefinition const& _contract)
{
	auto id = _contract.interfaceId();
	return {
		static_cast<uint8_t>((id >> 24) & 0xff),
		static_cast<uint8_t>((id >> 16) & 0xff),
		static_cast<uint8_t>((id >> 8) & 0xff),
		static_cast<uint8_t>(id & 0xff),
	};
}

} // namespace puyasol::builder
