/// @file AssemblyWords.cpp
/// Which narrow value declarations of a program hold the whole Yul word, and through which calls it crosses.
///
/// solc keeps a narrow value (`uint8`, `bool`, `bytes1`, an EVM address, an internal function pointer) as one
/// stack word and cleans it only where a use depends on the bits above its type: a comparison, checked
/// arithmetic, an index, a storage or memory write, an encoding, and under via-IR a conversion to another type
/// (`convert_*`; puya-sol cleans there under legacy too). A copy, a conversion to the same type, a conditional, an
/// internal call's argument and result (a user-defined operator's too), a modifier's and a base constructor's
/// argument move the word as it is, in both pipelines, so a word inline assembly wrote reaches the assembly that
/// reads it there.

#include "builder/solc/SourceAnalysis.h"
#include "builder/solc/NodeOrder.h"
#include "builder/abi/EvmValueCodec.h"
#include "builder/solc/PreparedAssembly.h"
#include "builder/solc/SolcFacts.h"
#include "builder/solc/SolcTypes.h"
#include "builder/types/TypeMapper.h"

#include <libsolidity/ast/AST.h>
#include <libsolidity/ast/ASTVisitor.h>

#include <algorithm>
#include <optional>
#include <vector>

namespace puyasol::builder
{
using namespace solidity::frontend;

bool keepsAssemblyWord(VariableDeclaration const& declaration, TypeMapper const& types)
{
	if (declaration.isStateVariable() || declaration.isConstant()) return false;
	auto const* type = underlyingType(declaration.type());
	if (auto const* integer = typeAs<IntegerType>(type)) return integer->numBits() < 256;
	if (auto const* bytes = typeAs<FixedBytesType>(type)) return bytes->numBytes() < 32;
	if (typeAs<BoolType>(type) || typeAs<EnumType>(type)) return true;
	if (typeAs<AddressType>(type) || typeAs<ContractType>(type))
		return types.profile().addressWidth() == AddressWidth::Evm160;
	auto const* function = typeAs<FunctionType>(type);
	return function && function->kind() == FunctionType::Kind::Internal;
}

namespace
{

bool internalCall(FunctionCall const& call)
{
	auto const* type = typeAs<FunctionType>(call.expression().annotation().type);
	return call.annotation().kind.set() && *call.annotation().kind == FunctionCallKind::FunctionCall
		&& type && type->kind() == FunctionType::Kind::Internal;
}

/// A value moved into a declaration without cleaning: an initial value, an assigned value, an argument, a returned
/// value. `component`: the result of a call that returns several. `argument`: the value a call, a modifier invocation
/// or a base constructor call passes its parameter.
struct Flow
{
	VariableDeclaration const* destination;
	Expression const* value;
	std::optional<size_t> component;
	bool argument = false;
};

struct Flows: ASTConstVisitor
{
	ProgramPlan const& program;
	bool const viaIR;
	std::vector<Flow> flows;
	/// The declarations assembly names, and those it assigns.
	NodeSet<VariableDeclaration> named, assigned;

	Flows(ProgramPlan const& _program, bool _viaIR): program(_program), viaIR(_viaIR) {}

	void bind(VariableDeclaration const* destination, Expression const& value, std::optional<size_t> component = {},
		bool argument = false)
	{
		if (destination) flows.push_back({destination, &value, component, argument});
	}
	void pass(VariableDeclaration const* parameter, Expression const& value) { bind(parameter, value, {}, true); }
	/// `destinations[i] = value` component-wise: a tuple's components, or the results of a call.
	void bindAll(std::vector<VariableDeclaration const*> const& destinations, Expression const& value)
	{
		if (destinations.size() == 1)
		{
			bind(destinations.front(), value);
			return;
		}
		auto const* tuple = SolcFacts::expressionAs<TupleExpression>(&value);
		for (size_t i = 0; i < destinations.size(); ++i)
			if (tuple && !tuple->isInlineArray())
			{
				if (i < tuple->components().size() && tuple->components()[i])
					bind(destinations[i], *tuple->components()[i]);
			}
			else bind(destinations[i], value, i);
	}
	void assign(Expression const& lhs, Expression const& rhs)
	{
		auto const* left = SolcFacts::expressionAs<TupleExpression>(&lhs);
		if (!left || left->isInlineArray())
		{
			bind(SolcFacts::referencedVariable(&lhs), rhs);
			return;
		}
		auto const* right = SolcFacts::expressionAs<TupleExpression>(&rhs);
		for (size_t i = 0; i < left->components().size(); ++i)
			if (auto const& component = left->components()[i])
			{
				if (right && !right->isInlineArray())
				{
					if (i < right->components().size() && right->components()[i])
						assign(*component, *right->components()[i]);
				}
				else bind(SolcFacts::referencedVariable(component.get()), rhs, i);
			}
	}

	bool visit(VariableDeclarationStatement const& statement) override
	{
		if (!statement.initialValue()) return true;
		std::vector<VariableDeclaration const*> destinations;
		for (auto const& declaration: statement.declarations()) destinations.push_back(declaration.get());
		bindAll(destinations, *statement.initialValue());
		return true;
	}
	bool visit(Assignment const& assignment) override
	{
		if (assignment.assignmentOperator() == Token::Assign)
			assign(assignment.leftHandSide(), assignment.rightHandSide());
		return true;
	}
	bool visit(Return const& statement) override
	{
		auto const* results = statement.annotation().functionReturnParameters;
		if (!statement.expression() || !results || results->parameters().empty()) return true;
		std::vector<VariableDeclaration const*> destinations;
		for (auto const& result: results->parameters()) destinations.push_back(result.get());
		bindAll(destinations, *statement.expression());
		return true;
	}
	bool visit(FunctionCall const& call) override
	{
		if (!internalCall(call)) return true;
		auto const* type = typeAs<FunctionType>(call.expression().annotation().type);
		// Legacy cleans the value a bound function is called on; via-IR passes it as it is.
		bool const cleanedReceiver = !viaIR && type->hasBoundFirstArgument();
		auto const& site = program.callSite(call, program.contract());
		for (auto const* target: site.targets)
			for (size_t i = 0; i < site.arguments.size() && i < target->parameters().size(); ++i)
				if (site.arguments[i] && !(cleanedReceiver && i == 0))
					pass(target->parameters()[i].get(), *site.arguments[i]);
		return true;
	}
	/// A user-defined operator calls its free function as an internal call does: the operands as they are.
	bool visit(BinaryOperation const& operation) override
	{
		if (auto const* function = SolcFacts::userDefinedOperator(operation))
		{
			pass(function->parameters()[0].get(), operation.leftExpression());
			pass(function->parameters()[1].get(), operation.rightExpression());
		}
		return true;
	}
	bool visit(UnaryOperation const& operation) override
	{
		if (auto const* function = SolcFacts::userDefinedOperator(operation))
			pass(function->parameters()[0].get(), operation.subExpression());
		return true;
	}
	bool visit(ModifierInvocation const& invocation) override
	{
		auto const* modifier = SolcFacts::resolveModifier(invocation, &program.contract());
		if (!modifier || !invocation.arguments()) return true;
		auto const& arguments = *invocation.arguments();
		for (size_t i = 0; i < arguments.size() && i < modifier->parameters().size(); ++i)
			pass(modifier->parameters()[i].get(), *arguments[i]);
		return true;
	}
	bool visit(InlineAssembly const& assembly) override
	{
		auto const& prepared = *program.source().preparedAssemblies.at(assembly.id());
		for (auto const& [identifier, reference]: prepared.externalReferences)
			if (auto const* declaration = dynamic_cast<VariableDeclaration const*>(reference.declaration);
				declaration && reference.suffix.empty())
			{
				named.insert(declaration);
				if (prepared.facts.assignedVariables.contains(identifier->name.str())) assigned.insert(declaration);
			}
		return false;
	}

	/// The declarations whose word `value` is, as solc holds it: a variable, through parentheses, same-type
	/// conversions, conditionals and assignments, and the result an internal call returns (`component` of several;
	/// also in `results`). A function with modifiers hands its results back through the modifier chain, which
	/// cleans them.
	void carried(Expression const& value, std::optional<size_t> component, std::vector<VariableDeclaration const*>& out,
		std::vector<VariableDeclaration const*>& results) const
	{
		auto const& expression = SolcFacts::unparenthesized(value);
		auto const* call = SolcFacts::expressionAs<FunctionCall>(&expression);
		if (call && internalCall(*call))
		{
			for (auto const* target: program.callSite(*call, program.contract()).targets)
				if (target->modifiers().empty() && component.value_or(0) < target->returnParameters().size())
				{
					out.push_back(target->returnParameters()[component.value_or(0)].get());
					results.push_back(out.back());
				}
			return;
		}
		auto const* type = expression.annotation().type;
		auto const same = [&](Expression const& part) {
			return type && part.annotation().type && *part.annotation().type == *type;
		};
		if (component)
		{
			// Component `i` of a tuple, or of a branch of a conditional between tuples that is not converted: via-IR
			// converts a branch of another tuple type as a whole, cleaning every component; legacy converts it
			// component by component and leaves a component of the conditional's type as it is.
			auto const componentType = [&](Expression const& part) -> Type const* {
				auto const* tuple = typeAs<TupleType>(part.annotation().type);
				return tuple && *component < tuple->components().size() ? tuple->components()[*component] : nullptr;
			};
			if (auto const* tuple = SolcFacts::expressionAs<TupleExpression>(&expression); tuple && !tuple->isInlineArray())
			{
				if (*component < tuple->components().size() && tuple->components()[*component])
					carried(*tuple->components()[*component], std::nullopt, out, results);
			}
			else if (auto const* conditional = SolcFacts::expressionAs<Conditional>(&expression))
				for (auto const* branch: {&conditional->trueExpression(), &conditional->falseExpression()})
				{
					auto const* own = componentType(*branch);
					auto const* whole = componentType(expression);
					bool const kept = viaIR ? same(*branch) : own && whole && *own == *whole;
					if (kept) carried(*branch, component, out, results);
				}
			return;
		}
		if (auto const* declaration = SolcFacts::referencedVariable(&expression))
		{
			out.push_back(declaration);
			return;
		}
		// A user-defined operator's result: its free function's, which has no modifiers.
		if (auto const* function = SolcFacts::userDefinedOperator(expression))
		{
			if (!function->returnParameters().empty())
			{
				out.push_back(function->returnParameters().front().get());
				results.push_back(out.back());
			}
			return;
		}
		if (auto const* conditional = SolcFacts::expressionAs<Conditional>(&expression))
		{
			for (auto const* branch: {&conditional->trueExpression(), &conditional->falseExpression()})
				if (same(*branch)) carried(*branch, std::nullopt, out, results);
		}
		else if (auto const* assignment = SolcFacts::expressionAs<Assignment>(&expression))
		{
			if (assignment->assignmentOperator() == Token::Assign && same(assignment->rightHandSide()))
				carried(assignment->rightHandSide(), std::nullopt, out, results);
		}
		else if (call && call->annotation().kind.set() && *call->annotation().kind == FunctionCallKind::TypeConversion
			&& call->arguments().size() == 1 && same(*call->arguments().front()))
			carried(*call->arguments().front(), std::nullopt, out, results);
	}
};

} // namespace

void analyzeAssemblyWords(ProgramPlan& program, TypeMapper const& types)
{
	Flows flows(program, types.profile().viaIRSequencing);
	program.forEachBody([&](ASTNode const& body, bool) { body.accept(flows); });
	SolcFacts::forEachBaseConstructorCall(program.contract(), [&](FunctionDefinition const& constructor,
		std::vector<Expression const*> const& arguments) {
		for (size_t i = 0; i < arguments.size() && i < constructor.parameters().size(); ++i)
			if (arguments[i]) flows.pass(constructor.parameters()[i].get(), *arguments[i]);
	});
	auto const valueType = [](Flow const& flow) -> Type const* {
		auto const* type = flow.value->annotation().type;
		if (!flow.component) return type;
		auto const* tuple = typeAs<TupleType>(type);
		return tuple && *flow.component < tuple->components().size() ? tuple->components()[*flow.component] : nullptr;
	};
	// The declarations that can hold a word assembly wrote: what assembly assigns, and what that reaches.
	std::set<int64_t> dirty;
	for (auto const* declaration: flows.assigned)
		if (keepsAssemblyWord(*declaration, types)) dirty.insert(declaration->id());
	// The parameters such a word is passed to, and the results whose word a call site moves on.
	std::set<int64_t> passed, crossing;
	for (bool changed = true; changed;)
	{
		changed = false;
		for (auto const& flow: flows.flows)
		{
			auto const* type = valueType(flow);
			if (!type || *type != *flow.destination->type() || !keepsAssemblyWord(*flow.destination, types)) continue;
			std::vector<VariableDeclaration const*> sources, results;
			flows.carried(*flow.value, flow.component, sources, results);
			if (std::none_of(sources.begin(), sources.end(),
					[&](auto const* source) { return dirty.contains(source->id()); }))
				continue;
			changed |= dirty.insert(flow.destination->id()).second;
			if (flow.argument) changed |= passed.insert(flow.destination->id()).second;
			for (auto const* result: results)
				if (dirty.contains(result->id())) changed |= crossing.insert(result->id()).second;
		}
	}
	program.assemblyWords = dirty;
	for (auto const* declaration: flows.named)
		if (keepsAssemblyWord(*declaration, types)) program.assemblyWords.insert(declaration->id());
	// A parameter such a word is passed to takes the word; a result one leaves by is the word.
	program.wordBoundaries = crossing;
	program.wordBoundaries.insert(passed.begin(), passed.end());
}

std::set<size_t> ProgramPlan::pointerWordPositions(FunctionType const& type, bool _returns) const
{
	std::set<size_t> result;
	if (type.kind() != FunctionType::Kind::Internal) return result;
	for (auto const& [_, function]: functionDeclarations)
		if (function && SolcFacts::internalSignatureMatches(*function, type))
		{
			auto const& positions = _returns ? function->returnParameters() : function->parameters();
			for (size_t i = 0; i < positions.size(); ++i)
				if (wordBoundaries.contains(positions[i]->id())) result.insert(i);
		}
	return result;
}

} // namespace puyasol::builder
