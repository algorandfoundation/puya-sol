/// @file ContractBuilder_ModifierChain.cpp
/// Builds modifier call chains for contract methods and constructors. Each
/// Solidity placeholder becomes a fresh call to the next link in the chain,
/// preserving multiple-placeholder semantics without copying AWST nodes.

#include "builder/program/ContractBuilder.h"
#include "builder/solc/NodeOrder.h"
#include "builder/ast/MemoryOperand.h"
#include "builder/solc/SourceAnalysis.h"
#include "builder/solc/SolcFacts.h"
#include "builder/abi/CallBoundary.h"
#include "builder/types/EncodedSize.h"
#include "builder/types/ConversionPlan.h"
#include "builder/types/Arc4Defaults.h"
#include "builder/memory/EvmMemoryCodec.h"
#include "builder/memory/CalldataReference.h"
#include "builder/calls/CallOperands.h"
#include "builder/storage/slot/EvmSlotLowering.h"
#include "builder/yul/AssemblyBoundary.h"
#include "awst/StatementWalk.h"
#include "awst/Visit.h"
#include "awst/NameGen.h"
#include "Logger.h"
#include "builder/types/TypeCoercion.h"
#include "builder/types/SolIntType.h"
#include "builder/solc/SolcTypes.h"
#include "awst/Termination.h"

#include <libsolidity/ast/AST.h>
#include <libyul/AST.h>
#include <libyul/optimiser/ASTWalker.h>
#include <libsolidity/ast/ASTVisitor.h>
#include <libsolutil/Common.h>

#include <algorithm>
#include <functional>
#include <iterator>
#include <set>

namespace puyasol::builder
{

namespace
{

using solidity::frontend::Expression;
using solidity::frontend::FunctionDefinition;
using solidity::frontend::Identifier;
using solidity::frontend::MemberAccess;
using solidity::frontend::VariableDeclaration;

bool isMemoryReference(VariableDeclaration const& _declaration)
{
	return _declaration.referenceLocation() == VariableDeclaration::Location::Memory
		&& _declaration.type() && !_declaration.type()->isValueType();
}

/// A parameter threaded out of each link like a return (legacy: the body runs
/// at each `_` over the function's own slots): its argument and how the body
/// re-encodes the native value into it.
struct ThreadedParameter
{
	std::string name;
	awst::WType const* type;
	std::function<std::shared_ptr<awst::Expression>(awst::SourceLocation const&)> encode;
};

/// Thread return parameters as leading inputs through the modifier chain.
/// Legacy captures each `_` result back into those inputs; solc via-IR uses
/// separate outputs, so repeated placeholders reuse the modifier's inputs.
/// Values stay native until the outer wrapper return is encoded.
class ReturnThreading
{
public:
	/// `_frameArgs`: the parameters as every layer of the chain takes them (decoded values).
	/// `_copied`: the frame arguments a layer passes on as a copy, not as its variable.
	ReturnThreading(
		solidity::frontend::FunctionDefinition const& _func,
		awst::ContractMethod const& _method,
		std::vector<awst::SubroutineArgument> _frameArgs,
		std::set<std::string> _copied,
		int _chainId,
		TypeMapper& _typeMapper,
		std::vector<ThreadedParameter> _params);

	/// Whether chain links return anything (returns or threaded parameters).
	bool threads() const { return m_hasRet || !m_params.empty(); }
	/// The links' return type: the method's, then the threaded parameters.
	awst::WType const* chainType() const { return m_chainType; }

	/// Mirror IRGenerator::generateModifier: initialize separate outputs from
	/// the inputs BEFORE evaluating modifier arguments.
	ReturnThreading forModifier(awst::Block& _body, bool _viaIR) const
	{
		auto result = *this;
		if (_viaIR)
			for (auto& r: result.m_retInfos)
			{
				auto input = awst::makeVarExpression(r.name, r.type, _body.sourceLocation);
				r.name = awst::NameGen::local("__mod_return_", "ModifierChainBuilder.returnOutput");
				_body.body.push_back(awst::makeAssignmentStatement(
					awst::makeVarExpression(r.name, r.type, _body.sourceLocation),
					std::move(input), _body.sourceLocation));
			}
		return result;
	}

	/// A threaded result is one variable at one type in every link; a use at another type is a builder bug.
	void checkResultUse(awst::VarExpression const& _use) const
	{
		for (auto const& arg: m_retArgs)
			if (arg.name == _use.name && !awst::structurallyEquivalent(arg.wtype, _use.wtype))
				Logger::instance().internalError("result `" + arg.name + "` is threaded through its modifier chain as "
					+ arg.wtype->name() + " and used as " + _use.wtype->name(), _use.sourceLocation);
	}

	/// The arguments of every layer: the return params, then the frame arguments.
	std::vector<awst::SubroutineArgument> layerArgs() const
	{
		std::vector<awst::SubroutineArgument> out = m_retArgs;
		out.insert(out.end(), m_frameArgs.begin(), m_frameArgs.end());
		return out;
	}

	/// Push the current return-param vars, then the function params, as call args.
	void pushThreadedArgs(
		std::shared_ptr<awst::SubroutineCallExpression> const& _call,
		awst::SourceLocation const& _loc) const
	{
		for (auto const& arg: m_retArgs)
			awst::pushCallArg(_call->args, arg.name,
				awst::makeVarExpression(arg.name, arg.wtype, _loc));
		for (auto const& arg: m_frameArgs)
		{
			std::shared_ptr<awst::Expression> value = awst::makeVarExpression(arg.name, arg.wtype, _loc);
			if (m_copied.contains(arg.name)) value = awst::makeCopy(std::move(value), _loc);
			awst::pushCallArg(_call->args, arg.name, std::move(value));
		}
	}

	/// Capture a chain call's return into the return-param var(s): `r = call` (one) or
	/// `(r1,…,rN) = call` (many). Appends the assignment to `_dst`.
	/// `_entry`: the function's own frame takes the results only. Its parameters are its caller's: what the
	/// layers hand back for them goes nowhere.
	void captureReturn(
		std::shared_ptr<awst::Block> const& _dst,
		std::shared_ptr<awst::Expression> _call,
		awst::SourceLocation const& _loc, bool _entry = false) const
	{
		if (!threads()) { _dst->body.push_back(awst::makeExpressionStatement(std::move(_call), _loc)); return; }
		_dst->body.push_back(awst::makeAssignmentStatement(
			chainValues(_loc, false, false, _entry), decodeCallResult(std::move(_call), m_localChainType, _loc), _loc));
	}

	/// Return the threaded return-param(s): `return r` / `return (r1,…,rN)` / bare `return`.
	/// `_fromBody`: the body re-encodes its native parameters.
	std::shared_ptr<awst::Statement> makeThreadedReturn(awst::SourceLocation const& _loc, bool _fromBody = false) const
	{
		return awst::makeReturnStatement(chainValues(_loc, true, _fromBody), _loc);
	}

	/// The body's returns also carry the threaded parameters: `return v` sets
	/// the return variables first.
	void threadBodyReturns(std::vector<std::shared_ptr<awst::Statement>>& _stmts) const
	{
		if (m_params.empty()) return;
		for (size_t i = 0; i < _stmts.size(); ++i)
		{
			if (auto* ret = dynamic_cast<awst::ReturnStatement*>(_stmts[i].get()))
			{
				auto const loc = ret->sourceLocation;
				if (ret->value && m_hasRet)
				{
					auto value = std::move(ret->value);
					_stmts[i] = awst::makeAssignmentStatement(
						returnValues(loc, false), decodeCallResult(std::move(value), m_localReturnType, loc), loc);
					_stmts.insert(_stmts.begin() + static_cast<std::ptrdiff_t>(++i), makeThreadedReturn(loc, true));
				}
				else
					_stmts[i] = makeThreadedReturn(loc, true);
			}
			else
				awst::forEachChildBlock(*_stmts[i], [&](awst::Block& b, bool) { threadBodyReturns(b.body); });
		}
	}

	/// A bare `return;` in a modifier body exits it with the current return-params.
	void threadBareReturns(std::vector<std::shared_ptr<awst::Statement>>& _stmts) const
	{
		for (auto& stmt: _stmts)
		{
			if (auto* ret = dynamic_cast<awst::ReturnStatement*>(stmt.get()))
			{
				if (!ret->value)
					stmt = makeThreadedReturn(ret->sourceLocation);
			}
			else
				awst::forEachChildBlock(*stmt, [&](awst::Block& b, bool) {
					threadBareReturns(b.body);
				});
		}
	}

	/// The wrapper body: zero-init the return-param vars, call the outermost
	/// modifier (threading the return params in), capture them back, and
	/// return them.
	std::shared_ptr<awst::Block> makeEntryBody(std::string const& _outerSubName) const
	{
		auto const& loc = m_method.sourceLocation;
		auto entryBody = awst::makeBlock(loc);

		for (auto const& r: m_retInfos) // zero-init named return vars before the call
		{
			auto target = awst::makeVarExpression(r.name, r.type, loc);
			auto zeroVal = r.memoryType ? defaultEvmMemoryValue(m_types, r.memoryType, loc, entryBody->body)
				: TypeCoercion::makeDefaultValue(r.type, loc);
			entryBody->body.push_back(awst::makeAssignmentStatement(
				std::move(target), std::move(zeroVal), loc));
		}

		auto call = awst::makeSubroutineCall(
			awst::InstanceMethodTarget{_outerSubName}, m_chainType, loc);
		pushThreadedArgs(call, loc);
		captureReturn(entryBody, std::move(call), loc, /*entry=*/true);
		if (m_hasRet)
			entryBody->body.push_back(awst::makeReturnStatement(returnValues(loc, true), loc));
		return entryBody;
	}

private:
	struct RetInfo
	{
		std::string name;
		awst::WType const* type;
		ReturnWireElem returnPlan;
		solidity::frontend::Type const* memoryType = nullptr;
	};

	/// Locals use Solidity's numeric carriers; outgoing results retain the
	/// method's normalized signature (notably signed int16 -> biguint).
	std::shared_ptr<awst::Expression> returnValues(
		awst::SourceLocation const& _loc, bool _normalize) const
	{
		if (!m_hasRet) return nullptr;
		auto value = [&](RetInfo const& r) -> std::shared_ptr<awst::Expression> {
			auto local = awst::makeVarExpression(r.name, r.type, _loc);
			return _normalize ? encodeReturnElement(
				std::move(local), r.returnPlan, _loc, false, false) : local;
		};
		if (m_retInfos.size() == 1) return value(m_retInfos[0]);
		auto tuple = awst::makeTupleExpression(
			_normalize ? m_method.returnType : m_localReturnType, _loc);
		for (auto const& r: m_retInfos)
			tuple->items.push_back(value(r));
		return tuple;
	}

	/// The returns, then each threaded parameter's argument (or, `_fromBody`,
	/// its re-encoded native value).
	std::shared_ptr<awst::Expression> chainValues(
		awst::SourceLocation const& _loc, bool _normalize, bool _fromBody, bool _entry = false) const
	{
		if (m_params.empty()) return returnValues(_loc, _normalize);
		auto tuple = awst::makeTupleExpression(_normalize ? m_chainType : m_localChainType, _loc);
		if (auto returns = returnValues(_loc, _normalize))
		{
			if (m_retInfos.size() == 1) tuple->items.push_back(std::move(returns));
			else for (auto& item: std::static_pointer_cast<awst::TupleExpression>(returns)->items)
				tuple->items.push_back(std::move(item));
		}
		for (auto const& p: m_params)
			tuple->items.push_back(_fromBody ? p.encode(_loc)
				: awst::makeVarExpression(_entry ? awst::generatedName("__handed_") + p.name : p.name, p.type, _loc));
		return tuple;
	}

	awst::ContractMethod const& m_method;
	std::vector<awst::SubroutineArgument> m_frameArgs;
	std::set<std::string> m_copied;
	TypeMapper& m_types;
	std::vector<RetInfo> m_retInfos;
	awst::WType const* m_localReturnType;
	std::vector<ThreadedParameter> m_params;
	awst::WType const* m_chainType;
	awst::WType const* m_localChainType;
	bool m_hasRet = false;
	/// Leading return-param args, prepended to every chain sub's signature.
	std::vector<awst::SubroutineArgument> m_retArgs;
};

ReturnThreading::ReturnThreading(
	solidity::frontend::FunctionDefinition const& _func,
	awst::ContractMethod const& _method,
	std::vector<awst::SubroutineArgument> _frameArgs,
	std::set<std::string> _copied,
	int _chainId,
	TypeMapper& _typeMapper,
	std::vector<ThreadedParameter> _params)
	: m_method(_method), m_frameArgs(std::move(_frameArgs)), m_copied(std::move(_copied)), m_types(_typeMapper),
	  m_params(std::move(_params))
{
	// Preserve the actual emitted return signature, including reference handles.
	// Numeric source locals can use a narrower carrier; adapt
	// calls through the shared result decoder and solc-derived return plan.
	// A single return whose own representation is a tuple (a storage handle: slot,
	// offset) keeps that tuple as its type; it is not one item per return parameter.
	auto const* retTuple = (_method.returnType && !isCalldataReferenceType(_method.returnType)
		&& _method.returnType->kind() == awst::WTypeKind::WTuple
		&& (_func.returnParameters().size() != 1
			|| static_cast<awst::WTuple const*>(_method.returnType)->types().size() == 1))
		? static_cast<awst::WTuple const*>(_method.returnType) : nullptr;
	for (size_t ri = 0; ri < _func.returnParameters().size(); ++ri)
	{
		auto const& rp = _func.returnParameters()[ri];
		std::string nm = rp->name().empty() ? threadedResultName(_chainId, ri) : rp->name();
		awst::WType const* rt =
			(retTuple && ri < retTuple->types().size()) ? retTuple->types()[ri]
			: (!retTuple ? _method.returnType : _typeMapper.map(rp->type()));
		auto const* local = SolIntType::fromSolOrEnum(rp->type()) ? _typeMapper.map(rp->type()) : rt;
		bool const pointer = isMemoryReference(*rp) && rt == awst::WType::uint64Type();
		if (pointer) nm = awst::generatedName("__blobagg_off_") + std::to_string(rp->id());
		m_retInfos.push_back({nm, local, planReturnElement(_typeMapper, rp->type(), rt), pointer ? rp->type() : nullptr});
	}
	m_hasRet = (_method.returnType != awst::WType::voidType());
	m_localReturnType = _method.returnType;
	if (m_retInfos.size() == 1)
		m_localReturnType = m_retInfos[0].type;
	else if (retTuple)
	{
		std::vector<awst::WType const*> localTypes;
		for (auto const& r: m_retInfos) localTypes.push_back(r.type);
		if (localTypes != retTuple->types())
			m_localReturnType = _typeMapper.createType<awst::WTuple>(std::move(localTypes));
	}
	for (auto const& r: m_retInfos)
		m_retArgs.emplace_back(r.name, r.type, _method.sourceLocation);
	m_chainType = _method.returnType;
	m_localChainType = m_localReturnType;
	if (m_params.empty()) return;
	auto chain = [&](awst::WType const* returns) {
		std::vector<awst::WType const*> types;
		if (m_hasRet)
		{
			if (m_retInfos.size() == 1) types.push_back(returns);
			else for (auto const* type: static_cast<awst::WTuple const*>(returns)->types()) types.push_back(type);
		}
		for (auto const& p: m_params) types.push_back(p.type);
		return _typeMapper.createType<awst::WTuple>(std::move(types));
	};
	m_chainType = chain(_method.returnType);
	m_localChainType = chain(m_localReturnType);
}

/// Parameters the body assigns: a value written, or a memory, calldata or
/// storage reference re-pointed (`a = new uint256[](3)`, `s = other`); an
/// element or member write marks the index or member expression, not the
/// parameter. Inline assembly referencing a parameter counts.
class ParameterWriteScan: public solidity::frontend::ASTConstVisitor
{
public:
	ParameterWriteScan(FunctionDefinition const& _func, bool _includeAssembly): m_includeAssembly(_includeAssembly)
	{
		for (auto const& parameter: _func.parameters()) m_parameters.insert(parameter.get());
	}
	NodeSet<VariableDeclaration> written;
	bool visit(Identifier const& _identifier) override
	{
		if (_identifier.annotation().willBeWrittenTo) note(_identifier.annotation().referencedDeclaration);
		return false;
	}
	bool visit(solidity::frontend::InlineAssembly const& _assembly) override
	{
		if (!m_includeAssembly)
			return false;
		// An assignment (`a := b`, `s.slot := x`) re-points the parameter; a
		// read (`calldataload(a)`, `mload(a)`) does not.
		struct AssignedWalker: solidity::yul::ASTWalker
		{
			decltype(_assembly.annotation().externalReferences) const& refs;
			std::vector<solidity::frontend::Declaration const*> written;
			explicit AssignedWalker(decltype(refs) _refs): refs(_refs) {}
			using ASTWalker::operator();
			void operator()(solidity::yul::Assignment const& _assignment) override
			{
				for (auto const& variable: _assignment.variableNames)
					if (auto it = refs.find(&variable); it != refs.end())
						written.push_back(it->second.declaration);
				ASTWalker::operator()(_assignment);
			}
		} walker{_assembly.annotation().externalReferences};
		walker(_assembly.operations().root());
		for (auto const* declaration: walker.written)
			note(declaration);
		return false;
	}
private:
	void note(solidity::frontend::Declaration const* _declaration)
	{
		auto const* variable = dynamic_cast<VariableDeclaration const*>(_declaration);
		if (variable && m_parameters.contains(variable)) written.insert(variable);
	}
	NodeSet<VariableDeclaration> m_parameters;
	bool m_includeAssembly;
};

} // namespace

NodeSet<VariableDeclaration> assignedParameters(FunctionDefinition const& _function, bool _includeAssembly)
{
	ParameterWriteScan writes(_function, _includeAssembly);
	if (_function.isImplemented())
		_function.body().accept(writes);
	return std::move(writes.written);
}

void ContractBuilder::bindModifierArguments(
	solidity::frontend::ModifierInvocation const& _invocation,
	solidity::frontend::ModifierDefinition const& _modifier,
	awst::Block& _modBody)
{
	auto const* args = _invocation.arguments();
	auto const& params = _modifier.parameters();
	if (!args || args->empty())
		return;

	// solc's type checker matches the argument count to the parameters.
	solAssert(args->size() == params.size(), "modifier argument count");
	auto modLoc = makeLoc(_invocation.location());
	for (size_t pi = 0; pi < args->size(); ++pi)
	{
		auto const& param = params[pi];
		std::string uniqueName = "__mod_" + param->name() + awst::NameGen::local("_", "ModifierChainBuilder.modArgCounter");
		auto* paramType = m_typeMapper.mapCarrier(*param);

		// Storage-ref modifier params bind as runtime SLOT-HANDLE vars
		// (resolved through slotStorageRefs by declaration). The unique name keeps the function's same-named parameter or named
		// return, threaded through the chain, intact. Resolve the storage
		// place, not its materialized value.
		if (param->referenceLocation()
				== solidity::frontend::VariableDeclaration::Location::Storage)
		{
			EvmSlotLowering low(
				*m_exprBuilder, *m_exprBuilder->currentScope, modLoc);
			if (auto addr = low.resolve(*(*args)[pi]))
			{
				auto handle = awst::makeVarExpression(uniqueName, paramType, modLoc);
				m_functionCtx->scope.bindings.slotStorageRefs.set(param->id(), handle);
				m_exprBuilder->appendEffectsTo(_modBody.body);
				_modBody.body.push_back(awst::makeAssignmentStatement(handle, addr->slot, modLoc));
			}
			continue;
		}

		// solc passes memory references as pointer values. Give the modifier
		// parameter its own runtime pointer local: writes through it hit the
		// shared object, while any high-level, tuple, branch/loop, or Yul rebind
		// changes only this local. If the argument is already bridge/arena-backed,
		// preserve its exact pointer (including a runtime conditional selection);
		// otherwise spill the fresh value once.
		if (isMemoryReference(*param))
		{
			std::string const pointerName = uniqueName + "_ptr";
			auto reference = MemoryOperand::resolveArenaReference(
				*m_exprBuilder, *m_exprBuilder->currentScope,
				*(*args)[pi], modLoc);
			// A fresh value or a storage argument (`mod(p)`) gives the parameter its own object, built as any
			// memory reference is: a storage aggregate that may not fit one value streams into the arena.
			auto pointer = reference ? m_exprBuilder->pinIfWriteBacks(std::move(*reference), modLoc)
				: MemoryOperand::buildMemoryReference(*m_exprBuilder,
					*m_exprBuilder->currentScope, SolcFacts::unparenthesized(*(*args)[pi]), param->type(), modLoc);
			m_exprBuilder->appendEffectsTo(_modBody.body);
			_modBody.body.push_back(awst::makeAssignmentStatement(
				awst::makeVarExpression(pointerName, awst::WType::uint64Type(), modLoc),
				std::move(pointer), modLoc));
			m_functionCtx->scope.bindings.arenaAggregates.set(param->id(), pointerName);
			continue;
		}

		// solc passes a calldata argument as its coordinates: the parameter
		// aliases the argument's calldata (a parameter, a slice, a member, a
		// branch, msg.data...). In a calldata frame it becomes a frame local
		// under this link's name, so every consumer of a calldata reference
		// (an internal call's calldata parameter, `.offset` in Yul, a calldata
		// local initialised from it) sees the same coordinates. Without a frame
		// calldata travels as values, which the generic binding below handles.
		if (param->referenceLocation() == VariableDeclaration::Location::CallData
			&& m_functionCtx->hasCalldataFrame)
		{
			m_functionCtx->scope.bindings.paramRemaps.set(param->id(), ParamRemap{uniqueName, paramType});
			auto reference = CalldataReference::resolve(*m_exprBuilder, *(*args)[pi], modLoc);
			if (!reference)
				throw SizeError("cannot bind modifier calldata parameter `" + param->name()
					+ "` to its argument's calldata reference");
			reference->type = param->type();
			reference->bind(*m_exprBuilder, *param, modLoc);
			m_exprBuilder->appendEffectsTo(_modBody.body);
			continue;
		}

		// solc moves the argument into the parameter as it is: a word inline assembly wrote stays the word.
		if (m_typeMapper.program().wordBoundaries.contains(param->id()))
		{
			auto word = m_exprBuilder->assemblyWord(param->type(), *(*args)[pi], modLoc);
			m_exprBuilder->appendEffectsTo(_modBody.body);
			_modBody.body.push_back(awst::makeAssignmentStatement(
				awst::makeVarExpression(uniqueName, awst::WType::biguintType(), modLoc), std::move(word), modLoc));
			m_functionCtx->scope.bindings.paramRemaps.set(param->id(),
				ParamRemap{uniqueName, awst::WType::biguintType()});
			m_functionCtx->scope.bindings.assemblyWords.set(param->id(), ScopeState::heldWord());
			continue;
		}

		auto argExpr = m_exprBuilder->buildExpr(*(*args)[pi]);
		if (!argExpr) continue;

		argExpr = EvmSlotLowering::convertOperand(*m_exprBuilder, *m_exprBuilder->currentScope, std::move(argExpr),
			(*args)[pi]->annotation().type, param->type(), paramType, ConversionContext::Argument, modLoc);

		// A modifier ARGUMENT can be a side-effecting expression — a ternary
		// with a checked/negate branch (`mod(a > 0 ? a : -a)`), a checked op —
		// whose conditional lowering emits a branch-gating if/else assigning the
		// result to a temp, returning a bare temp-READ. build()/the cast leave
		// those PRE-statements in the context; drain them into the modifier body
		// BEFORE the binding, else `__mod_arg = …(temp)` runs before the if/else
		// assigns the temp.
		m_exprBuilder->appendEffectsTo(_modBody.body);

		auto target = awst::makeVarExpression(uniqueName, paramType, modLoc);

		_modBody.body.push_back(awst::makeAssignmentStatement(target, std::move(argExpr), modLoc));

		m_functionCtx->scope.bindings.paramRemaps.set(param->id(), ParamRemap{uniqueName, paramType});
	}
}

namespace
{

/// Checks followed by one final `_`, and nothing the shared frame could not
/// carry: no other placeholder, no return, no assembly, no try, and only
/// value-typed parameters (references would need per-call aliases).
class PureGuardScan: public solidity::frontend::ASTConstVisitor
{
public:
	bool blocked = false;
	bool readsMessageData = false;
	bool visit(solidity::frontend::Return const&) override { blocked = true; return false; }
	bool visit(solidity::frontend::InlineAssembly const&) override { blocked = true; return false; }
	bool visit(solidity::frontend::TryStatement const&) override { blocked = true; return false; }
	bool visit(MemberAccess const& access) override
	{
		auto const* identifier = SolcFacts::expressionAs<Identifier>(&access.expression());
		auto const* magic = identifier ? dynamic_cast<solidity::frontend::MagicVariableDeclaration const*>(
			identifier->annotation().referencedDeclaration) : nullptr;
		if (magic && magic->name() == "msg" && (access.memberName() == "data" || access.memberName() == "sig"))
			readsMessageData = true;
		return true;
	}
};

struct GuardShape
{
	bool pure = false;
	/// msg.data / msg.sig read the enclosing frame's calldata blob when the
	/// function has one; the shared frame never does.
	bool readsMessageData = false;
};

GuardShape guardShape(solidity::frontend::ModifierDefinition const& _modifier, ProgramPlan const& _program)
{
	GuardShape shape;
	if (!SolcFacts::endsAtPlaceholder(_modifier)) return shape;
	for (auto const& parameter: _modifier.parameters())
		if (!parameter->type()->isValueType() || typeAs<solidity::frontend::FunctionType>(parameter->type()))
			return shape;
	// The shared frame has no calldata frame and cannot end the program: a
	// body reaching a Yul calldata consumer or, in this program, a raw return stays in the chain.
	if (_program.callablesWithCalldata.contains(_modifier.id())
		|| _program.callablesReachingRawReturn.contains(_modifier.id()))
		return shape;
	PureGuardScan scan;
	_modifier.body().accept(scan);
	shape.pure = !scan.blocked;
	shape.readsMessageData = scan.readsMessageData;
	return shape;
}

} // namespace

unsigned ContractBuilder::guardUseCount(solidity::frontend::ModifierDefinition const& _modifier)
{
	// Invocations of each resolved modifier across the contract's functions:
	// a modifier used once gains nothing from a shared body.
	// (Counted once: a builder lowers one contract.)
	if (!m_guardUses)
	{
		m_guardUses.emplace();
		auto const& contract = m_exprBuilder->currentContract;
		for (auto const* base: contract.annotation().linearizedBaseContracts)
			for (auto const* function: base->definedFunctions())
			{
				if (function->isConstructor()) continue;
				for (auto const& invocation: function->modifiers())
					if (auto const* resolved = SolcFacts::resolveModifier(*invocation, &contract))
						++(*m_guardUses)[resolved->id()];
			}
	}
	auto const found = m_guardUses->find(_modifier.id());
	return found == m_guardUses->end() ? 0 : found->second;
}

std::string const& ContractBuilder::guardSubroutineFor(solidity::frontend::ModifierDefinition const& _modifier)
{
	auto [it, inserted] = m_guardNames.try_emplace(_modifier.id(),
		"__guard_" + _modifier.name() + "_" + std::to_string(_modifier.id()));
	if (inserted) m_pendingGuards.push_back(&_modifier);
	return it->second;
}

std::vector<std::shared_ptr<awst::Statement>> ContractBuilder::buildGuardCall(
	solidity::frontend::ModifierInvocation const& _invocation, solidity::frontend::ModifierDefinition const& _modifier)
{
	auto loc = makeLoc(_invocation.location());
	auto call = awst::makeSubroutineCall(
		awst::InstanceMethodTarget{guardSubroutineFor(_modifier)}, awst::WType::voidType(), loc);
	auto const* args = _invocation.arguments();
	auto const& params = _modifier.parameters();
	for (size_t i = 0; args && i < args->size() && i < params.size(); ++i)
	{
		auto* paramType = m_typeMapper.map(params[i]->type());
		bool const word = m_typeMapper.program().wordBoundaries.contains(params[i]->id());
		auto const lower = [&]() -> std::shared_ptr<awst::Expression> {
			// A word inline assembly wrote stays the word.
			if (word) return m_exprBuilder->assemblyWord(params[i]->type(), *(*args)[i], loc);
			auto argument = m_exprBuilder->buildExpr(*(*args)[i]);
			if (!argument) throw std::logic_error("modifier argument did not lower: " + _modifier.name());
			return EvmSlotLowering::convertOperand(*m_exprBuilder, *m_exprBuilder->currentScope, std::move(argument),
				(*args)[i]->annotation().type, params[i]->type(), paramType, ConversionContext::Argument, loc);
		};
		// Both solc pipelines bind modifier arguments left-to-right. Capture
		// each value before the next argument can mutate what it reads.
		auto value = CallOperands::evaluate(*m_exprBuilder, *(*args)[i], loc, lower);
		awst::pushCallArg(call->args, std::move(value));
	}
	std::vector<std::shared_ptr<awst::Statement>> out;
	m_exprBuilder->appendEffectsTo(out);
	out.push_back(awst::makeExpressionStatement(std::move(call), loc));
	return out;
}

void ContractBuilder::buildPendingGuardSubroutines()
{
	for (auto const* modifier: m_pendingGuards)
	{
		auto loc = makeLoc(modifier->location());
		awst::ContractMethod guard(m_contractId, m_guardNames.at(modifier->id()), awst::WType::voidType(), {}, loc);
		std::vector<std::pair<std::string, awst::WType const*>> params;
		for (size_t i = 0; i < modifier->parameters().size(); ++i)
		{
			auto const& parameter = modifier->parameters()[i];
			std::string name = awst::generatedName("__guard_arg") + std::to_string(i) + "_" + parameter->name();
			params.emplace_back(name, m_typeMapper.program().wordBoundaries.contains(parameter->id())
				? awst::WType::biguintType() : m_typeMapper.map(parameter->type()));
			guard.args.emplace_back(name, params.back().second, loc);
		}
		setFunctionContext(params, guard.returnType);
		// A shared guard is the modifier's own frame: its memory decisions are
		// the modifier's (call-graph closed with every invoking function).
		m_functionCtx->callableId = modifier->id();
		for (size_t i = 0; i < params.size(); ++i)
			m_functionCtx->scope.bindings.paramRemaps.set(modifier->parameters()[i]->id(),
				ParamRemap{params[i].first, params[i].second});
		// The final `_` yields an empty block; nothing follows it by construction.
		guard.body = buildBlock(*m_functionCtx, modifier->body(), [] { return std::shared_ptr<awst::Block>{}; });
		if (guard.body && !guard.body->body.empty())
			if (auto const* tail = dynamic_cast<awst::Block const*>(guard.body->body.back().get());
				tail && tail->body.empty())
				guard.body->body.pop_back();
		// Shared on purpose: puya's inliner would otherwise copy a small guard
		// back into every caller (it does so with __evm_npy).
		guard.inlineOpt = false;
		m_modifierSubroutines.push_back(std::move(guard));
	}
	// m_guardNames persists for the contract: a guard is emitted once, however
	// many methods share it.
	m_pendingGuards.clear();
}

void ContractBuilder::buildModifierChain(
	solidity::frontend::FunctionDefinition const& _func,
	awst::ContractMethod& _method,
	std::vector<ParamDecode> const& _paramDecodes,
	NodeMap<solidity::frontend::VariableDeclaration, std::string> const& _shadows,
	std::optional<int> _chain)
{
	int chainId = _chain ? *_chain : awst::NameGen::next("ModifierChainBuilder.modChainCounter");

	auto const& modifiers = _func.modifiers();
	std::string baseName = _method.memberName.empty()
		? _func.name() : _method.memberName;
	auto const& cref = m_contractId;

	// What a layer of the chain holds of each parameter is the variable the code reads. The entry decodes the ABI
	// arguments once (buildFunction prepends the decodes to it) and every layer takes the decoded values: an
	// assignment in any layer is an assignment to that layer's own argument, which it passes to the layers below.
	std::vector<awst::SubroutineArgument> frameArgs = _method.args;
	for (auto& argument: frameArgs)
		for (auto const& decode: _paramDecodes)
			if (decode.wireName() == argument.name)
			{
				argument.name = decode.name;
				argument.wtype = decode.type;
			}

	bool const repeats = SolcFacts::repeatsBody(_func, &m_exprBuilder->currentContract);
	// A fallback's calldata and its parameter's coordinates, set once here, are frame arguments of every layer.
	std::vector<std::shared_ptr<awst::Statement>> entryCalldata;
	if (m_functionCtx->fallbackCalldataHandedIn)
		for (auto& argument: setOwnCalldata(*m_functionCtx, _method.sourceLocation, entryCalldata))
			frameArgs.push_back(std::move(argument));
	std::vector<ThreadedParameter> threadedParams;
	if (!m_typeMapper.profile().viaIRSequencing && repeats)
	{
		// Legacy compiles the function and its modifiers into one frame: whatever a layer leaves in a parameter
		// is what every later step finds. When a body can run more than once that is observable, so every layer
		// hands every parameter back to the layer above it. Nothing is decided by what assigns the parameter.
		auto assigned = assignedParameters(_func);
		assigned.merge(SolcFacts::assignedInModifierArguments(_func));
		for (auto const& declared: _func.parameters())
		{
			auto const* parameter = declared.get();
			if (parameter->name().empty()) continue;
			auto const loc = makeLoc(parameter->location());
			auto const holding = parameterHolding(*m_functionCtx, *parameter, frameArgs, {}, loc);
			if (assigned.contains(parameter) && (holding.arguments.empty() || !holding.unpassed.empty()))
				Logger::instance().internalError("no frame argument holds parameter `" + parameter->name()
					+ "`, which is re-assigned in a function whose modifier can run the body more than once", loc);
			// The body reads a parameter it re-points through a local of its own (buildCallableBody).
			auto const shadow = _shadows.find(parameter);
			auto const bodyName = shadow != _shadows.end() ? shadow->second : holding.bodyName;
			for (auto const& argument: holding.arguments)
				threadedParams.push_back({argument.name, argument.type, [argument, bodyName](awst::SourceLocation const& l) {
					return argument.current(bodyName, l);
				}});
		}
	}
	// Puya copies a mutable argument that the callee re-assigned back into the variable it was passed from. For a
	// calldata array or struct held as a value that is never Solidity's meaning: calldata is not written through,
	// so the only change is a re-pointing, which belongs to the layer that made it (and, under legacy, to the
	// layers it is handed to). Where a layer below can re-assign one (a modifier's argument; under legacy any
	// layer once the hand-over exists), it is passed on as a copy, which has no variable to copy back into.
	std::set<std::string> copied;
	{
		auto const assignedByArguments = SolcFacts::assignedInModifierArguments(_func);
		bool const handedOver = !m_typeMapper.profile().viaIRSequencing && repeats;
		for (auto const& declared: _func.parameters())
		{
			if (declared->name().empty() || declared->referenceLocation() != VariableDeclaration::Location::CallData
				|| (!handedOver && !assignedByArguments.contains(declared.get()))) continue;
			auto const holding = parameterHolding(*m_functionCtx, *declared, frameArgs, {}, makeLoc(declared->location()));
			if (holding.mutableValue)
				for (auto const& argument: holding.arguments) copied.insert(argument.name);
		}
	}
	ReturnThreading const threading(_func, _method, frameArgs, std::move(copied), chainId, m_typeMapper,
		std::move(threadedParams));

	// Pure guards are inserted at the front of the innermost link built so
	// far: outer guards run before inner ones and before that link's own
	// argument bindings, in solc's order.
	size_t guardInsertAt = 0;
	auto insertGuard = [&](std::vector<std::shared_ptr<awst::Statement>> statements) {
		auto& body = m_modifierSubroutines.back().body->body;
		body.insert(body.begin() + static_cast<std::ptrdiff_t>(guardInsertAt),
			std::make_move_iterator(statements.begin()), std::make_move_iterator(statements.end()));
	};

	// Innermost subroutine = original function body.
	std::string bodySubName = baseName + "__body_" + std::to_string(chainId);
	{
		// Return params (in/out) + function params; internal, not ABI-routable.
		awst::ContractMethod bodySub(cref, bodySubName, threading.chainType(), threading.layerArgs(),
			_method.sourceLocation);
		bodySub.body = _method.body; // move the original function body here
		if (bodySub.body) threading.threadBodyReturns(bodySub.body->body);
		size_t const bodyStatements = bodySub.body ? bodySub.body->body.size() : 0;
		// Calldata returns enter the body as their coordinate variables.
		std::vector<std::shared_ptr<awst::Statement>> bridgeEntry;
		for (auto const& parameter: _func.returnParameters())
			if (!parameter->name().empty() && parameter->referenceLocation() == VariableDeclaration::Location::CallData)
			{
				bool const narrow = m_typeMapper.program().narrowCalldata;
				appendCalldataReturnBindings(bridgeEntry, parameter->name(),
					awst::makeVarExpression(parameter->name(), calldataReferenceType(narrow), bodySub.sourceLocation),
					narrow, CalldataReference::hasLength(parameter->type()), bodySub.sourceLocation);
			}
		if (!bridgeEntry.empty()) awst::prependAll(bodySub.body->body, bridgeEntry);
		guardInsertAt = bodySub.body ? bodySub.body->body.size() - bodyStatements : 0;
		// A named-return body (`{ r += 1; }`) sets the return-param vars but may fall off
		// the end without a `return` — append one that threads them back out.
		if (bodySub.body && !awst::blockAlwaysTerminates(*bodySub.body))
			bodySub.body->body.push_back(threading.makeThreadedReturn(bodySub.sourceLocation, true));
		// The body was built before its link: a result it names is the argument the link declares.
		awst::visitExpressions(bodySub, [&](awst::Expression const& expression) {
			if (auto const* variable = dynamic_cast<awst::VarExpression const*>(&expression))
				threading.checkResultUse(*variable);
		});
		m_modifierSubroutines.push_back(std::move(bodySub));
	}

	// Modifier subroutines innermost→outermost, each calling the next.
	std::string nextSubName = bodySubName;

	for (int i = static_cast<int>(modifiers.size()) - 1; i >= 0; --i)
	{
		auto const& modInvocation = modifiers[i];
		auto const* modDef =
			SolcFacts::resolveModifier(*modInvocation, &m_exprBuilder->currentContract);
		if (!modDef)
			continue; // constructor base call — handled elsewhere

		// Each chain link is a distinct emitted frame. It inherits the enclosing
		// parameter bindings, but its own aliases/remaps cannot leak to another
		// invocation of the same modifier (including exceptional exits).
		solidity::ScopedSaveAndRestore bindingsGuard(
			m_functionCtx->bindings, ScopeState{m_functionCtx->bindings});

		// Constructor frames configure their own conventions, and a function
		// holding a calldata frame reads msg.data from it: both keep the chain.
		auto const& program = m_typeMapper.program();
		if (auto shape = guardShape(*modDef, program); shape.pure && !_func.isConstructor()
			&& guardUseCount(*modDef) >= 2
			&& !(shape.readsMessageData && program.callablesWithCalldata.contains(_func.id())))
		{
			insertGuard(buildGuardCall(*modInvocation, *modDef));
			continue;
		}

		std::string modSubName = baseName + "__mod" + std::to_string(i) + "_" + std::to_string(chainId);

		awst::ContractMethod modSub(cref, modSubName, threading.chainType(), threading.layerArgs(),
			makeLoc(modDef->location()));

		auto modBody = awst::makeBlock(modSub.sourceLocation);
		size_t const linkPrologue = modBody->body.size();
		auto const modifierThreading = threading.forModifier(*modBody, m_typeMapper.profile().viaIRSequencing);

		bindModifierArguments(*modInvocation, *modDef, *modBody);

		// At `_`: pass the source-local inputs and capture the next link's outputs.
		auto makePlaceholder = [&, nextSubName,
			loc = modSub.sourceLocation]() {
			auto placeholderBlock = awst::makeBlock(loc);
			auto call = awst::makeSubroutineCall(
				awst::InstanceMethodTarget{nextSubName}, threading.chainType(), loc);
			modifierThreading.pushThreadedArgs(call, loc);
			modifierThreading.captureReturn(placeholderBlock, std::move(call), loc);
			return placeholderBlock;
		};

		solidity::ScopedSaveAndRestore modifierGuard(m_functionCtx->inModifierBody, true);
		auto translatedBody = buildBlock(*m_functionCtx, modDef->body(), std::move(makePlaceholder));

		if (translatedBody)
		{
			if (modifierThreading.threads())
				modifierThreading.threadBareReturns(translatedBody->body);

			awst::appendAll(modBody->body, translatedBody->body);
		}

		// Modifier falls off the end → return the threaded return-param values.
		modBody->body.push_back(modifierThreading.makeThreadedReturn(modSub.sourceLocation));

		modSub.body = modBody;
		m_modifierSubroutines.push_back(std::move(modSub));
		guardInsertAt = linkPrologue;
		nextSubName = modSubName;
	}

	// Rewrite _method.body to zero-init the return-param vars, call the outermost modifier
	// (threading the return params in), capture them back, and return them.
	// The entry passes the decoded arguments (buildFunction prepends the decodes to it).
	_method.body = threading.makeEntryBody(nextSubName);
	awst::prependAll(_method.body->body, entryCalldata);
}

bool constructorBodyIsSubroutine(solidity::frontend::FunctionDefinition const& _constructor)
{
	struct ReturnScan: solidity::frontend::ASTConstVisitor
	{
		bool found = false;
		bool visit(solidity::frontend::Return const&) override { found = true; return false; }
	} returns;
	_constructor.body().accept(returns);
	return returns.found || hasModifierDefinition(_constructor);
}

std::vector<awst::SubroutineArgument> ContractBuilder::constructorFrameArguments(
	solidity::frontend::FunctionDefinition const& _constructor)
{
	std::vector<awst::SubroutineArgument> arguments;
	for (auto const& parameter: _constructor.parameters())
	{
		// An unnamed constructor parameter is accepted at the ABI boundary, but
		// neither its body nor a modifier invocation can reference it. Do not
		// invent and thread a dead internal local for it.
		if (parameter->name().empty())
			continue;
		// A pointer-backed parameter was spilled at entry; the chain threads its offset.
		if (m_typeMapper.program().memoryRepresentation.usesPointer(*parameter)
			&& !memoryUsesArena(m_typeMapper.map(parameter->type())))
			arguments.emplace_back(m_functionCtx->scope.bindings.arenaAggregates.get(parameter->id()),
				awst::WType::uint64Type(), makeLoc(parameter->location()));
		else
			arguments.emplace_back(m_functionCtx->scope.awstVarName(*parameter),
				m_typeMapper.program().wordBoundaries.contains(parameter->id()) ? awst::WType::biguintType()
					: m_typeMapper.mapCarrier(*parameter), makeLoc(parameter->location()));
	}
	return arguments;
}

void ContractBuilder::buildConstructorModifierChain(
	solidity::frontend::FunctionDefinition const& _func,
	std::shared_ptr<awst::Block>& _body,
	std::vector<awst::SubroutineArgument> const& _frameArguments,
	NodeMap<solidity::frontend::VariableDeclaration, std::string> const& _shadows)
{
	bool const hasModifier = hasModifierDefinition(_func);
	if (!constructorBodyIsSubroutine(_func))
		return;

	awst::ContractMethod constructor(m_contractId, "__ctor_" + std::to_string(_func.id()), awst::WType::voidType(),
		_frameArguments, makeLoc(_func.location()));
	constructor.body = std::move(_body);

	if (!hasModifier)
	{
		auto const& loc = constructor.sourceLocation;
		auto call = awst::makeSubroutineCall(
			awst::InstanceMethodTarget{constructor.memberName}, awst::WType::voidType(), loc);
		for (auto const& arg: constructor.args)
			awst::pushCallArg(call->args, awst::makeVarExpression(arg.name, arg.wtype, arg.sourceLocation));
		m_modifierSubroutines.push_back(std::move(constructor));
		_body = awst::makeBlock(loc);
		_body->body.push_back(awst::makeExpressionStatement(std::move(call), loc));
		return;
	}

	solidity::ScopedSaveAndRestore returnTypeGuard(
		m_functionCtx->returnType, awst::WType::voidType());
	solidity::ScopedSaveAndRestore frameGuard(m_functionCtx->frameIsProgram, true);
	buildModifierChain(_func, constructor, {}, _shadows);
	_body = std::move(constructor.body);
}

} // namespace puyasol::builder
