#include "builder/program/ContractBuilder.h"
#include "builder/solc/NodeOrder.h"
#include "builder/avm/ExecutionContext.h"
#include "builder/avm/XchainAccounts.h"
#include "builder/router/RouterConditions.h"
#include "builder/types/EncodedSize.h"
#include "builder/solc/SourceAnalysis.h"
#include "builder/memory/EvmMemoryCodec.h"
#include "builder/types/SolIntType.h"
#include "builder/memory/EvmMemoryAccess.h"
#include "builder/router/SelectorRouter.h"
#include "builder/solc/StateVarWalker.h"
#include "builder/ast/calls/SolNewExpression.h"
#include "builder/ast/SolStatement.h"
#include "builder/ast/MemoryOperand.h"
#include "builder/solc/SolcFacts.h"
#include "builder/calls/FunctionPointerBuilder.h"
#include "builder/storage/slot/EvmSlotLowering.h"
#include "builder/types/Arc4Defaults.h"
#include "builder/types/TypeCoercion.h"
#include "builder/types/ConversionPlan.h"
#include "builder/solc/SolcTypes.h"
#include "builder/types/CalldataLocals.h"
#include "Logger.h"

#include <libsolidity/ast/ASTVisitor.h>
#include <libsolutil/Common.h>

#include <boost/multiprecision/cpp_int.hpp>
#include <algorithm>
#include <map>
#include <set>

namespace puyasol::builder
{

std::shared_ptr<awst::Expression> ContractBuilder::lowerStateInitializer(
	solidity::frontend::VariableDeclaration const& _var,
	awst::WType const* _target,
	awst::SourceLocation const& _loc)
{
	auto value = m_exprBuilder->pinIfWriteBacks(m_exprBuilder->lower(*_var.value()), _loc);
	// `T x = f();` with f returning `T storage`: the initializer stores the referenced value.
	return EvmSlotLowering::convertOperand(*m_exprBuilder, m_exprBuilder->scope(), std::move(value),
		_var.value()->annotation().type, _var.type(), _target, ConversionContext::Initialization, _loc);
}

/// Slot space defaults to zero; explicit initializers use the shared typed writer.
void ContractBuilder::emitStorageStateVarInit(
	solidity::frontend::VariableDeclaration const& var,
	std::vector<std::shared_ptr<awst::Statement>>& targetBody,
	awst::SourceLocation const& loc)
{
	if (!var.value()) return;
	EvmSlotLowering low(*m_exprBuilder, *m_exprBuilder->currentScope, loc);
	auto addr = low.addrForStateVar(var);
	if (!addr) return;
	std::vector<std::shared_ptr<awst::Statement>> writes;
	// An aggregate in storage (`S t = pick();` with pick returning `S storage`) is copied in place, as an
	// assignment copies it: its words may be the variable's.
	auto const* source = var.value()->annotation().type;
	if (source && !source->isValueType() && !typeAs<solidity::frontend::MappingType>(source)
		&& source->dataStoredIn(solidity::frontend::DataLocation::Storage)
		&& EvmSlotLowering::isStorageStateRef(*var.value()))
	{
		auto from = low.resolveHeld(*var.value());
		if (!from) return; // already reported
		if (!low.assignFrom(*addr, EvmSlotLowering::CopySource(*from), var.type(), source, writes))
		{
			Logger::instance().error("unsupported state initializer for '" + var.name() + "'", loc);
			return;
		}
		m_exprBuilder->appendEffectsTo(targetBody);
		targetBody.insert(targetBody.end(), writes.begin(), writes.end());
		return;
	}
	auto value = lowerStateInitializer(var, addr->wtype, loc);
	if (!value) return;
	if (!low.writeAny(*addr, var.type(), std::move(value), writes))
	{
		Logger::instance().error("unsupported state initializer for '" + var.name() + "'", loc);
		return;
	}
	m_exprBuilder->appendEffectsTo(targetBody);
	targetBody.insert(targetBody.end(), writes.begin(), writes.end());
}

/// buildApprovalProgram phase: state variable initialization for one contract level.
void ContractBuilder::emitStateVarInitFor(
	solidity::frontend::ContractDefinition const& base,
	std::vector<std::shared_ptr<awst::Statement>>& targetBody,
	awst::SourceLocation const& loc)
{
	for (auto const* var: base.stateVariables())
	{
		// Only slot and immutable state is initialized here; transient state
		// belongs to the transient runtime, constants have no storage.
		if (var->isConstant()
			|| var->referenceLocation() == solidity::frontend::VariableDeclaration::Location::Transient)
			continue;

		// Slot space zero-initialises for free (absent box = 0); only
		// explicit initializers need a write. Immutables keep their named
		// cells (they are not in EVM storage) and fall through.
		if (!var->immutable())
		{
			emitStorageStateVarInit(*var, targetBody, loc);
			continue;
		}

		// Immutables: an absent cell already reads as the solc default, so
		// only explicit values execute in the constructor schedule.
		if (!var->value()) continue;
		auto const* type = m_typeMapper.map(var->type());
		auto value = lowerStateInitializer(*var, type, loc);
		if (!value) continue;
		m_exprBuilder->appendEffectsTo(targetBody);
		auto cell = awst::makeAppStateExpression(awst::makeUtf8BytesConstant(m_storageMapper.immutableKey(*var), loc,
			awst::WType::stateKeyType()), type, loc);
		targetBody.push_back(awst::makeExpressionStatement(
			awst::makeAssignmentExpression(std::move(cell), std::move(value), loc, type), loc));
	}
}

void ContractBuilder::spillPointerConstructorParameters(
	solidity::frontend::FunctionDefinition const& _constructor,
	std::vector<std::shared_ptr<awst::Statement>>& _out)
{
	for (auto const& parameter: _constructor.parameters())
	{
		if (parameter->name().empty()
			|| !m_typeMapper.program().memoryRepresentation.usesPointer(*parameter)
			|| !m_functionCtx->scope.bindings.arenaAggregates.get(parameter->id()).empty()) continue;
		auto const* wtype = m_typeMapper.map(parameter->type());
		if (memoryUsesArena(wtype)) continue;
		auto loc = makeLoc(parameter->location());
		std::shared_ptr<awst::Expression> value;
		if (auto const* remap = m_functionCtx->scope.bindings.paramRemaps.find(parameter->id()))
		{
			value = awst::makeVarExpression(remap->name, remap->type, loc);
			m_functionCtx->scope.bindings.paramRemaps.erase(parameter->id());
		}
		else value = awst::makeVarExpression(m_functionCtx->scope.awstVarName(*parameter), wtype, loc);
		std::string const name = awst::generatedName("__blobagg_off_") + std::to_string(parameter->id());
		// A decoded constructor argument is one value.
		if (!spillEvmMemoryValue(m_typeMapper, parameter->type(), std::move(value),
			name, loc, _out, OneValue::held(), true))
			throw SizeError("Cannot allocate constructor memory parameter");
		m_functionCtx->scope.bindings.arenaAggregates.set(parameter->id(), name);
	}
}

/// Bind each argument at its evaluation position, before later arguments can mutate it.
void ContractBuilder::bindBaseCtorArgs(
	solidity::frontend::FunctionDefinition const& constructor,
	std::vector<solidity::frontend::ASTPointer<solidity::frontend::Expression>> const& args,
	std::shared_ptr<awst::Block> const& body)
{
	using solidity::frontend::VariableDeclaration;
	auto const& params = constructor.parameters();
	for (size_t i = 0; i < args.size(); ++i)
	{
		auto const& parameter = *params.at(i);
		auto loc = makeLoc(args[i]->location());
		bool const slot = parameter.referenceLocation() == VariableDeclaration::Location::Storage;
		// solc moves the argument into the parameter as it is: a word inline assembly wrote stays the word.
		bool const word = m_typeMapper.program().wordBoundaries.contains(parameter.id());
		auto const* type = slot ? m_typeMapper.mapCarrier(parameter)
			: word ? awst::WType::biguintType() : m_typeMapper.map(parameter.type());
		// A memory argument is shared with the base constructor, as in any internal call; one too large for one
		// value is only ever held by its offset.
		bool const pointer = !slot && (m_typeMapper.program().memoryRepresentation.usesPointer(parameter)
			|| memoryUsesArena(type));
		auto operand = m_exprBuilder->lowerOperand([&]() -> std::shared_ptr<awst::Expression> {
			if (word)
				return m_exprBuilder->assemblyWord(parameter.type(), *args[i], loc);
			if (pointer)
				return MemoryOperand::buildMemoryReference(*m_exprBuilder,
					*m_exprBuilder->currentScope, SolcFacts::unparenthesized(*args[i]), parameter.type(), loc);
			if (!slot)
				return m_exprBuilder->buildExpr(*args[i]);
			return EvmSlotLowering(*m_exprBuilder, *m_exprBuilder->currentScope, loc).slotOf(*args[i], false);
		});
		auto value = m_exprBuilder->pinIfWriteBacks(std::move(operand), loc);
		if (!value)
			continue;
		m_exprBuilder->appendEffectsTo(body->body);
		if (pointer)
		{
			m_functionCtx->scope.bindings.paramRemaps.erase(parameter.id());
			m_functionCtx->scope.bindMemory(parameter, std::move(value), loc, body->body);
			continue;
		}
		if (!slot && !word)
			value = EvmSlotLowering::convertOperand(*m_exprBuilder, *m_exprBuilder->currentScope,
				std::move(value), args[i]->annotation().type, parameter.type(), type, ConversionContext::Argument, loc);
		auto target = awst::makeVarExpression(m_functionCtx->scope.awstVarName(parameter), type, loc);
		if (slot)
			m_functionCtx->scope.bindings.slotStorageRefs.set(parameter.id(), target);
		body->body.push_back(awst::makeAssignmentStatement(target, std::move(value), loc));
	}
}

/// Shared creation/post-init schedule, using solc's effective argument nodes and C3 order.
void ContractBuilder::emitConstructorPlan(
	solidity::frontend::ContractDefinition const& _contract,
	std::shared_ptr<awst::Block> const& body, awst::SourceLocation const& initLoc)
{
	using namespace solidity::frontend;
	auto const& linearized = _contract.annotation().linearizedBaseContracts;
	// Argument nodes are not Scopable. Index their lexical owners once; solc's
	// baseConstructorArguments still decides which node supplies each base.
	NodeMap<ASTNode, ContractDefinition const*> owners;
	std::vector<int64_t> remappedParams;
	for (auto const* level: linearized)
	{
		for (auto const& spec: level->baseContracts())
			owners.emplace(spec.get(), level);
		if (auto const* ctor = level->constructor())
		{
			for (auto const& invocation: ctor->modifiers())
				owners.emplace(invocation.get(), level);
			if (level != &_contract)
				for (auto const& param: ctor->parameters())
				{
					// A parameter a word inline assembly wrote is passed to holds that word (bindBaseCtorArgs).
					auto const* type = param->referenceLocation() == VariableDeclaration::Location::Storage
						? m_typeMapper.mapCarrier(*param)
						: m_typeMapper.program().wordBoundaries.contains(param->id()) ? awst::WType::biguintType()
						: m_typeMapper.map(param->type());
					m_functionCtx->scope.bindings.paramRemaps.set(param->id(), ParamRemap{
						awst::generatedName("__ctor_param_") + std::to_string(param->id()), type});
					if (param->referenceLocation() != VariableDeclaration::Location::Storage
						&& m_typeMapper.program().wordBoundaries.contains(param->id()))
						m_functionCtx->scope.bindings.assemblyWords.set(param->id(), ScopeState::heldWord());
					remappedParams.push_back(param->id());
				}
		}
	}
	// Creation code (state-variable initializers, base-constructor arguments,
	// constructor bodies) runs in this one frame. When any of it reaches a
	// calldata consumer, the frame holds the creation calldata, empty on the EVM,
	// before the first initializer runs; a constructor body's own prelude
	// (prepareAssemblyBoundary) only covers what follows it.
	auto const& withCalldata = m_typeMapper.program().callablesWithCalldata;
	if (!m_functionCtx->hasCalldataFrame
		&& std::any_of(linearized.begin(), linearized.end(), [&](ContractDefinition const* level) {
			return withCalldata.contains(level->id())
				|| (level->constructor() && withCalldata.contains(level->constructor()->id()));
		}))
	{
		m_functionCtx->hasCalldataFrame = true;
		body->body.push_back(awst::makeAssignmentStatement(
			CalldataLocals::blob(initLoc), awst::makeBytesConstant({}, initLoc), initLoc));
	}
	struct Arguments {
		ContractDefinition const* owner;
		std::vector<ASTPointer<Expression>> const* expressions;
	};
	NodeMap<ContractDefinition, Arguments> arguments;
	for (auto const& [ctor, node]: _contract.annotation().baseConstructorArguments)
	{
		auto const* expressions = dynamic_cast<ModifierInvocation const*>(node)
			? static_cast<ModifierInvocation const*>(node)->arguments()
			: static_cast<InheritanceSpecifier const*>(node)->arguments();
		if (expressions && !expressions->empty())
			arguments.emplace(ctor->annotation().contract, Arguments{owners.at(node), expressions});
	}
	auto activate = [&](FunctionDefinition const* ctor) {
		m_functionCtx->inConstructor = true;
		m_functionCtx->callableId = ctor ? ctor->id() : 0;
	};

	// The deployed constructor's memory arguments are in memory before anything
	// runs (solc copies them first): one object, shared by base-constructor
	// arguments and the body.
	if (auto const* ctor = _contract.constructor(); ctor && ctor->isImplemented())
	{
		activate(ctor);
		spillPointerConstructorParameters(*ctor, body->body);
	}

	// Legacy initializes all state before evaluating base arguments. Via-IR
	// initializes each level immediately before executing its constructor.
	if (!m_typeMapper.profile().viaIRSequencing)
		for (auto it = linearized.rbegin(); it != linearized.rend(); ++it)
			emitStateVarInitFor(**it, body->body, initLoc);

	// Legacy visits base constructors in C3 order. IR evaluates each owner's
	// explicit argument expressions first, sorted by the same inheritance order.
	for (auto const* level: linearized)
	{
		activate(level->constructor());
		for (auto const* target: linearized)
			if (auto it = arguments.find(target); it != arguments.end()
				&& (m_typeMapper.profile().viaIRSequencing ? it->second.owner == level : target == level))
			{
				activate(it->second.owner->constructor());
				bindBaseCtorArgs(*target->constructor(), *it->second.expressions, body);
			}
	}
	for (auto it = linearized.rbegin(); it != linearized.rend(); ++it)
	{
		auto const* ctor = (*it)->constructor();
		activate(ctor);
		if (m_typeMapper.profile().viaIRSequencing)
			emitStateVarInitFor(**it, body->body, initLoc);
		if (!ctor || !ctor->isImplemented())
			continue;
		spillPointerConstructorParameters(*ctor, body->body);
		CallableBody built;
		std::vector<awst::SubroutineArgument> frameArguments;
		if (constructorBodyIsSubroutine(*ctor))
		{
			frameArguments = constructorFrameArguments(*ctor);
			built = buildCallableBody(*m_functionCtx, *ctor, frameArguments);
		}
		else built.body = buildBlock(*m_functionCtx, ctor->body());
		auto ctorBody = built.body;
		buildConstructorModifierChain(*ctor, ctorBody, frameArguments, built.shadows);
		awst::appendAll(body->body, ctorBody->body);
	}
	m_functionCtx->inConstructor = false;
	m_functionCtx->callableId = 0;
	for (auto id: remappedParams)
		m_functionCtx->scope.bindings.paramRemaps.erase(id);
}

/// buildApprovalProgram phase: the EVM memory page init (zeroed pages, FMP = 0x80),
/// run before the create/dispatch split so constructor memory locals see it.
/// Scratch-page zeroing is backing storage, not an EVM access: MSIZE is set apart (AWSTBuilder::buildProgram).
void ContractBuilder::emitMemoryArenaInit(
	awst::Block& body, awst::SourceLocation const& loc)
{
	auto const scratch = m_typeMapper.scratchLayout();
	// Zeroed pages; the first carries the free memory pointer (FMP) at 0x40 = 0x80:
	// only the word's last byte (offset 0x5f) is non-zero.
	for (int s = scratch.memoryFirst(); s <= scratch.memoryLast(); ++s)
	{
		std::shared_ptr<awst::Expression> page = awst::makeBzero(ScratchLayout::slotSize, loc);
		if (s == scratch.memoryFirst())
			page = awst::makeReplace3(std::move(page), awst::makeIntegerConstant("95", loc), // 0x40 + 31
				awst::makeBytesConstant(std::vector<uint8_t>{0x80}, loc, awst::BytesEncoding::Unknown), loc);
		body.body.push_back(awst::makeExpressionStatement(awst::makeStoreSlot(s, std::move(page), loc), loc));
	}
}

/// A contract another contract creates keeps the app id of each library it needs (ProgramPlan::libraryIdGlobals):
/// its creator hands them over as the create call's arguments, in library-name order (SolNewExpression). Deployed by
/// hand it gets no arguments and keeps TMPL_LIB_<L>, which the deployer links.
void ContractBuilder::storeLibraryIds(awst::Block& _createBlock, awst::SourceLocation const& _loc)
{
	auto const* u64 = awst::WType::uint64Type();
	uint64_t index = 0;
	for (auto const& library: m_typeMapper.program().libraryIdGlobals)
	{
		auto handed = awst::makeConditional(
			awst::makeNumericCompare(awst::makeTxn("NumAppArgs", u64, _loc), awst::NumericComparison::Gt,
				awst::makeIntegerConstant(index, _loc), _loc),
			awst::makeBtoi(awst::makeAppArg(static_cast<int>(index), _loc), _loc),
			awst::makeTemplateVar("TMPL_LIB_" + library, u64, _loc), u64, _loc);
		auto cell = awst::makeAppStateExpression(awst::makeUtf8BytesConstant(ExecutionContext::libraryIdKey(library),
			_loc, awst::WType::stateKeyType()), u64, _loc);
		_createBlock.body.push_back(awst::makeExpressionStatement(
			awst::makeAssignmentExpression(std::move(cell), std::move(handed), _loc, u64), _loc));
		m_typeMapper.artifacts().linkedLibraries.insert(library);
		++index;
	}
}

awst::ContractMethod ContractBuilder::buildApprovalProgram(
	solidity::frontend::ContractDefinition const& _contract
)
{
	auto method = awst::ContractMethod(m_contractId, "approval_program",
		awst::WType::boolType(), {}, makeLoc(_contract.location()));

	auto body = method.body;

	// Create-time check: if (Txn.ApplicationID == 0) { base_ctors; ctor_body; return true; }
	{
		auto isCreate = awst::makeNumericCompare(awst::makeTxn("ApplicationID", awst::WType::uint64Type(), method.sourceLocation),
			awst::NumericComparison::Eq, awst::makeZero(method.sourceLocation), method.sourceLocation);

		auto createBlock = awst::makeBlock(method.sourceLocation);
		// The EVM profile takes NoOp calls only: one assert ahead of creation
		// and every route. The ARC-4 router handles other OnCompletion values.
		bool const evmProfile = m_typeMapper.profile().contractAbi == ContractAbi::Evm && !m_logicSig;
		if (evmProfile && m_typeMapper.program().creationOnly())
			body->body.push_back(awst::makeAssertStatement(isCreationProgramCall(method.sourceLocation),
				method.sourceLocation, "creation is a NoOp call, initialization an UpdateApplication call"));
		else if (evmProfile)
			body->body.push_back(awst::makeAssertStatement(isNoOpCall(method.sourceLocation), method.sourceLocation,
				"only NoOp calls"));
		// The owner claim is checked before anything that can read msg.sender runs: the create call, the bare
		// route and every dispatched route, __postInit included (XchainAccounts.h, claimCheck).
		if (auto const& xc = m_typeMapper.profile().xchainAccounts)
			body->body.push_back(claimCheck(*xc, ExecutionContext::sender(m_typeMapper.program(), method.sourceLocation),
				method.sourceLocation));
		if (!evmProfile)
			createBlock->body.push_back(awst::makeAssertStatement(isNoOpCall(method.sourceLocation), method.sourceLocation,
				"creation must be a NoOp call"));

		// The runtime-only program is never deployed itself: its delegate
		// copies are created through the delegate prologue.
		if (m_typeMapper.program().runtimeOnly())
			createBlock->body.push_back(awst::makeReturnStatement(awst::makeFalse(method.sourceLocation), method.sourceLocation));
		else
		{
			storeLibraryIds(*createBlock, method.sourceLocation);
			if (m_needsPostInit)
			{
				buildPostInitMethod(_contract, method, createBlock);
			}
			else
			{
				solidity::ScopedSaveAndRestore returnTypeGuard(
					m_functionCtx->returnType, awst::WType::boolType());
				emitConstructorPlan(_contract, createBlock, method.sourceLocation);
			}

			// Return true to complete the create transaction
			createBlock->body.push_back(awst::makeReturnStatement(awst::makeTrue(method.sourceLocation), method.sourceLocation));
		}

		// Inserted by AWSTBuilder, once every body has lowered, at the start of the program that runs if it uses
		// the pages: a logic signature runs its entry function, not this program.
		awst::Block memory;
		emitMemoryArenaInit(memory, method.sourceLocation);
		m_memoryInit = std::move(memory.body);

		body->body.push_back(awst::makeIfElse(
			isCreate, createBlock, nullptr, method.sourceLocation));
	}

	// The selector dispatch (ARC-4 router + EVM compat arms) is appended by
	// ContractBuilder::build AFTER every method body exists: the EVM route
	// arms name generated methods, which are not built yet at this point.
	// Nothing else touches the approval body in between.
	return method;
}

} // namespace puyasol::builder
