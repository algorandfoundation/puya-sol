/// @file MemoryRepresentation.cpp
/// Which memory aggregates need the arena pointer representation. Identity is
/// the pointer model's default; a declaration stays a unique stack value only
/// when nothing can observe its identity. Keyed by solc declaration identity,
/// with host-resolved edges and one fixed point per emitted program.

#include "builder/solc/SourceAnalysis.h"
#include "builder/solc/PreparedAssembly.h"
#include "builder/solc/SolcFacts.h"
#include "builder/solc/SolcConstFold.h"
#include "builder/abi/EvmValueCodec.h"
#include "builder/types/Arc4Defaults.h"
#include "builder/types/TypeMapper.h"
#include "builder/solc/SolcTypes.h"
#include "builder/memory/StorageMemoryCopy.h"
#include "AvmLimits.h"

#include <libsolidity/ast/AST.h>
#include <libsolidity/ast/ASTVisitor.h>
#include <libsolidity/ast/Types.h>

#include <algorithm>
#include <functional>
#include <iterator>
#include <map>
#include <optional>
#include <set>
#include <stdexcept>
#include <string>
#include <utility>
#include <vector>

namespace puyasol::builder
{
using namespace solidity::frontend;

namespace
{

bool isMemoryReference(Type const* type)
{
	auto const* reference = dynamic_cast<ReferenceType const*>(type);
	return reference && reference->location() == DataLocation::Memory;
}

/// A memory reference, or a tuple with one among its components.
bool holdsReference(Type const* type)
{
	if (isMemoryReference(type)) return true;
	auto const* tuple = typeAs<TupleType>(type);
	return tuple && std::any_of(tuple->components().begin(), tuple->components().end(), holdsReference);
}

/// Arrays, bytes, strings and structs in memory: every reference type whose
/// identity a program can observe.
bool isMemoryAggregate(VariableDeclaration const* declaration)
{
	if (!declaration || declaration->isStateVariable() || !isMemoryReference(declaration->type()))
		return false;
	return typeAs<ArrayType>(declaration->type()) != nullptr
		|| typeAs<StructType>(declaration->type()) != nullptr;
}

VariableDeclaration const* memoryRoot(Expression const& expression)
{
	auto const* declaration = SolcFacts::referencedVariable(&SolcFacts::functionExpression(expression));
	return isMemoryAggregate(declaration) ? declaration : nullptr;
}

/// The memory aggregate variable an access path starts from (`v`, `v[i]`, `s.f[i]`), or nullptr.
VariableDeclaration const* accessRoot(Expression const& expression)
{
	auto const* current = &SolcFacts::functionExpression(expression);
	for (;;)
		if (auto const* index = SolcFacts::expressionAs<IndexAccess>(current))
			current = &SolcFacts::functionExpression(index->baseExpression());
		else if (auto const* member = SolcFacts::expressionAs<MemberAccess>(current))
			current = &SolcFacts::functionExpression(member->expression());
		else break;
	return memoryRoot(*current);
}

/// Calls that share memory with the callee. A public library function is a
/// delegatecall with ABI-copied arguments and results, so it shares nothing,
/// whichever way the backend reaches it.
bool internalCall(FunctionCall const& call)
{
	auto const* type = typeAs<FunctionType>(call.expression().annotation().type);
	return call.annotation().kind.set() && *call.annotation().kind == FunctionCallKind::FunctionCall
		&& type && type->kind() == FunctionType::Kind::Internal;
}

bool structConstructor(FunctionCall const* call)
{
	return call && call->annotation().kind.set() && *call->annotation().kind == FunctionCallKind::StructConstructorCall;
}

/// Upper bound of a static type's ARC4 bytes (a bool counts one byte).
std::optional<uint64_t> staticBytes(Type const& type, TypeMapper& types)
{
	auto const size = computeEncodedElementSize(types.mapSolTypeToARC4(&type));
	if (size.kind == EncodedSize::Kind::Packed) return 1;
	if (size.kind != EncodedSize::Kind::Fixed) return std::nullopt;
	return size.bytes;
}

std::optional<uint64_t> freshValueBytes(Expression const& expression, Type const& target, TypeMapper& types);

/// Bytes of an aggregate of fresh parts: each dynamic part adds its head offset.
std::optional<uint64_t> partsBytes(std::vector<Expression const*> const& parts,
	std::vector<Type const*> const& targets, TypeMapper& types)
{
	if (parts.size() != targets.size()) return std::nullopt;
	uint64_t total = 0;
	for (size_t i = 0; i < parts.size(); ++i)
	{
		auto bytes = parts[i] ? freshValueBytes(*parts[i], *targets[i], types) : std::nullopt;
		if (!bytes) return std::nullopt;
		total += *bytes + (staticBytes(*targets[i], types) ? 0 : 2);
	}
	return total;
}

/// Bytes of a freshly built memory value held as one ARC4 value; nullopt
/// when no static bound exists. Uses solc's checked fold for counts.
std::optional<uint64_t> freshValueBytes(Expression const& expression, Type const& target, TypeMapper& types)
{
	if (auto bytes = staticBytes(target, types)) return bytes;
	auto const& value = SolcFacts::unparenthesized(expression);
	if (auto const* literal = SolcFacts::expressionAs<Literal>(&value)) return 2 + literal->value().size();
	auto const* array = typeAs<ArrayType>(&target);
	if (auto const* tuple = SolcFacts::expressionAs<TupleExpression>(&value); tuple && tuple->isInlineArray() && array)
	{
		std::vector<Expression const*> parts;
		for (auto const& component: tuple->components()) parts.push_back(component.get());
		return partsBytes(parts, std::vector<Type const*>(parts.size(), array->baseType()), types);
	}
	auto const* call = SolcFacts::expressionAs<FunctionCall>(&value);
	if (!call || !call->annotation().kind.set()) return std::nullopt;
	if (*call->annotation().kind == FunctionCallKind::StructConstructorCall)
	{
		auto const* structure = typeAs<StructType>(&target);
		if (!structure) return std::nullopt;
		std::vector<Type const*> members;
		for (auto const& member: structure->memoryMemberTypes()) members.push_back(member);
		return partsBytes(SolcFacts::callArguments(*call), members, types);
	}
	auto const* function = typeAs<FunctionType>(call->expression().annotation().type);
	auto arguments = SolcFacts::callArguments(*call);
	if (*call->annotation().kind != FunctionCallKind::FunctionCall || !function
		|| function->kind() != FunctionType::Kind::ObjectCreation || arguments.size() != 1 || !array)
		return std::nullopt;
	auto count = SolcConstFold::integerValue(*arguments[0]);
	if (!count || *count < 0 || *count > 65535) return std::nullopt;
	auto const n = static_cast<uint64_t>(*count);
	if (array->isByteArrayOrString()) return 2 + n;
	auto shape = arc4ArrayAllocation(types.map(array), types.mapSolTypeToARC4(array->baseType()));
	if (!shape || n > shape->capacity()) return std::nullopt;
	return shape->bytes(n);
}

/// A storage array, bytes/string or struct copied into a memory variable.
bool storageAggregate(Expression const& expression)
{
	auto const* type = expression.annotation().type;
	return (typeAs<ArrayType>(type) || typeAs<StructType>(type)) && type->dataStoredIn(DataLocation::Storage);
}

/// An ABI copy of it may keep the direct whole-value read: a dynamic array,
/// a struct with dynamic members (a static one over 4 KB can never be one value).
/// A struct without an ABI form (a mapping or an internal function pointer
/// member) has no ABI copy, and solc asserts on its encoding.
bool dynamicStorageAggregate(Expression const& expression)
{
	auto const* type = expression.annotation().type;
	if (!storageAggregate(expression)) return false;
	if (auto const* structure = typeAs<StructType>(type))
		return SolcFacts::hasAbiForm(structure) && structure->isDynamicallyEncoded();
	return type->isDynamicallySized();
}

/// Whether a function holds a memory result by reference: the finished representation plan in the lowering, the
/// decisions made so far while the analysis builds it.
using HeldByReference = std::function<bool(VariableDeclaration const&)>;

bool libraryResultIsOffset(TypeMapper& types, FunctionCall const& call, size_t index, HeldByReference const& held)
{
	auto const* function = SolcFacts::libraryCallee(call);
	if (!function || index >= function->returnParameters().size()) return false;
	auto const& result = *function->returnParameters()[index];
	// A Yul return that ends the library call hands back the frame's values (TypeMapper::functionReturnPlan).
	return result.referenceLocation() == VariableDeclaration::Location::Memory && isMemoryAggregate(&result)
		&& memoryObjectMayExceedOneValue(types, result.type())
		&& !types.program().yulReturnEndsFrame(*function) && held(result);
}

/// Only a compile-time bounded fresh value can stay in one AVM value (the leaf rule of mayExceedOneValue).
bool runtimeAllocation(Expression const& expression, TypeMapper& types, HeldByReference const& held)
{
	// A storage copy is an allocation too: one that may exceed a value
	// streams into the arena (StorageMemoryCopy).
	if (storageAggregate(expression)) return storageCopyStreams(types, expression.annotation().type);
	// Reference-bearing constructors already require a pointer head; projecting
	// it to a value here adds a copy and may exceed one AVM value.
	if (!SolcFacts::retainedMemoryArguments(expression).empty()) return true;
	auto const& value = SolcFacts::unparenthesized(expression);
	// A string literal is a fresh object of its own size (the bytes freshValueBytes counts).
	if (auto const* literal = SolcFacts::expressionAs<Literal>(&value))
		return typeAs<StringLiteralType>(literal->annotation().type) && literal->value().size() > avm::maxAvmBytesSize;
	auto const* call = SolcFacts::expressionAs<FunctionCall>(&value);
	auto const* tuple = SolcFacts::expressionAs<TupleExpression>(&value);
	if (call && SolcFacts::isMemoryEncoding(*call))
		return !SolcFacts::isBoundedMemoryEncoding(*call);
	// An in-place library call's memory result is what the caller decodes on EVM: a fresh object, as large as the
	// callee made it (SolInternalCall::ownLibraryResults).
	if (call && SolcFacts::runsLibraryInPlace(*call, types.profile().linkedLibraryCalls))
	{
		auto const* components = typeAs<TupleType>(expression.annotation().type);
		auto const count = components ? components->components().size() : size_t{1};
		for (size_t i = 0; i < count; ++i)
			if (libraryResultIsOffset(types, *call, i, held)) return true;
		return false;
	}
	bool fresh = tuple && tuple->isInlineArray();
	if (call && call->annotation().kind.set())
	{
		auto const* type = typeAs<FunctionType>(call->expression().annotation().type);
		fresh |= *call->annotation().kind == FunctionCallKind::StructConstructorCall
			|| (*call->annotation().kind == FunctionCallKind::FunctionCall
				&& type && type->kind() == FunctionType::Kind::ObjectCreation);
	}
	if (!fresh) return false;
	auto bytes = freshValueBytes(value, *expression.annotation().type, types);
	// A bytes/string value has no ARC4 length header.
	auto const* array = typeAs<ArrayType>(expression.annotation().type);
	uint64_t const header = array && array->isByteArrayOrString() ? 2 : 0;
	return !bytes || *bytes - header > avm::maxAvmBytesSize;
}

// A constructor allocates its own head, but memory-reference children still
// alias their arguments. An internal result may likewise retain an argument.
// External ABI calls copy; their arguments are not provenance of the result.
void referenceSources(Expression const& value, std::function<void(Expression const&)> const& use)
{
	if (!isMemoryReference(value.annotation().type)) return;
	for (auto const* source: SolcFacts::referenceSources(value))
	{
		use(*source);
		if (auto const* call = SolcFacts::expressionAs<FunctionCall>(source);
			call && (internalCall(*call) || structConstructor(call)))
			for (auto const* argument: SolcFacts::callArguments(*call))
				referenceSources(*argument, use);
	}
}

/// The variables `value` can be the object of; of a tuple, those of each component.
void addRoots(Expression const& value, std::set<int64_t>& roots)
{
	// abi.encodeCall wraps its borrowed arguments in a non-memory tuple.
	if (auto const* tuple = SolcFacts::expressionAs<TupleExpression>(&value);
		tuple && typeAs<TupleType>(value.annotation().type))
		for (auto const& component: tuple->components())
			if (component) addRoots(*component, roots);
	referenceSources(value, [&](Expression const& source) {
		if (auto const* root = memoryRoot(source)) roots.insert(root->id());
	});
}

/// The rules that hold a declaration in memory, with the words the debug log says each in.
enum class Rule: unsigned
{
	NamedInAssembly, ObservedFrame, UnnamedWrite, TwiceInOneCall, UnknownCallee, UseNotFollowed, ReadLate,
	MayExceedOneValue, LibraryOffset, Grown, TypeExceedsOneValue, PromotionOff, RepeatedBody, WrittenAndRepointed,
	ModifierArgument, SecondName, WrittenAndShared, Shared, CopiedArgument, LibraryResult, WrittenThrough, Count
};

constexpr char const* ruleWords[] = {
	"assembly names it",
	"assembly observes the memory of its function",
	"written through a reference without a name",
	"passed twice to one call",
	"an internal call has no known target",
	"a place that names it is not among the uses that were followed",
	"read after other code of its expression ran",
	"bound to an object that may exceed one AVM value",
	"bound to a library result that is held in memory",
	"a dynamically sized member or element of it is assigned",
	"its type exceeds one AVM value",
	"memory promotion is off",
	"a modifier can run the body of its function again",
	"a parameter written through and assigned",
	"assigned in the argument of a modifier",
	"its object has a second name",
	"written through, and handed to or from another variable",
	"shares its object with a variable held in memory",
	"takes a copy that may exceed one AVM value",
	"a library result that is an object held in memory",
	"its contents are written",
};
static_assert(std::size(ruleWords) == static_cast<size_t>(Rule::Count));

/// The declarations held in memory, each with the rules that hold it there.
class HeldInMemory
{
public:
	/// True when the declaration was not held before.
	bool insert(int64_t id, Rule rule)
	{
		auto [held, added] = m_rules.emplace(id, 0u);
		held->second |= 1u << static_cast<unsigned>(rule);
		return added;
	}
	void insert(std::set<int64_t> const& ids, Rule rule)
	{
		for (auto id: ids) insert(id, rule);
	}
	bool contains(int64_t id) const { return m_rules.contains(id); }
	/// What a held declaration hands its object to, or takes it from, is held too.
	void closeOver(std::map<int64_t, std::set<int64_t>> const& edges)
	{
		std::set<int64_t> ids;
		for (auto const& [id, _]: m_rules) ids.insert(id);
		closeOverEdges(ids, edges);
		for (auto id: ids)
			if (!contains(id)) insert(id, Rule::Shared);
	}
	/// The rules that hold `id`, in words; empty when none does.
	std::string words(int64_t id) const
	{
		std::string text;
		auto const held = m_rules.find(id);
		for (unsigned rule = 0; held != m_rules.end() && rule < static_cast<unsigned>(Rule::Count); ++rule)
			if (held->second & (1u << rule)) text += (text.empty() ? "" : "; ") + std::string(ruleWords[rule]);
		return text;
	}

private:
	std::map<int64_t, unsigned> m_rules;
};

struct RepresentationState
{
	HeldInMemory pointers;
	std::map<int64_t, VariableDeclaration const*> declarations;
	std::set<int64_t> mutated, internallyCalled;
	// Local bindings come from the transfer walk; calls add parameter bindings.
	MemoryBindingFacts bindings;
	/// (memory parameter, argument) of a callee that is reached through an ABI copy inside the program: a public
	/// library function lowered in place.
	std::vector<std::pair<int64_t, Expression const*>> copiedArguments;
	bool unknownInternalTarget = false;
};

class RepresentationScanner: public ASTConstVisitor
{
public:
	RepresentationScanner(ProgramPlan const& program, ContractDefinition const* host, RepresentationState& state)
		: m_program(program), m_host(host), m_state(state) {}

	bool visit(VariableDeclaration const& declaration) override
	{
		if (isMemoryAggregate(&declaration))
		{
			m_state.declarations.emplace(declaration.id(), &declaration);
			m_frameAggregates.insert(declaration.id());
		}
		return true;
	}

	bool visit(IndexAccess const& access) override
	{
		if (access.annotation().willBeWrittenTo) mutate(access.baseExpression());
		return true;
	}

	bool visit(IndexRangeAccess const& access) override
	{
		if (access.annotation().willBeWrittenTo) mutate(access.baseExpression());
		return true;
	}

	bool visit(MemberAccess const& access) override
	{
		if (access.annotation().willBeWrittenTo) mutate(access.expression());
		return true;
	}

	bool visit(UnaryOperation const& operation) override
	{
		// `delete x` re-points x. A deleted member or element is a write: solc marks the access as written, and
		// the access visitors record it.
		if (operation.getOperator() == Token::Delete)
			if (auto const* root = memoryRoot(SolcFacts::unparenthesized(operation.subExpression())))
				m_state.bindings.rebound.insert(root->id());
		return true;
	}

	bool visit(FunctionCall const& call) override
	{
		auto const* callee = typeAs<FunctionType>(call.expression().annotation().type);
		if (callee && callee->kind() == FunctionType::Kind::DelegateCall)
			// The callee owns a copy of each memory argument (analyzeMemoryRepresentation decides how it is held).
			if (auto const* target = dynamic_cast<FunctionDefinition const*>(
				ASTNode::referencedDeclaration(SolcFacts::functionExpression(call.expression()))))
			{
				auto const arguments = SolcFacts::callArguments(call);
				for (size_t i = 0; i < arguments.size() && i < target->parameters().size(); ++i)
					if (isMemoryAggregate(target->parameters()[i].get()))
						m_state.copiedArguments.emplace_back(target->parameters()[i]->id(), arguments[i]);
			}
		if (!internalCall(call)) return true;
		auto const& facts = m_program.callSite(call, *m_host);
		auto const& targets = facts.targets;
		auto const& arguments = facts.arguments;
		if (targets.empty())
		{
			m_state.unknownInternalTarget = true;
			std::set<int64_t> roots;
			for (auto const* argument: arguments) addRoots(*argument, roots);
			m_state.pointers.insert(roots, Rule::UnknownCallee);
		}
		for (auto const* target: targets)
		{
			m_state.internallyCalled.insert(target->id());
			bindArguments(*target, arguments);
		}
		return true;
	}

	/// Base constructor arguments are internal-call arguments of the effective
	/// specifier (inheritance list or constructor header). The argument expressions
	/// are scanned with the program's bodies (ProgramPlan::forEachBody).
	void scanBaseConstructorArguments(ContractDefinition const& host)
	{
		SolcFacts::forEachBaseConstructorCall(host, [&](FunctionDefinition const& constructor,
			std::vector<Expression const*> const& arguments) { bindArguments(constructor, arguments); });
	}

	bool visit(InlineAssembly const& assembly) override
	{
		auto const& facts = m_program.source().preparedAssemblies.at(assembly.id())->facts;
		m_rawMemory |= facts.observesMemoryLayout;
		// Any named memory reference has a numeric pointer in Yul. Keep that
		// choice in the same graph as caller/parameter and local bindings.
		for (auto const& [_, reference]: assembly.annotation().externalReferences)
			if (auto const* declaration = dynamic_cast<VariableDeclaration const*>(reference.declaration);
				isMemoryAggregate(declaration) && reference.suffix.empty())
				m_state.pointers.insert(declaration->id(), Rule::NamedInAssembly);
		return true;
	}

	void scan(FunctionDefinition const& function)
	{
		for (auto const& parameter: function.parameters()) visit(*parameter);
		for (auto const& result: function.returnParameters()) visit(*result);
		if (function.isImplemented()) function.body().accept(*this);
		for (auto const& invocation: function.modifiers())
		{
			auto const* modifier = SolcFacts::resolveModifier(*invocation, m_host);
			if (auto const* arguments = invocation->arguments())
				for (size_t i = 0; i < arguments->size(); ++i)
				{
					auto const& argument = *(*arguments)[i];
					argument.accept(*this);
					if (modifier && isMemoryAggregate(modifier->parameters().at(i).get()))
						bindReference(modifier->parameters()[i]->id(), argument);
				}
			if (modifier)
			{
				for (auto const& parameter: modifier->parameters()) visit(*parameter);
				if (modifier->isImplemented()) modifier->body().accept(*this);
			}
		}
		// An observer reaches unnamed objects in every connected frame. Keep
		// parameters, returns, locals and modifier locals in the arena, then
		// propagate that choice over the alias graph.
		if (m_rawMemory || m_program.memoryObservingCallables.contains(function.id()))
			m_state.pointers.insert(m_frameAggregates, Rule::ObservedFrame);
	}

private:
	ProgramPlan const& m_program;
	ContractDefinition const* m_host;
	RepresentationState& m_state;
	std::set<int64_t> m_frameAggregates;
	bool m_rawMemory = false;

	/// A member or an element of `value` is written.
	void mutate(Expression const& value)
	{
		// A path that does not start at a variable goes through an unnamed reference somewhere down it: a
		// conditional, a cast, an inline array, a call's result (`(pick ? a : b)[0].x = 1`, `bytes(s)[0] = c`).
		// Updating a value copy of what it refers to would lose the write, so what it can refer to is in memory.
		bool const unnamed = !accessRoot(value);
		referenceSources(value, [&](Expression const& source) {
			if (auto const* root = memoryRoot(source))
			{
				m_state.mutated.insert(root->id());
				if (unnamed) m_state.pointers.insert(root->id(), Rule::UnnamedWrite);
			}
		});
	}

	void bindArguments(FunctionDefinition const& target, std::vector<Expression const*> const& arguments)
	{
		std::map<int64_t, size_t> positions;
		for (size_t i = 0; i < arguments.size(); ++i)
			if (isMemoryAggregate(target.parameters().at(i).get()))
			{
				bindReference(target.parameters()[i]->id(), *arguments[i]);
				referenceSources(*arguments[i], [&](Expression const& source) {
					if (auto const* root = memoryRoot(source)) ++positions[root->id()];
				});
			}
		for (auto const& [root, count]: positions)
			if (count > 1) m_state.pointers.insert(root, Rule::TwiceInOneCall);
	}

	void bindReference(int64_t destination, Expression const& expression)
	{
		auto const& value = SolcFacts::functionExpression(expression);
		if (auto const* conditional = SolcFacts::expressionAs<Conditional>(&value))
		{
			bindReference(destination, conditional->trueExpression());
			bindReference(destination, conditional->falseExpression());
		}
		else m_state.bindings.bind(destination, value);
	}
};

/// What the memory references of one program are used for. A reference that is read or written through, lent to
/// a parameter, returned, bound from a call's result or copied out leaves its object with one owner at a time.
/// Any other use gives the object a second lasting name, and whatever can name it is then held in the arena. The
/// uses are a closed list: one that is not on it counts as a second name.
struct ReferenceFlow
{
	/// Declarations whose object a consumer reads after other code ran (ReferenceUses::readLate).
	std::set<int64_t> borrowed;
	/// (destination, source): the two take one representation. An argument and the parameter it is lent to, a
	/// local and the result it is returned as, a callee's result and what its caller binds it to, the candidates
	/// of an indirect call.
	std::vector<std::pair<int64_t, int64_t>> handovers;
	/// Declarations whose object has a second lasting name: bound to another variable, stored into another
	/// object, kept by a struct or an inline array that is bound or stored, or used in a way not on the list.
	std::set<int64_t> named;
	/// What a `return` hands to one result: variables, and results of the calls it returns.
	struct Returned
	{
		VariableDeclaration const* result;
		std::set<int64_t> origins;
	};
	/// Whether a result is the copy taken at the statement is known only once every call was seen.
	std::vector<Returned> returns;
	/// A reference in a place that is not on the list, or null.
	Expression const* unfollowed = nullptr;
	/// The identifiers of memory variables whose use was followed to its consumer, by AST node.
	std::set<int64_t> followed;
};

class ReferenceUses: public ASTConstVisitor
{
public:
	ReferenceUses(ProgramPlan const& program, ContractDefinition const* host, ReferenceFlow& flow)
		: m_program(program), m_host(host), m_flow(flow) {}

	void scan(FunctionDefinition const& function)
	{
		if (function.isImplemented()) walk(function.body(), {});
		// A base constructor's arguments are walked by baseConstructors().
		for (auto const& invocation: function.modifiers())
			if (auto const* modifier = SolcFacts::resolveModifier(*invocation, m_host); modifier && invocation->arguments())
				for (size_t i = 0; i < invocation->arguments()->size(); ++i)
					walk(*(*invocation->arguments())[i], {modifier->parameters().at(i).get()});
	}

	void scan(ModifierDefinition const& modifier)
	{
		if (modifier.isImplemented()) walk(modifier.body(), {});
	}

	void baseConstructors(ContractDefinition const& host)
	{
		SolcFacts::forEachBaseConstructorCall(host, [&](FunctionDefinition const& constructor,
			std::vector<Expression const*> const& arguments) {
			for (size_t i = 0; i < arguments.size(); ++i) walk(*arguments[i], {constructor.parameters().at(i).get()});
		});
	}

	/// `lentTo`: the parameters the walked expression is an argument of; none: it is copied out (a state
	/// variable's initial value).
	void walk(ASTNode const& root, std::vector<VariableDeclaration const*> lentTo)
	{
		m_lentTo = std::move(lentTo);
		m_path.clear();
		root.accept(*this);
	}

	/// The path from the walked root to the node being visited, without parentheses: every expression on it is
	/// the one SolcFacts::expressionAs sees.
	bool visitNode(ASTNode const& node) override
	{
		if (!parenthesis(node)) m_path.push_back(&node);
		return true;
	}

	void endVisitNode(ASTNode const& node) override
	{
		if (parenthesis(node)) return;
		m_path.pop_back();
		auto const* expression = dynamic_cast<Expression const*>(&node);
		if (!expression) return;
		if (auto const* call = SolcFacts::expressionAs<FunctionCall>(expression); call && internalCall(*call)) agree(*call);
		readLate(*expression);
		if (!carries(*expression)) return;
		use(*expression);
		if (SolcFacts::expressionAs<Identifier>(expression) && memoryRoot(*expression)) m_flow.followed.insert(node.id());
	}

private:
	ProgramPlan const& m_program;
	ContractDefinition const* m_host;
	ReferenceFlow& m_flow;
	std::vector<ASTNode const*> m_path;
	std::vector<VariableDeclaration const*> m_lentTo;

	static bool parenthesis(ASTNode const& node)
	{
		auto const* expression = dynamic_cast<Expression const*>(&node);
		return expression && &SolcFacts::unparenthesized(*expression) != expression;
	}

	/// The node an expression is once its parentheses are dropped: what the path holds.
	static ASTNode const* bare(Expression const& expression) { return &SolcFacts::unparenthesized(expression); }

	/// An expression whose value is followed: a memory reference, or a call whose results hold one. Parentheses,
	/// tuples, inline arrays, conditionals, casts and struct constructors only pass their operands on.
	static bool carries(Expression const& expression)
	{
		if (SolcFacts::expressionAs<Conditional>(&expression) || SolcFacts::expressionAs<TupleExpression>(&expression)) return false;
		auto const* call = SolcFacts::expressionAs<FunctionCall>(&expression);
		if (call && (!call->annotation().kind.set() || *call->annotation().kind != FunctionCallKind::FunctionCall)) return false;
		return isMemoryReference(expression.annotation().type) || (call && holdsReference(expression.annotation().type));
	}

	std::vector<FunctionDefinition const*> const& targets(FunctionCall const& call) const
	{
		return m_program.callSite(call, *m_host).targets;
	}

	/// The memory results of every function a call can reach; `position`: only that result.
	std::set<int64_t> results(FunctionCall const& call, std::optional<size_t> position = {}) const
	{
		std::set<int64_t> found;
		for (auto const* target: targets(call))
			for (size_t i = 0; i < target->returnParameters().size(); ++i)
				if ((!position || *position == i) && isMemoryAggregate(target->returnParameters()[i].get()))
					found.insert(target->returnParameters()[i]->id());
		return found;
	}

	/// The consumers that read their operands once all of them ran: a call takes its arguments then (a callee, a
	/// struct constructor, an ABI encoding, an event or an error), a tuple or an inline array its components, an
	/// assignment its right side, an element access its base. solc takes a memory operand as its reference where
	/// it is evaluated and reads the object when the consumer runs, so while other code of the consumer runs, what
	/// the operand refers to is in memory: a variable too, whose value would be copied where it stands. A consumer
	/// without a case here is taken to read every operand once all of them ran, in any order.
	void readLate(Expression const& consumer)
	{
		if (auto const* tuple = SolcFacts::expressionAs<TupleExpression>(&consumer))
		{
			// The destination of an assignment names places: nothing reads its components as values.
			if (tuple->annotation().willBeWrittenTo) return;
			std::vector<Expression const*> components;
			for (auto const& component: tuple->components()) components.push_back(component.get());
			borrow(components, /*ordered=*/true);
		}
		else if (auto const* assignment = SolcFacts::expressionAs<Assignment>(&consumer))
		{
			// solc takes the right side's reference, runs the left side, then stores the object as it is by then
			// (a tuple on the right: each of its components).
			if (SolcFacts::mayRunCode(assignment->leftHandSide())) addRoots(assignment->rightHandSide(), m_flow.borrowed);
		}
		// solc takes the reference of the base, runs the index, then reads or writes the object the reference leads
		// to: what the index writes there is found, and a base variable the index assigns still gives its old object.
		else if (auto const* access = SolcFacts::expressionAs<IndexAccess>(&consumer))
			borrow({&access->baseExpression(), access->indexExpression()}, /*ordered=*/true);
		else if (auto const* range = SolcFacts::expressionAs<IndexRangeAccess>(&consumer))
			borrow({&range->baseExpression(), range->startExpression(), range->endExpression()}, /*ordered=*/true);
		else if (auto const* call = SolcFacts::expressionAs<FunctionCall>(&consumer))
		{
			auto const arguments = SolcFacts::callArguments(*call);
			borrow(arguments, /*ordered=*/false);
			if (!SolcFacts::isMemoryEncoding(*call)) return;
			// An encoding or a concatenation borrows its operands until every argument has run, whatever the
			// others do: even an otherwise unique value can be written by a later scalar argument
			// (`bytes.concat(a, a[0] = 0x71)` reads the updated `a`). A bounded last argument has no later
			// operand to be read across; abi.encodeCall's last argument is a tuple of several operands.
			bool const retainLast = !SolcFacts::isBoundedMemoryEncoding(*call)
				|| dynamic_cast<FunctionType const&>(*call->expression().annotation().type).kind() == FunctionType::Kind::ABIEncodeCall;
			for (size_t i = 0; i < arguments.size(); ++i)
				if (retainLast || i + 1 < arguments.size()) addRoots(*arguments[i], m_flow.borrowed);
		}
		// A conditional runs its condition, then the one branch it hands on: none of its code runs after that branch.
		else if (!SolcFacts::expressionAs<Conditional>(&consumer)) borrow(operands(consumer), /*ordered=*/false);
	}

	/// The expressions directly under `consumer`.
	static std::vector<Expression const*> operands(Expression const& consumer)
	{
		struct Collect: ASTConstVisitor
		{
			ASTNode const& root;
			std::vector<Expression const*> found;
			explicit Collect(ASTNode const& node): root(node) {}
			bool visitNode(ASTNode const& node) override
			{
				if (&node == &root) return true;
				if (auto const* expression = dynamic_cast<Expression const*>(&node)) found.push_back(expression);
				return false;
			}
		} collect(consumer);
		consumer.accept(collect);
		return collect.found;
	}

	/// Operands one consumer reads once all of them ran: each that holds a memory reference is borrowed when
	/// another runs code (SolcFacts::mayRunCode: a call, an assignment, an increment, a decrement, a delete or a
	/// user-defined operator; an operand with none writes nothing). `ordered`: only a later operand runs after it
	/// (the components of a tuple, left to right in both pipelines; call arguments run in the pipeline's order).
	/// An operand that is a tuple is borrowed with each of its components.
	void borrow(std::vector<Expression const*> const& operands, bool ordered)
	{
		for (size_t i = 0; i < operands.size(); ++i)
		{
			auto const* operand = operands[i];
			if (!operand || !holdsReference(operand->annotation().type)) continue;
			for (size_t j = ordered ? i + 1 : 0; j < operands.size(); ++j)
				if (j != i && operands[j] && SolcFacts::mayRunCode(*operands[j]))
				{
					addRoots(*operand, m_flow.borrowed);
					break;
				}
		}
	}

	/// What an expression can refer to: the variables its paths start at, and the internal calls whose results
	/// it is or reaches into. An object built here and not yet named has neither. The paths are the ones of
	/// SolcFacts::referenceSources, followed only while they hold a memory reference.
	void origins(Expression const& expression, std::set<int64_t>& names, std::vector<FunctionCall const*>& calls)
	{
		for (auto const* source: SolcFacts::referenceSources(expression, holdsReference))
			if (auto const* declaration = memoryRoot(*source)) names.insert(declaration->id());
			else if (auto const* call = SolcFacts::expressionAs<FunctionCall>(source))
			{
				if (!call->annotation().kind.set()) m_flow.unfollowed = m_flow.unfollowed ? m_flow.unfollowed : source;
				else if (*call->annotation().kind != FunctionCallKind::FunctionCall)
					// A struct holds its arguments (a cast is walked through: it is its operand).
					for (auto const& argument: call->arguments()) origins(*argument, names, calls);
				else if (internalCall(*call)) calls.push_back(call);
				// Any other call returns an object nothing else names: an external call, `new`, an ABI decoding.
			}
			else if (!SolcFacts::expressionAs<Identifier>(source) && !SolcFacts::expressionAs<Literal>(source))
				m_flow.unfollowed = m_flow.unfollowed ? m_flow.unfollowed : source;
	}

	void name(std::set<int64_t> const& names, std::vector<FunctionCall const*> const& calls)
	{
		m_flow.named.insert(names.begin(), names.end());
		for (auto const* call: calls)
			for (auto id: results(*call)) m_flow.named.insert(id);
	}

	void handOver(VariableDeclaration const& destination, std::set<int64_t> const& sources)
	{
		if (!isMemoryAggregate(&destination)) return;
		for (auto source: sources) m_flow.handovers.emplace_back(destination.id(), source);
	}

	void unknown(Expression const& expression, std::set<int64_t> const& names, std::vector<FunctionCall const*> const& calls)
	{
		name(names, calls);
		if (!m_flow.unfollowed) m_flow.unfollowed = &expression;
	}

	/// The candidates of an indirect call take one representation per parameter and per result.
	void agree(FunctionCall const& call)
	{
		auto const& all = targets(call);
		for (auto const* target: all)
		{
			for (size_t i = 0; i < target->parameters().size(); ++i)
				handOver(*target->parameters()[i], {all.front()->parameters().at(i)->id()});
			for (size_t i = 0; i < target->returnParameters().size(); ++i)
				handOver(*target->returnParameters()[i], {all.front()->returnParameters().at(i)->id()});
		}
	}

	static void leaves(Expression const& target, std::vector<Expression const*>& out)
	{
		auto const& value = SolcFacts::unparenthesized(target);
		if (auto const* tuple = SolcFacts::expressionAs<TupleExpression>(&value); tuple && !tuple->isInlineArray())
		{
			for (auto const& component: tuple->components())
				if (component) leaves(*component, out);
		}
		else out.push_back(&value);
	}

	void use(Expression const& expression)
	{
		std::set<int64_t> names;
		std::vector<FunctionCall const*> calls;
		origins(expression, names, calls);
		if (names.empty() && calls.empty()) return;
		// The value is a call's results themselves (handed over as they are), or something that names objects.
		auto const* handed = SolcFacts::expressionAs<FunctionCall>(&expression);
		if (handed && !internalCall(*handed)) handed = nullptr;
		ASTNode const* child = &expression;
		// The position in the one tuple between the value and its consumer, when there is exactly one.
		std::optional<size_t> position;
		unsigned tuples = 0;
		for (size_t i = m_path.size(); i-- > 0; child = m_path[i])
		{
			auto const* parent = m_path[i];
			// The statements a value ends in; everything else on the path is an expression.
			auto const* inside = dynamic_cast<Expression const*>(parent);
			if (auto const* tuple = SolcFacts::expressionAs<TupleExpression>(inside))
			{
				if (!tuple->isInlineArray())
				{
					++tuples;
					for (size_t k = 0; k < tuple->components().size(); ++k)
						if (tuple->components()[k] && bare(*tuple->components()[k]) == child) position = k;
				}
				continue;
			}
			if (auto const* conditional = SolcFacts::expressionAs<Conditional>(inside))
			{
				if (bare(conditional->condition()) == child) return unknown(expression, names, calls);
				continue;
			}
			if (auto const* member = SolcFacts::expressionAs<MemberAccess>(inside))
			{
				// `x.f()` with a function attached to the type: `x` is its first argument.
				auto const* function = typeAs<FunctionType>(member->annotation().type);
				auto const* call = function && function->hasBoundFirstArgument() && i > 0
					? SolcFacts::expressionAs<FunctionCall>(dynamic_cast<Expression const*>(m_path[i - 1])) : nullptr;
				if (call && internalCall(*call)) lend(*call, 0, names, calls, handed);
				return;
			}
			if (SolcFacts::expressionAs<IndexAccess>(inside) || SolcFacts::expressionAs<IndexRangeAccess>(inside)) return;
			if (auto const* assignment = SolcFacts::expressionAs<Assignment>(inside))
			{
				if (bare(assignment->leftHandSide()) == child) return;
				std::vector<Expression const*> all, chosen;
				leaves(assignment->leftHandSide(), all);
				// One tuple level on both sides: the target at the value's position.
				auto const* left = SolcFacts::expressionAs<TupleExpression>(&assignment->leftHandSide());
				if (tuples == 1 && position && left && *position < left->components().size())
				{
					if (left->components()[*position]) leaves(*left->components()[*position], chosen);
				}
				else chosen = all;
				return bind(chosen, {}, names, calls, tuples == 0 ? handed : nullptr);
			}
			if (auto const* declaration = dynamic_cast<VariableDeclarationStatement const*>(parent))
			{
				std::vector<VariableDeclaration const*> chosen;
				for (size_t k = 0; k < declaration->declarations().size(); ++k)
					if (declaration->declarations()[k] && (tuples != 1 || !position || *position == k))
						chosen.push_back(declaration->declarations()[k].get());
				return bind({}, chosen, names, calls, tuples == 0 ? handed : nullptr);
			}
			if (auto const* statement = dynamic_cast<Return const*>(parent))
			{
				auto const& declared = statement->annotation().functionReturnParameters->parameters();
				for (size_t k = 0; k < declared.size(); ++k)
				{
					if (!isMemoryAggregate(declared[k].get()) || (tuples == 1 && position && *position != k)) continue;
					ReferenceFlow::Returned returned{declared[k].get(), names};
					for (auto const* call: calls)
					{
						// A call returned as it is hands each result to the result at its position.
						auto ids = results(*call, call == handed && tuples == 0 && declared.size() > 1 ? std::optional<size_t>{k} : std::nullopt);
						returned.origins.insert(ids.begin(), ids.end());
					}
					m_flow.returns.push_back(std::move(returned));
				}
				return;
			}
			// Dropped; or an external call whose results the clauses receive as copies.
			if (dynamic_cast<ExpressionStatement const*>(parent) || dynamic_cast<TryStatement const*>(parent)) return;
			if (auto const* unary = SolcFacts::expressionAs<UnaryOperation>(inside))
			{
				if (unary->getOperator() == Token::Delete) return;
				return unknown(expression, names, calls);
			}
			if (auto const* call = SolcFacts::expressionAs<FunctionCall>(inside))
			{
				if (bare(call->expression()) == child || !call->annotation().kind.set()) return unknown(expression, names, calls);
				if (*call->annotation().kind == FunctionCallKind::TypeConversion)
				{
					// `bytes(s)` is the same object: on to its consumer. `bytes32(b)` reads it.
					if (!isMemoryReference(call->annotation().type)) return;
					continue;
				}
				// A struct holds its arguments: on to what consumes the struct.
				if (*call->annotation().kind == FunctionCallKind::StructConstructorCall) continue;
				auto const* type = typeAs<FunctionType>(call->expression().annotation().type);
				if (type && type->kind() == FunctionType::Kind::Internal)
				{
					auto arguments = call->sortedArguments();
					for (size_t k = 0; k < arguments.size(); ++k)
						if (bare(*arguments[k]) == child)
							return lend(*call, k + (type->hasBoundFirstArgument() ? 1 : 0), names, calls, handed);
					return unknown(expression, names, calls);
				}
				if (type && copies(type->kind())) return;
				return unknown(expression, names, calls);
			}
			return unknown(expression, names, calls);
		}
		// The walked expression itself: an argument of a modifier or of a base constructor, or a value copied out.
		for (auto const* parameter: m_lentTo) lendTo(*parameter, names, calls);
	}

	/// Calls that copy their arguments.
	static bool copies(FunctionType::Kind kind)
	{
		using K = FunctionType::Kind;
		switch (kind)
		{
		case K::External: case K::DelegateCall: case K::BareCall: case K::BareCallCode: case K::BareDelegateCall:
		case K::BareStaticCall: case K::Creation: case K::KECCAK256: case K::SHA256: case K::RIPEMD160:
		case K::ERC7201: case K::Event: case K::Error: case K::Revert: case K::Require: case K::ArrayPush:
		case K::BytesConcat: case K::StringConcat: case K::ABIEncode: case K::ABIEncodePacked:
		case K::ABIEncodeWithSelector: case K::ABIEncodeCall: case K::ABIEncodeWithSignature: case K::ABIDecode:
			return true;
		default:
			return false;
		}
	}

	void lendTo(VariableDeclaration const& parameter, std::set<int64_t> const& names, std::vector<FunctionCall const*> const& calls)
	{
		handOver(parameter, names);
		for (auto const* call: calls) handOver(parameter, results(*call));
	}

	void lend(FunctionCall const& call, size_t index, std::set<int64_t> const& names,
		std::vector<FunctionCall const*> const& calls, FunctionCall const*)
	{
		// No known callee: the scan holds every parameter of the program in the arena.
		if (targets(call).empty()) return name(names, calls);
		for (auto const* target: targets(call)) lendTo(*target->parameters().at(index), names, calls);
	}

	/// A value bound by a declaration or an assignment. `handed`: the value is this call's results.
	void bind(std::vector<Expression const*> const& targets, std::vector<VariableDeclaration const*> declared,
		std::set<int64_t> const& names, std::vector<FunctionCall const*> const& calls, FunctionCall const* handed)
	{
		std::set<int64_t> stored;
		std::vector<FunctionCall const*> storedCalls;
		bool store = false;
		for (auto const* target: targets)
			if (auto const* declaration = memoryRoot(*target)) declared.push_back(declaration);
			else if (isMemoryReference(target->annotation().type))
			{
				// A member or an element that holds a reference: the object it is in keeps the value.
				store = true;
				origins(*target, stored, storedCalls);
			}
		// Copied out: into storage, into a value.
		if (declared.empty() && !store) return;
		if (handed && !store)
		{
			// A callee's results, each to the variable at its position when the positions line up.
			bool const positional = declared.size() > 1 && typeAs<TupleType>(handed->annotation().type)
				&& typeAs<TupleType>(handed->annotation().type)->components().size() == declared.size();
			for (size_t k = 0; k < declared.size(); ++k)
				handOver(*declared[k], results(*handed, positional ? std::optional<size_t>{k} : std::nullopt));
			return;
		}
		// A second name for what the value refers to: both sides, and what the target sits in.
		name(names, calls);
		name(stored, storedCalls);
		for (auto const* declaration: declared) m_flow.named.insert(declaration->id());
	}
};

} // namespace

bool memoryObjectMayExceedOneValue(TypeMapper& types, Type const* type)
{
	auto const fixed = computeEncodedElementSize(types.map(type)).fixedBytes();
	return !fixed || *fixed > avm::maxAvmBytesSize;
}

namespace
{

bool mayExceedOneValue(TypeMapper& types, Expression const& expression, HeldByReference const& held)
{
	auto const& value = SolcFacts::unparenthesized(expression);
	if (auto const* conditional = SolcFacts::expressionAs<Conditional>(&value))
		return mayExceedOneValue(types, conditional->trueExpression(), held)
			|| mayExceedOneValue(types, conditional->falseExpression(), held);
	// A constant is its initializer wherever it is read.
	if (auto const* initializer = SolcFacts::constantInitializer(value))
		return mayExceedOneValue(types, *initializer, held);
	// A conversion between reference types (`string(new bytes(n))`) is the object it converts.
	if (auto const* call = SolcFacts::expressionAs<FunctionCall>(&value);
		call && call->annotation().kind.set() && *call->annotation().kind == FunctionCallKind::TypeConversion
		&& call->arguments().size() == 1 && value.annotation().type && !value.annotation().type->isValueType())
		return mayExceedOneValue(types, *call->arguments()[0], held);
	return runtimeAllocation(value, types, held);
}

HeldByReference planned(TypeMapper& types)
{
	return [&types](VariableDeclaration const& result) { return types.program().memoryRepresentation.usesPointer(result); };
}

} // namespace

bool libraryResultIsOffset(TypeMapper& types, FunctionCall const& call, size_t index)
{
	return libraryResultIsOffset(types, call, index, planned(types));
}

bool mayExceedOneValue(TypeMapper& types, Expression const& expression)
{
	return mayExceedOneValue(types, expression, planned(types));
}

OneValue OneValue::builtFrom(TypeMapper& types, Expression const& source)
{
	if (mayExceedOneValue(types, source))
	{
		auto const& location = source.location();
		throw std::logic_error("a memory object that may not fit one AVM value is built as a value to be copied "
			"into memory; it has to be created there (MemoryOperand::buildMemoryReference): "
			+ (location.sourceName ? *location.sourceName : std::string("?")) + " at offset "
			+ std::to_string(location.start));
	}
	return OneValue();
}

OneValue OneValue::storageCopy(TypeMapper& types, Type const* type)
{
	if (storageCopyStreams(types, type))
		throw std::logic_error("a storage aggregate whose copy may not fit one AVM value is read as a value to "
			"be copied into memory; MemoryReference::copyFromStorage copies it there: " + type->toString(true));
	return OneValue();
}

bool MemoryBindingFacts::tracks(VariableDeclaration const& declaration)
{
	return isMemoryAggregate(&declaration);
}

std::vector<VariableDeclaration const*> MemoryBindingFacts::roots(Expression const& value)
{
	std::vector<VariableDeclaration const*> result;
	referenceSources(value, [&](Expression const& source) {
		if (auto const* root = memoryRoot(source)) result.push_back(root);
	});
	return result;
}

void MemoryBindingFacts::bind(int64_t destination, Expression const& value, std::optional<size_t> component)
{
	// Allocation seeds only: what shares an object is decided from its uses (ReferenceUses).
	if (storageAggregate(value))
	{
		allocations.emplace_back(destination, &value);
		return;
	}
	// One of a call's results (`(a, b) = f()`).
	if (auto const* call = SolcFacts::expressionAs<FunctionCall>(&value);
		call && component && typeAs<TupleType>(value.annotation().type))
	{
		callResults.emplace_back(destination, call, *component);
		return;
	}
	// A string literal becomes an object of its own (`string memory s = "..."`).
	if (typeAs<StringLiteralType>(value.annotation().type))
	{
		allocations.emplace_back(destination, &value);
		return;
	}
	if (!isMemoryReference(value.annotation().type)) return;
	referenceSources(value, [&](Expression const& source) { allocations.emplace_back(destination, &source); });
}

MemoryRepresentationPlan::Residence MemoryRepresentationPlan::residence(int64_t declaration) const
{
	auto found = m_declarations.find(declaration);
	return found == m_declarations.end() ? Residence::Unknown : found->second;
}

bool MemoryRepresentationPlan::usesPointer(VariableDeclaration const& declaration) const
{
	return isMemoryAggregate(&declaration) && residence(declaration.id()) != Residence::Value;
}

MemoryRepresentationPlan analyzeMemoryRepresentation(ProgramPlan const& program, TypeMapper& types)
{
	auto const& analysis = program.source();
	auto const* const host = &program.contract();
	RepresentationState state;
	state.bindings = analysis.memoryBindings;
	// Modifier bodies are scanned through their invocations (argument bindings).
	program.forEachBody([&](ASTNode const& _body, bool) {
		RepresentationScanner scanner(program, host, state);
		if (auto const* function = dynamic_cast<FunctionDefinition const*>(&_body)) scanner.scan(*function);
		else if (!dynamic_cast<ModifierDefinition const*>(&_body)) _body.accept(scanner);
	});
	RepresentationScanner(program, host, state).scanBaseConstructorArguments(*host);
	ReferenceFlow flow;
	{
		ReferenceUses uses(program, host, flow);
		program.forEachBody([&](ASTNode const& _body, bool) {
			if (auto const* function = dynamic_cast<FunctionDefinition const*>(&_body)) uses.scan(*function);
			else if (auto const* modifier = dynamic_cast<ModifierDefinition const*>(&_body)) uses.scan(*modifier);
			else uses.walk(_body, {});
		});
		uses.baseConstructors(*host);
	}
	auto& pointer = state.pointers;
	// A variable is a value only when every place that names it is a use the walk above followed to its consumer.
	// An identifier it did not reach says nothing about what the object is used for there.
	{
		struct Census: ASTConstVisitor
		{
			std::set<int64_t> const& followed;
			std::set<int64_t> missed;
			explicit Census(std::set<int64_t> const& ids): followed(ids) {}
			bool visit(Identifier const& identifier) override
			{
				if (auto const* declaration = memoryRoot(identifier); declaration && !followed.contains(identifier.id()))
					missed.insert(declaration->id());
				return true;
			}
		} census(flow.followed);
		program.forEachBody([&](ASTNode const& _body, bool) { _body.accept(census); });
		pointer.insert(census.missed, Rule::UseNotFollowed);
	}
	pointer.insert(state.mutated, Rule::WrittenThrough);
	for (auto id: flow.borrowed)
		if (state.bindings.rebound.contains(id)) pointer.insert(id, Rule::ReadLate);
	// A function no internal call reaches returns by ABI copy: a dynamic
	// storage array returned there stays on the direct whole-value read (a
	// static one over 4 KB can never be one value).
	std::set<int64_t> externalResults;
	if (!state.unknownInternalTarget)
		for (auto const& [id, function]: program.functionDeclarations)
			if (!state.internallyCalled.contains(id))
				for (auto const& result: function->returnParameters()) externalResults.insert(result->id());
	// A library function's result held by reference is the offset of a copy, which its caller holds by reference
	// (libraryResultIsOffset). The function's own decisions come first: the seeds are taken again until none is added.
	// A declaration the plan does not cover is held by reference (MemoryRepresentationPlan::usesPointer).
	HeldByReference const held = [&](VariableDeclaration const& result) {
		return pointer.contains(result.id()) || !state.declarations.contains(result.id());
	};
	auto seed = [&] {
		bool added = false;
		for (auto const& [id, source]: state.bindings.allocations)
			if (!pointer.contains(id) && mayExceedOneValue(types, *source, held)
				&& !(externalResults.contains(id) && dynamicStorageAggregate(*source)))
				added |= pointer.insert(id, Rule::MayExceedOneValue);
		for (auto const& [id, call, index]: state.bindings.callResults)
			if (!pointer.contains(id) && SolcFacts::runsLibraryInPlace(*call, types.profile().linkedLibraryCalls)
				&& libraryResultIsOffset(types, *call, index, held))
				added |= pointer.insert(id, Rule::LibraryOffset);
		return added;
	};
	seed();
	pointer.insert(state.bindings.grown, Rule::Grown);
	// Capacity is part of the plan, not a second representation decision made
	// independently by parameter, local and return emitters.
	for (auto const& [id, declaration]: state.declarations)
		if (!types.program().memoryPromotion) pointer.insert(id, Rule::PromotionOff);
		else if (memoryUsesArena(types.map(declaration->type()))) pointer.insert(id, Rule::TypeExceedsOneValue);
	if (state.unknownInternalTarget)
		for (auto const& [id, function]: program.functionDeclarations)
			if (function->isOrdinary())
			{
				for (auto const& parameter: function->parameters())
					if (isMemoryAggregate(parameter.get())) pointer.insert(parameter->id(), Rule::UnknownCallee);
				for (auto const& result: function->returnParameters())
					if (isMemoryAggregate(result.get())) pointer.insert(result->id(), Rule::UnknownCallee);
			}
	// solc binds a memory result to the returned reference and reads it when the function exits, where the ABI
	// encoder copies it. An unnamed result of a function only reached externally is therefore the copy itself,
	// taken at the return statement and not a sharing edge, whenever nothing writes the returned object between
	// the return and the exit. Only a modifier that runs code after its placeholder, at any nesting level, runs
	// there. Under one, the result is one more name of the returned object, as a named result is, and is read at
	// the exit, unless nothing in the program can write that object (`lateReturns` below). Named results remain
	// locals: another binding can alias them before return.
	auto runsAfterBody = [&](FunctionDefinition const& function) {
		for (auto const& invocation: function.modifiers())
			if (auto const* modifier = SolcFacts::resolveModifier(*invocation, host);
				modifier && !SolcFacts::endsAtPlaceholder(*modifier)) return true;
		return false;
	};
	// A modifier that can run the body more than once runs it over parameters and results the runs share:
	// legacy over the function's own slots, IR over what the modifier's inputs refer to. What one run writes
	// through one of them is what the next run finds, and where one run points it is the next run's under
	// legacy only. A reference carries both; a value handed from link to link carries neither. Every memory
	// parameter and result of such a function is a reference: nothing is decided by what the runs do.
	std::set<int64_t> copiedReturns, lateReturns;
	for (auto const& [id, function]: program.functionDeclarations)
	{
		if (SolcFacts::repeatsBody(*function, host))
			for (auto const* declarations: {&function->parameters(), &function->returnParameters()})
				for (auto const& declaration: *declarations)
					if (isMemoryAggregate(declaration.get())) pointer.insert(declaration->id(), Rule::RepeatedBody);
		if (!state.internallyCalled.contains(id) && !state.unknownInternalTarget)
		{
			bool const late = runsAfterBody(*function);
			for (auto const& result: function->returnParameters())
				if (!result->name().empty()) continue;
				else if (!late) copiedReturns.insert(result->id());
				else if (isMemoryAggregate(result.get()) && !SolcFacts::repeatsBody(*function, host))
					lateReturns.insert(result->id());
		}
		for (auto const& parameter: function->parameters())
			if (state.mutated.contains(parameter->id()) && state.bindings.rebound.contains(parameter->id()))
				pointer.insert(parameter->id(), Rule::WrittenAndRepointed);
		// A modifier's argument that assigns a memory parameter (`m(x = y)`) re-points it in the layer that
		// evaluates the argument. A value would be copied back to the layers above and to the function's caller.
		for (auto const* parameter: SolcFacts::assignedInModifierArguments(*function))
			if (isMemoryAggregate(parameter)) pointer.insert(parameter->id(), Rule::ModifierArgument);
	}
	auto share = [&] {
		std::map<int64_t, std::set<int64_t>> edges;
		auto connect = [&](int64_t source, int64_t destination) {
			if (source == destination || !state.declarations.contains(source) || !state.declarations.contains(destination)
				|| copiedReturns.contains(source) || copiedReturns.contains(destination)) return;
			edges[source].insert(destination);
			edges[destination].insert(source);
		};
		for (auto const& [destination, source]: flow.handovers) connect(source, destination);
		// A result that is the copy taken at its `return` shares nothing with what was returned.
		for (auto const& returned: flow.returns)
			for (auto origin: returned.origins) connect(origin, returned.result->id());
		return edges;
	};
	auto sharing = share();
	// A result under code that runs after the body. What can write the object it refers to: a write through a
	// declaration it is handed over from or to, or a second lasting name, which the handovers do not show. With
	// neither the contents at the return statement are the contents at the exit, and the result is the copy, as
	// without the modifier. Results that share an object are decided alike: they see the same declarations.
	// Assembly needs no case here: a function in the call context of a block that names a memory object or
	// observes the layout holds its whole frame in the arena, this result included (the scan above).
	for (auto result: lateReturns)
	{
		std::set<int64_t> names{result};
		closeOverEdges(names, sharing);
		if (std::none_of(names.begin(), names.end(), [&](int64_t id) {
				return state.mutated.contains(id) || flow.named.contains(id);
			}))
			copiedReturns.insert(result);
	}
	if (!lateReturns.empty()) sharing = share();
	// A second lasting name puts the object in the arena. A returned parameter is not one: it and the result are
	// a handover (an edge of `sharing`), so a write through either, or through anything they are handed over
	// from or to, holds them in the arena below; without a write a copy cannot be told from the object.
	pointer.insert(flow.named, Rule::SecondName);
	// Record which writes also require the other side of a handover to use the arena.
	for (auto id: state.mutated)
		if (sharing.contains(id)) pointer.insert(id, Rule::WrittenAndShared);
	pointer.closeOver(sharing);
	// A callee reached through an ABI copy inside the program owns a copy of each memory argument. The copy is
	// made memory to memory and the parameter is held by reference, unless every source of the argument is
	// known to be one AVM value: a variable held as a value, a literal, a fresh object with a bound, calldata,
	// storage whose copy does not stream. A call's result, or anything else, has no size known here.
	auto oneValue = [&](Expression const& argument) {
		if (mayExceedOneValue(types, argument, held)) return false;
		for (auto const* source: SolcFacts::referenceSources(argument))
		{
			auto const* type = source->annotation().type;
			if (!type || type->isValueType() || type->dataStoredIn(DataLocation::CallData)) continue;
			if (type->dataStoredIn(DataLocation::Storage))
			{
				if (storageCopyStreams(types, type)) return false;
				continue;
			}
			if (SolcFacts::expressionAs<Literal>(source)) continue;
			if (auto const* declaration = SolcFacts::referencedVariable(source))
			{
				if (pointer.contains(declaration->id()) || !state.declarations.contains(declaration->id())) return false;
				continue;
			}
			auto const* call = SolcFacts::expressionAs<FunctionCall>(source);
			auto const* tuple = SolcFacts::expressionAs<TupleExpression>(source);
			auto const* function = call ? typeAs<FunctionType>(call->expression().annotation().type) : nullptr;
			bool const fresh = (tuple && tuple->isInlineArray()) || structConstructor(call)
				|| (call && SolcFacts::isMemoryEncoding(*call))
				|| (function && function->kind() == FunctionType::Kind::ObjectCreation);
			if (!fresh) return false;
		}
		return true;
	};
	// A public library function run in place hands each result to its caller, which copies it from memory
	// (libraryResultIsOffset). A result that is the copy taken at its `return`, of an object held by reference that
	// may not fit one value, is that object: the caller's copy is the one solc's caller decodes.
	std::set<int64_t> libraryResults;
	for (auto const& [id, function]: program.functionDeclarations)
		if (auto const* library = function->annotation().contract; library && library->isLibrary()
			&& (function->visibility() == Visibility::Public || function->visibility() == Visibility::External)
			&& !SolcFacts::runsInLinkedLibrary(*function, types.profile().linkedLibraryCalls))
			for (auto const& result: function->returnParameters())
				if (copiedReturns.contains(result->id()) && isMemoryAggregate(result.get())
					&& memoryObjectMayExceedOneValue(types, result->type()))
					libraryResults.insert(result->id());
	auto heldId = [&](int64_t id) { return pointer.contains(id); };
	for (bool changed = true; changed;)
	{
		changed = seed();
		for (auto const& [parameter, argument]: state.copiedArguments)
			if (state.declarations.contains(parameter) && !pointer.contains(parameter) && !oneValue(*argument))
				changed |= pointer.insert(parameter, Rule::CopiedArgument);
		for (auto const& returned: flow.returns)
			if (auto const id = returned.result->id(); libraryResults.contains(id) && !pointer.contains(id)
				&& std::any_of(returned.origins.begin(), returned.origins.end(), heldId))
				changed |= pointer.insert(id, Rule::LibraryResult);
		if (changed) pointer.closeOver(sharing);
	}
	MemoryRepresentationPlan plan;
	for (auto const& [id, declaration]: state.declarations)
	{
		plan.m_declarations.emplace(id, pointer.contains(id)
			? MemoryRepresentationPlan::Residence::Scratch : MemoryRepresentationPlan::Residence::Value);
		if (pointer.contains(id)) plan.m_held.push_back({declaration, pointer.words(id)});
	}
	// What the lowering relies on, checked on the finished plan: an object keeps its carrier across a handover, and
	// every candidate of an indirect call takes and returns the same carriers. Both hold when the set of pointers
	// is closed over the edges: the checks find a rule that leaves it open, not a use or an edge the scans above
	// do not collect. Those are found only against solc (the tests of the memory rules).
	for (auto const& [source, destinations]: sharing)
		for (auto destination: destinations)
			solAssert(plan.residence(source) == plan.residence(destination), "inconsistent memory alias representation");
	plan.m_unfollowed = flow.unfollowed;
	auto agrees = [&](auto const& first, auto const& other) {
		return first.size() == other.size() && std::equal(first.begin(), first.end(), other.begin(),
			[&](auto const& a, auto const& b) { return plan.usesPointer(*a) == plan.usesPointer(*b); });
	};
	for (auto const& [key, facts]: program.callSiteFacts)
		for (auto const* target: facts.targets)
			solAssert(agrees(facts.targets.front()->parameters(), target->parameters())
				&& agrees(facts.targets.front()->returnParameters(), target->returnParameters()),
				"inconsistent memory dispatch signature");
	return plan;
}

} // namespace puyasol::builder
