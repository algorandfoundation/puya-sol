#include "builder/yul/AssemblyBoundary.h"
#include "builder/types/CalldataLocals.h"
#include "builder/memory/CalldataReference.h"
#include "builder/abi/EvmValueCodec.h"
#include "builder/context/ContractContext.h"
#include "builder/solc/SourceAnalysis.h"
#include "builder/solc/PreparedAssembly.h"
#include "builder/solc/SolcFacts.h"
#include "builder/types/TypeCoercion.h"
#include "builder/yul/AssemblyBuilder.h"
#include "builder/router/SelectorRouter.h"
#include "builder/solc/SolcTypes.h"

#include <algorithm>

#include <libsolidity/ast/AST.h>
#include <libsolidity/ast/ASTVisitor.h>

namespace puyasol::builder
{
using namespace solidity::frontend;

namespace
{
// Function-local: the WTuple constructor queries the WType singletons, which a
// namespace-scope object could reach before their own initialization.
awst::WTuple const& rawWordType()
{
	static awst::WTuple const type({awst::WType::biguintType()}, std::vector<std::string>{"__yul_word"});
	return type;
}
}

bool isAssemblyScalarCopy(awst::WType const* type) { return type == &rawWordType(); }

std::shared_ptr<awst::Expression> asAssemblyScalarCopy(
	std::shared_ptr<awst::Expression> word, awst::SourceLocation const& loc)
{
	auto tuple = awst::makeTupleExpression(&rawWordType(), loc);
	tuple->items.push_back(std::move(word));
	return tuple;
}

std::shared_ptr<awst::Expression> assemblyScalarCopy(ContractContext& ctx,
	VariableDeclaration const& destination, Expression const& source, awst::SourceLocation const& loc)
{
	if (!ctx.scope().bindings.assemblyWords.find(destination.id())
		|| *source.annotation().type != *destination.type()) return nullptr;
	return asAssemblyScalarCopy(ctx.assemblyWord(destination.type(), source, loc), loc);
}

std::string assemblyWordName(Context const& scope, VariableDeclaration const& declaration)
{
	auto name = scope.bindings.assemblyWords.get(declaration.id());
	return name == ScopeState::heldWord() ? scope.awstVarName(declaration) : name;
}

std::vector<bool> wordResultPositions(FunctionContext const& function)
{
	std::vector<bool> words;
	if (!function.sourceFunction) return words;
	auto const& plan = function.tr.typeMapper.functionReturnPlan(*function.sourceFunction);
	// An ABI entry returns `nativeType`, a modifier's link the chain's threaded results.
	if (function.returnType != plan.callerType) return words;
	for (auto const& element: plan.callerElements) words.push_back(element.word);
	return words;
}

std::shared_ptr<awst::Expression> readAssemblyScalar(
	Context const& scope, TypeMapper& mapper, VariableDeclaration const& declaration,
	awst::SourceLocation const& loc, std::vector<std::shared_ptr<awst::Statement>>& out)
{
	auto name = assemblyWordName(scope, declaration);
	if (name.empty()) return nullptr;
	return valueFromEvmWord(mapper, declaration.type(),
		awst::makeFittingWord32(awst::makeVarExpression(name, awst::WType::biguintType(), loc), loc),
		loc, out, PaddingPolicy::Clean);
}

std::shared_ptr<awst::Statement> writeAssemblyScalar(
	Context const& scope, TypeMapper& mapper, VariableDeclaration const& declaration,
	std::shared_ptr<awst::Expression> value, awst::SourceLocation const& loc)
{
	auto name = assemblyWordName(scope, declaration);
	if (name.empty()) return nullptr;
	if (isAssemblyScalarCopy(value->wtype))
		value = awst::makeTupleItem(std::move(value), 0, awst::WType::biguintType(), loc);
	else value = awst::makeAsBiguint(valueToEvmWord(mapper, declaration.type(),
		TypeCoercion::coerceScalar(std::move(value), mapper.map(declaration.type()), loc), loc), loc);
	return awst::makeAssignmentStatement(awst::makeVarExpression(name, awst::WType::biguintType(), loc), value, loc);
}

void declareCalldataFrame(FunctionContext& function, Block const& body)
{
	function.hasCalldataFrame |= function.tr.typeMapper.program().callablesWithCalldata.contains(function.callableId);
	struct Scanner: ASTConstVisitor
	{
		FunctionContext& fn;
		explicit Scanner(FunctionContext& function): fn(function) {}
		bool visit(VariableDeclaration const& declaration) override
		{
			if (declaration.referenceLocation() == VariableDeclaration::Location::CallData)
				fn.calldataDeclarations.insert(declaration.id());
			return true;
		}
		bool visit(InlineAssembly const& assembly) override
		{
			fn.hasCalldataFrame |= fn.tr.typeMapper.analysis().preparedAssemblies.at(assembly.id())->facts.usesCalldata;
			for (auto const& [identifier, info]: assembly.annotation().externalReferences)
				if (auto const* declaration = dynamic_cast<VariableDeclaration const*>(info.declaration);
					declaration && declaration->referenceLocation() == VariableDeclaration::Location::CallData)
				{
					fn.hasCalldataFrame = true;
					fn.calldataDeclarations.insert(declaration->id());
				}
			return false;
		}
	} scanner(function);
	body.accept(scanner);
	if (function.hasCalldataFrame && function.sourceFunction)
		for (auto const* declarations: {&function.sourceFunction->parameters(), &function.sourceFunction->returnParameters()})
			for (auto const& declaration: *declarations)
				if (declaration->type()->dataStoredIn(DataLocation::CallData))
					function.calldataDeclarations.insert(declaration->id());
}

std::vector<awst::SubroutineArgument> setOwnCalldata(FunctionContext& function, awst::SourceLocation const& loc,
	std::vector<std::shared_ptr<awst::Statement>>& out)
{
	std::vector<awst::SubroutineArgument> set;
	auto const assign = [&](std::shared_ptr<awst::VarExpression> variable, std::shared_ptr<awst::Expression> value) {
		set.emplace_back(variable->name, variable->wtype, loc);
		out.push_back(awst::makeAssignmentStatement(std::move(variable), std::move(value), loc));
	};
	auto input = CalldataLocals::blob(loc);
	std::shared_ptr<awst::Expression> data = function.inConstructor
		? std::shared_ptr<awst::Expression>(awst::makeBytesConstant({}, loc))
		// `msg.data`: the EVM profile's selector ++ body (an xchain identity's owner claim travels in the note), the
		// ARC-4 profile's application arguments joined.
		: function.tr.typeMapper.profile().xchainAccounts
			? evmMessageData(function.tr.typeMapper, loc)
			: arc4MessageData(function.tr.typeMapper, loc, awst::makeAppArg(0, loc));
	assign(input, std::move(data));
	auto const* source = function.sourceFunction;
	if (!source || !source->isFallback() || source->parameters().empty()) return set;
	auto const name = function.scope.awstVarName(*source->parameters().front());
	bool const narrow = function.tr.typeMapper.program().narrowCalldata;
	assign(CalldataLocals::offset(name, loc, narrow), awst::makeZero(loc, CalldataLocals::coordinateType(narrow)));
	assign(CalldataLocals::length(name, loc, narrow),
		TypeCoercion::coerceScalar(awst::makeLen(input, loc), CalldataLocals::coordinateType(narrow), loc));
	assign(CalldataLocals::data(name, loc), input);
	return set;
}

namespace
{
/// prepareCalldataFrame once declareCalldataFrame has run.
void prepareDeclaredCalldataFrame(FunctionContext& function, Block const& body,
	std::vector<std::shared_ptr<awst::Statement>>& prelude)
{
	if (!function.hasCalldataFrame) return;
	auto const solTypes = function.parameterSolTypes();
	auto const routes = SelectorSemantics::enabled(function.tr.typeMapper)
		? SelectorSemantics::routes(function.tr.contractCtx) : std::vector<SelectorRoute>{};
	bool const incoming = std::any_of(function.params.begin(), function.params.end(),
		[](auto const& parameter) { return parameter.first == CalldataLocals::blobName(); });
	auto const* source = function.sourceFunction;
	if (function.inConstructor || (source && (source->isFallback() || source->isReceive())))
	{
		if (!function.fallbackCalldataHandedIn)
			setOwnCalldata(function, function.tr.makeLoc(body.location()), prelude);
	}
	else if (incoming && source && source->visibility() == Visibility::External
		&& function.tr.typeMapper.profile().contractAbi == ContractAbi::Arc4
		&& !function.tr.typeMapper.program().evmCalldataRoutes)
	{
		// ARC-4 routes decode each external parameter from its own application argument; EVM calldata (either
		// profile) may alias parameter tails.
		// An external function's callers (its ARC-4 route, `this.f(...)`) build the blob from its
		// arguments: the selector and every parameter's head. An internal or public function is
		// also handed its caller's blob, the call's own calldata, of any length: no least length.
		uint64_t head = 4;
		for (auto const& parameter: source->parameters()) head += parameter->type()->calldataHeadSize();
		function.calldataMinBytes = head;
	}
	else if (!incoming)
		function.calldataMinBytes = AssemblyBuilder::prepareCalldata(function.tr.typeMapper, function.params, solTypes,
			routes, prelude, function.tr.makeLoc(body.location()),
			function.sourceFunction && function.sourceFunction->isPartOfExternalInterface());
}
} // namespace

void prepareCalldataFrame(FunctionContext& function, Block const& body,
	std::vector<std::shared_ptr<awst::Statement>>& prelude)
{
	declareCalldataFrame(function, body);
	prepareDeclaredCalldataFrame(function, body, prelude);
}

void prepareAssemblyBoundary(FunctionContext& function, Block const& body,
	std::vector<std::shared_ptr<awst::Statement>>& prelude)
{
	declareCalldataFrame(function, body);
	// The declarations this body reaches that hold the whole word (ProgramPlan::assemblyWords: the program's
	// analysis, over every body it runs), and those its own assembly names, which need one in any body.
	struct Scanner: ASTConstVisitor
	{
		TypeMapper& types;
		std::map<int64_t, VariableDeclaration const*> found;
		explicit Scanner(TypeMapper& _types): types(_types) {}
		void add(Declaration const* declaration)
		{
			if (auto const* variable = dynamic_cast<VariableDeclaration const*>(declaration);
				variable && types.program().assemblyWords.contains(variable->id()))
				found.emplace(variable->id(), variable);
		}
		bool visit(VariableDeclaration const& declaration) override
		{
			add(&declaration);
			return true;
		}
		bool visit(Identifier const& identifier) override
		{
			add(identifier.annotation().referencedDeclaration);
			return true;
		}
		bool visit(InlineAssembly const& assembly) override
		{
			for (auto const& [identifier, info]: assembly.annotation().externalReferences)
				if (auto const* declaration = dynamic_cast<VariableDeclaration const*>(info.declaration);
					declaration && info.suffix.empty() && keepsAssemblyWord(*declaration, types))
					found.emplace(declaration->id(), declaration);
			return false;
		}
	} scanner(function.tr.typeMapper);
	body.accept(scanner);
	// A parameter that passes the word holds it in its own variable (a biguint, also the local that shadows it);
	// another one's word starts as the clean word of its value.
	auto const holdsWord = [&](VariableDeclaration const& declaration) {
		if (auto const* remap = function.scope.bindings.paramRemaps.find(declaration.id()))
			return remap->type == awst::WType::biguintType();
		auto const name = function.scope.awstVarName(declaration);
		return std::any_of(function.params.begin(), function.params.end(), [&](auto const& parameter) {
			return parameter.first == name && parameter.second == awst::WType::biguintType();
		});
	};
	std::map<int64_t, VariableDeclaration const*> parameters;
	for (auto const& [id, declaration]: scanner.found)
	{
		bool const parameter = declaration->isCallableOrCatchParameter() && !declaration->isTryCatchParameter();
		if (parameter && holdsWord(*declaration))
		{
			function.bindings.assemblyWords.set(id, ScopeState::heldWord());
			continue;
		}
		function.bindings.assemblyWords.set(id,
			awst::generatedName("__asmword_") + function.scope.awstVarName(*declaration));
		if (parameter) parameters.emplace(id, declaration);
	}
	prepareDeclaredCalldataFrame(function, body, prelude);
	for (auto const& [id, declaration]: parameters)
	{
		auto loc = function.tr.makeLoc(declaration->location());
		prelude.push_back(writeAssemblyScalar(function.scope, function.tr.typeMapper, *declaration,
			awst::makeVarExpression(function.scope.awstVarName(*declaration),
				function.tr.typeMapper.map(declaration->type()), loc), loc));
	}
}

void appendCalldataParameters(CallBoundaryPlan const& plan,
	std::vector<awst::SubroutineArgument>& args, awst::SourceLocation const& loc)
{
	if (!plan.calldataFrame) return;
	auto const* coordinate = CalldataLocals::coordinateType(plan.narrowCalldata);
	args.emplace_back(CalldataLocals::blobName(), awst::WType::bytesType(), loc);
	for (auto const& parameter: plan.parameters)
		if (parameter.declaration->type()->dataStoredIn(DataLocation::CallData))
		{
			args.emplace_back(CalldataLocals::offsetName(parameter.name), coordinate, loc);
			if (CalldataReference::hasLength(parameter.declaration->type()))
				args.emplace_back(CalldataLocals::lengthName(parameter.name), coordinate, loc);
			args.emplace_back(CalldataLocals::dataName(parameter.name), awst::WType::bytesType(), loc);
		}
}

} // namespace puyasol::builder
