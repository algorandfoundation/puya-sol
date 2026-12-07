/// @file SolInlineAssembly.cpp

#include "builder/ast/stmts/SolInlineAssembly.h"
#include "awst/NameGen.h"
#include "builder/abi/SelectorSemantics.h"
#include "builder/avm/EvmFeaturePolicy.h"
#include "builder/solc/SourceAnalysis.h"
#include "builder/context/ContractContext.h"
#include "builder/yul/AssemblyBoundary.h"
#include "builder/yul/AssemblyBuilder.h"
#include "builder/solc/SolcConstFold.h"
#include "builder/solc/SolcFacts.h"
#include "builder/solc/PreparedAssembly.h"
#include "builder/ast/calls/InnerCallHandlers.h"
#include "builder/types/TypeMapper.h"
#include "builder/storage/StorageLayout.h"

#include "builder/storage/TransientStorage.h"
#include "Logger.h"

#include <libsolidity/ast/ASTUtils.h>
#include <libsolidity/ast/Types.h>
#include <libsolutil/Numeric.h>

#include <algorithm>
#include <functional>
#include "builder/solc/SolcTypes.h"
// yul nodes BY VALUE (the AST aliases are std::variant, which needs
// complete types). Kept out of AssemblyBuilder.h so only the TUs that
// actually instantiate them pay the ~223k lines.
#include <libyul/AST.h>
#include <libyul/Dialect.h>

namespace puyasol::builder
{

using namespace solidity::frontend;

namespace
{



/// Per-block overlays share one classification of each solc external reference.
/// Contract layout routes are independent of those mutable local bindings.
class AssemblyBindings: public AssemblyBuilder::BlockBindings
{
public:
	AssemblyBindings(BlockContext& block, InlineAssembly const& node)
		: blk(block)
	{
		params = block.fn.params;
		declName = [&block](VariableDeclaration const& _vd) { return block.scope.awstVarName(_vd); };
		for (auto const& [name, type]: params) paramNames.insert(name);
		// The host's solc layout, including inherited layout-at offsets.
		for (auto const& [yulId, info]: node.annotation().externalReferences)
			if (auto const* declaration = dynamic_cast<VariableDeclaration const*>(info.declaration))
				bind({*declaration, info, yulId->name.str()}, blk.builderCtx().storageLayout);
	}

private:
	struct Reference
	{
		VariableDeclaration const& declaration;
		InlineAssemblyAnnotation::ExternalIdentifierInfo const& info;
		std::string name;
	};
	BlockContext& blk;
	std::set<std::string> paramNames;

	void bind(Reference const& ref, StorageLayout const& layout)
	{
		auto const& vd = ref.declaration;
		auto const& suffix = ref.info.suffix;
		if (vd.isConstant())
		{
			if (!isConstantVariableRecursive(vd))
				if (auto word = SolcConstFold::constantVarEvmWord(vd))
					constants[ref.name] = word->str();
			return;
		}
		bindParameter(ref);
		auto slot = blk.scope.bindings.slotStorageRefs.get(vd.id());
		if (!vd.isStateVariable() && vd.type()->dataStoredIn(DataLocation::Storage))
		{
			// solc CopyTranslate gives reference locals a slot, never a packed offset.
			if (suffix == "offset") constants[ref.name] = "0";
			else if (suffix == "slot")
			{
				auto const* local = dynamic_cast<awst::VarExpression const*>(slot.get());
				structRefSlotLocals[ref.name] = local ? local->name : blk.scope.awstVarName(vd);
			}
		}
		if (vd.isStateVariable())
			bindLayout(ref, vd, layout);
	}

	void bindLayout(Reference const& ref, VariableDeclaration const& state, StorageLayout const& layout)
	{
		std::string slot;
		unsigned offset = 0;
		auto read = [&](auto const* info) {
			if (!info) return false;
			slot = info->slot.str();
			offset = info->byteOffset;
			return true;
		};
		auto const* transient = blk.builderCtx().transientStorage;
		if (!(state.referenceLocation() == VariableDeclaration::Location::Transient
				? read(transient ? transient->getVarInfoById(state.id()) : nullptr)
				: read(layout.getVarInfoById(state.id()))))
			return;
		if (ref.info.suffix == "slot")
			constants[ref.name] = std::move(slot);
		else if (ref.info.suffix == "offset")
			constants[ref.name] = std::to_string(offset);
	}

	void bindParameter(Reference const& ref)
	{
		auto const& vd = ref.declaration;
		// Match the resolver: declaration-based value names, dotted coordinates.
		std::string name = AssemblyBuilder::externalRefAwstName(ref.info, ref.name,
			[&](auto const& declaration) { return blk.scope.awstVarName(declaration); });
		if (auto word = assemblyWordName(blk.scope, vd); !word.empty())
			wordBindings.emplace(name, std::move(word));
		if ((ref.info.suffix == "slot" || ref.info.suffix == "offset")
			&& (vd.isStateVariable() || vd.referenceLocation() == VariableDeclaration::Location::Storage))
		{
			if (paramNames.insert(name).second) params.emplace_back(name, awst::WType::biguintType());
			return;
		}
		if (vd.referenceLocation() == VariableDeclaration::Location::CallData)
		{
			std::string base = name;
			if (auto dot = base.rfind('.'); dot != std::string::npos)
				if (auto suffix = base.substr(dot + 1); suffix == "offset" || suffix == "length")
					base.resize(dot);
			// ABI-dynamic structs/fixed arrays still occupy ONE calldata stack item.
			if (vd.type()->stackItems().size() == 2) calldataPointerNames.insert(base);
			else if (dynamic_cast<ReferenceType const*>(vd.type())) calldataStaticPtrNames.insert(base);
		}
		if (auto offset = blk.scope.bindings.arenaAggregates.get(vd.id()); !offset.empty())
			arenaOffsetVars[name] = offset;
		// A parameter that holds its own word is that word in Yul too.
		if (paramNames.insert(name).second)
			params.emplace_back(name, wordBindings.contains(name) ? awst::WType::biguintType()
				: blk.typeMapper().map(vd.type()));
	}
};

/// Where a Yul return() ends: `program` when it ends the application call
/// (EVM: inlined code of the executing call), `libraryCall` when it ends a public
/// library function reached by DELEGATECALL (its caller goes on), else only this
/// frame. ARC4 `entries`: routed methods reaching the frame by internal calls (the
/// program's caller edges, ProgramPlan::callers), whose call the bytes then answer; other
/// callers (fallback/receive, EVM-calldata routes) get the raw region, `bare` when one of them
/// can run without application args. `entries` without `program`: the frame's own
/// route, kept when a modifier's link calls the body, so that a typed return
/// ends the call as that route instead of returning to the link.
struct HaltPlan
{
	bool program = false;
	std::vector<std::pair<std::shared_ptr<awst::Expression>, FunctionDefinition const*>> entries{};
	bool bare = false;
	bool libraryCall = false;
};

/// A public library function of another contract, not linked, that a DELEGATECALL of this
/// program enters (`L.f()` from outside the library): a frame of its own on EVM, a subroutine
/// here. One the program reaches only by internal calls runs in its caller's frame on EVM too.
bool delegateFrame(FunctionDefinition const& _function, ContractDefinition const& _host,
	SourceAnalysis const& _analysis)
{
	auto const frames = _analysis.libraryFramesByContract.find(_host.id());
	return &_host != _function.annotation().contract && frames != _analysis.libraryFramesByContract.end()
		&& frames->second.contains(_function.id());
}

/// The libraries whose frames of `_host` reach callable `_seed`, through internal calls or as a
/// modifier: a halt there would have to end that frame, not `_seed`'s subroutine.
std::set<std::string> framesReaching(int64_t _seed, ContractDefinition const& _host, ProgramPlan const& _program)
{
	auto const& _analysis = _program.source();
	auto const& hosted = _program.reachableCallableIds;
	std::set<int64_t> reached{_seed};
	std::vector<int64_t> work{_seed};
	for (size_t i = 0; i < work.size(); ++i)
		if (auto callers = _program.callers.find(work[i]); callers != _program.callers.end())
			for (auto caller: callers->second)
				if (reached.insert(caller).second) work.push_back(caller);
	std::set<std::string> libraries;
	for (auto id: reached)
		if (auto found = _program.functionDeclarations.find(id); id != _seed && hosted.contains(id)
			&& found != _program.functionDeclarations.end() && delegateFrame(*found->second, _host, _analysis))
			libraries.insert(found->second->annotation().contract->name());
	return libraries;
}

/// Whether the block touches memory: it reads or writes it (solc's fact for the block, its Yul functions
/// included), or names a memory variable, whose value is an address.
bool touchesMemory(InlineAssembly const& _block)
{
	if (*_block.annotation().hasMemoryEffects) return true;
	for (auto const& [identifier, reference]: _block.annotation().externalReferences)
		if (auto const* variable = dynamic_cast<VariableDeclaration const*>(reference.declaration))
			if (!variable->isStateVariable() && variable->type()->dataStoredIn(DataLocation::Memory)) return true;
	return false;
}

/// The libraries in whose frames the block runs: in a public library function's own body, or in a
/// function or modifier one reaches. Empty outside a library frame.
std::set<std::string> frameLibraries(BlockContext& blk)
{
	auto const* function = blk.fn.sourceFunction;
	auto const& analysis = blk.typeMapper().analysis();
	auto const& host = blk.builderCtx().currentContract;
	std::set<std::string> libraries;
	if (function && delegateFrame(*function, host, analysis))
		libraries.insert(function->annotation().contract->name());
	for (auto seed: {function ? function->id() : int64_t{0}, blk.fn.callableId})
		if (seed) libraries.merge(framesReaching(seed, host, blk.typeMapper().program()));
	return libraries;
}

HaltPlan haltPlan(BlockContext& blk, awst::SourceLocation const& loc)
{
	auto const* function = blk.fn.sourceFunction;
	auto& ctx = blk.builderCtx();
	auto const& analysis = blk.typeMapper().analysis();
	auto const* host = &ctx.currentContract;
	auto const& program = blk.typeMapper().program();
	HaltPlan plan{blk.fn.frameIsProgram || blk.fn.inModifierBody};
	// The function's own frame ends: not from a modifier's link of its chain, nor when this
	// program also runs it by an internal call, in its caller's frame (one subroutine serves both).
	if (function && delegateFrame(*function, *host, analysis))
	{
		if (blk.fn.inModifierBody || !function->modifiers().empty() || !program.yulReturnEndsFrame(*function))
			EvmFeaturePolicy::report(EvmFeature::LibraryFrameHalt, blk.typeMapper().profile(), loc);
		plan = {};
		plan.libraryCall = true;
		return plan;
	}
	for (auto seed: {function ? function->id() : int64_t{0}, blk.fn.callableId})
		if (seed && !framesReaching(seed, *host, blk.typeMapper().program()).empty())
		{
			EvmFeaturePolicy::report(EvmFeature::LibraryFrameHalt, blk.typeMapper().profile(), loc);
			break;
		}
	if (!function || (!plan.program && !function->isPartOfExternalInterface()))
		return plan;
	// EVM ABI: the raw bytes answer every entry.
	if (blk.typeMapper().profile().contractAbi == ContractAbi::Evm) return {true};
	// A function that an internal call of the program reaches (one that calls itself too) runs there in its
	// caller's frame: the halt ends the call and answers as the executing entry, whichever frame it is in.
	plan.program |= !program.yulReturnEndsFrame(*function);
	// Its EVM-calldata route answers with the raw bytes, which a typed return from the frame would re-encode.
	// Without results the frame's halt already answers with the raw bytes.
	plan.program |= blk.typeMapper().program().evmCalldataRoutes && !function->returnParameters().empty();
	std::set<int64_t> reached{function->id()};
	std::vector<int64_t> work{function->id()};
	for (size_t i = 0; i < work.size(); ++i)
		if (auto callers = program.callers.find(work[i]); callers != program.callers.end())
			for (auto caller: callers->second)
				if (reached.insert(caller).second) work.push_back(caller);
	auto const& bases = host->annotation().linearizedBaseContracts;
	for (auto id: reached)
	{
		auto found = blk.typeMapper().program().functionDeclarations.find(id);
		if (found == blk.typeMapper().program().functionDeclarations.end()) continue;
		auto const* entry = found->second;
		if (!entry->isImplemented()
			|| std::find(bases.begin(), bases.end(), entry->annotation().contract) == bases.end()
			|| (entry->virtualSemantics() && SolcFacts::resolveVirtualIn(*entry, *host) != entry))
			continue;
		plan.bare |= entry->isFallback() || entry->isReceive();
		if (entry->isPartOfExternalInterface())
			plan.entries.emplace_back(SelectorSemantics::routeSelector(ctx, *entry, *entry->functionType(false), loc), entry);
	}
	// Only the frame's own route executes it: its typed return is exact, and returning it from the frame ends
	// the call when the route called the frame. Under a modifier the body is a subroutine of the modifier's
	// link, which would go on after it (and run it again at a second `_`): the route is kept and the halt
	// answers as it (AssemblyBuilder::handleReturn).
	plan.program |= plan.bare || plan.entries.size() != 1 || plan.entries.front().second != function;
	if (!plan.program && function->modifiers().empty()) plan.entries.clear();
	return plan;
}

} // anonymous namespace

std::vector<std::shared_ptr<awst::Statement>> SolInlineAssembly::toAwst()
{
	Logger::instance().debug("translating inline assembly block", m_loc);
	auto const& prepared = *m_blk.typeMapper().analysis().preparedAssemblies.at(m_node.id());

	std::string contextName = m_blk.builderCtx().contractName
		+ "_host_" + std::to_string(m_blk.builderCtx().currentContract.id())
		+ "_" + std::to_string(m_blk.fn.callableId)
		+ "_asm_" + std::to_string(m_node.id())
		// One solc body can be lowered as a method of the contract that calls it, a
		// deployable library's own, or a specialized/modified body. Each emission owns its Yul helpers.
		+ awst::NameGen::name("_emit_", "SolInlineAssembly.emit");

	// A library frame's memory is its caller's here, not empty with the free memory pointer at 0x80: assembly
	// that touches memory could give another result there, so it is refused whatever it does with the memory,
	// and linking gives the library memory of its own.
	if (touchesMemory(m_node))
		if (auto const libraries = frameLibraries(m_blk); !libraries.empty())
		{
			auto const& profile = m_blk.typeMapper().profile();
			// --link-library needs both options themselves: --self-calls also makes this program delegatable.
			std::string options = std::string(profile.delegatable ? "" : " --delegatable")
				+ (profile.delegateCalls ? "" : " --delegate-calls");
			for (auto const& library: libraries) options += " --link-library " + library;
			EvmFeaturePolicy::report(EvmFeature::LibraryFrameMemory, profile, m_loc,
				"Link the library, which then runs in its own application with memory of its own:" + options + ".");
		}

	AssemblyBindings bindings(m_blk, m_node);

	AssemblyBuilder asmTranslator(m_blk.typeMapper(), m_blk.sourceFile(), contextName,
		m_blk.scope.isInConstructor());
	if (prepared.facts.canTerminate)
	{
		auto plan = haltPlan(m_blk, m_loc);
		asmTranslator.setHaltPlan(plan.program, std::move(plan.entries), plan.bare, plan.libraryCall);
	}
	return asmTranslator.buildBlock(prepared, m_blk.fn, std::move(bindings));
}

} // namespace puyasol::builder
