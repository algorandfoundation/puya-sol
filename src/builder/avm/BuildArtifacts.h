#pragma once
#include <libsolutil/Common.h>

#include "awst/Node.h"

#include <array>
#include <cstdint>
#include <functional>
#include <memory>
#include <map>
#include <optional>
#include <set>
#include <string>
#include <stdexcept>
#include <utility>
#include <vector>

namespace solidity::frontend
{
class Type;
class ContractDefinition;
class FunctionDefinition;
}

namespace puyasol::builder
{

/// Generated roots accumulated while translating nested constructs.
struct BuildArtifacts
{
	/// Element shape of a dynamic-array storage codec instance: size, arc4 width, per slot, lanes, bit-packed.
	using DynArrayShape = std::array<unsigned, 5>;
	std::vector<std::shared_ptr<awst::Subroutine>> pendingYulSubroutines;
	/// Scratch-memory and byte-buffer primitives shared within one program.
	std::map<std::string, std::shared_ptr<awst::Subroutine>> bufferSubroutines;
	/// First-seen ordinal per wtype instance: a deterministic stand-in for its address in helper keys.
	std::map<awst::WType const*, size_t> wtypeOrdinals;
	std::string wtypeKey(awst::WType const* _wtype)
	{
		return std::to_string(wtypeOrdinals.try_emplace(_wtype, wtypeOrdinals.size()).first->second);
	}
	/// RECURSIVE struct types (S{S[] x}) cannot inline
	/// their delete — clearing recurses through a per-type runtime subroutine
	/// instead. Canonical type identifier -> program-local SubroutineID target;
	/// entries whose bodies are not yet synthesized sit in the pending queue
	/// (drained by EvmSlotLowering into pendingYulSubroutines).
	std::map<std::string, std::string> evmClearSubs;
	/// A queued body: `keepPadding` is the legacy `delete` form, whose packed
	/// words keep the bytes no member owns.
	struct PendingClearSub
	{
		std::string name;
		solidity::frontend::Type const* type;
		bool keepPadding;
	};
	std::vector<PendingClearSub> pendingEvmClearSubs;
	/// The contracts the program creates, by artifact name (SourceAnalysis::artifactName).
	std::set<std::string> childContracts;
	/// Where the program being built first creates each contract, and the public library function that holds the
	/// creation when that function is compiled into its caller (empty otherwise).
	struct CreationSite { awst::SourceLocation location; std::string libraryFunction; };
	std::map<std::string, CreationSite> creationSites;
	/// EVM profile: per contract, each lifecycle route's signature and keccak
	/// selector (deploy tooling reads them from the artifact manifest), and
	/// whether the call must be an UpdateApplication: a creation program's
	/// routes install the runtime program (--creation-runtime-separation).
	struct LifecycleRoute { std::string signature; std::vector<uint8_t> selector; bool update = false; };
	std::map<std::string, std::map<std::string, LifecycleRoute>> lifecycleRoutes;
	/// EVM profile: the contracts whose programs route Solidity's ABI, by artifact name. solc's JSON ABI of each
	/// describes its calls (--output-evm-abi).
	std::map<std::string, solidity::frontend::ContractDefinition const*> evmAbiContracts;
	/// --delegatable `address(L)` links: TMPL_LIB_<L> template variables.
	std::set<std::string> linkedLibraries;

	/// The leaf helpers of a contract's entry, in the order they are attached.
	enum class EntryLeaf { NonPayable, Word, Offset, Address, Head };
	/// What the bodies lowered for a contract need from its program, and what they add to it.
	struct ContractEmission
	{
		std::set<int> scratchSlots;
		/// --delegatable: ExecutionContext::DelegateNeed bits its copies use.
		unsigned delegateNeeds = 0;
		/// Element shapes (size, arc4 width, per slot, lanes, bit-packed) the
		/// dynamic-array storage codec is instantiated for.
		std::set<DynArrayShape> dynArrayShapes;
		/// Words per element of the dynamic arrays of whole-word elements written as one value: the word store
		/// (EvmSlotCodec::emitWordArrayStore) is instantiated for each.
		std::set<unsigned> wordArrayStores;
		/// The same for such arrays read into one value (EvmSlotCodec::emitWordArrayLoad).
		std::set<unsigned> wordArrayLoads;
		std::set<std::string> boxProvisionedChildren;
		/// The contract's location: a helper made for the whole contract carries it.
		awst::SourceLocation location;
		/// Contract-scoped helper methods by key (contractHelper); attached once routers are built.
		struct Helper { std::string name; awst::WType const* returnType; };
		std::map<std::string, Helper> helpers;
		std::vector<awst::ContractMethod> pendingHelpers;
		/// The entry leaves in use: attached ahead of the methods the routers add.
		std::map<EntryLeaf, awst::ContractMethod> pendingLeaves;
	};
	/// Stack-owned emission state; recursive/nested builds restore their host.
	class ContractScope
	{
	public:
		explicit ContractScope(BuildArtifacts& owner): m_scope(owner.m_contract, &m_value) {}
		ContractScope(ContractScope const&) = delete;
		ContractScope& operator=(ContractScope const&) = delete;
	private:
		ContractEmission m_value;
		solidity::ScopedSaveAndRestore<ContractEmission*> m_scope;
	};
	ContractEmission& contract()
	{
		if (!m_contract) throw std::logic_error("Contract emission requested outside a contract build");
		return *m_contract;
	}
	bool needsRipemd160 = false;
	/// Every element shape a call of a dynamic-array storage codec instance was made for in the program
	/// (EvmSlotCodec::selectDynArrayCodec finds the instances by these).
	std::set<DynArrayShape> dynArrayCodecShapes;
	/// Program-wide warnings already given (one per program, not per site).
	std::set<std::string> warnedOnce;
	struct ContractScratchUses
	{
		std::shared_ptr<awst::Contract> contract;
		std::set<int> slots;
		/// Entry initialization, inserted only if the program uses the region.
		std::vector<std::shared_ptr<awst::Statement>> memoryInit;
	};
	/// The slots each built contract uses: reserved once the passes over the program have run.
	std::vector<ContractScratchUses> pendingScratchReservations;
	void noteScratchUse(int slot) { contract().scratchSlots.insert(slot); }
	void noteDelegateNeed(unsigned need) { contract().delegateNeeds |= need; }
	void noteDynArrayShape(DynArrayShape const& shape)
	{
		contract().dynArrayShapes.insert(shape);
		dynArrayCodecShapes.insert(shape);
	}
	void noteWordArrayStore(unsigned wordsPerElement) { contract().wordArrayStores.insert(wordsPerElement); }
	void noteWordArrayLoad(unsigned wordsPerElement) { contract().wordArrayLoads.insert(wordsPerElement); }

	void clear()
	{
		if (m_contract) throw std::logic_error("Cannot reset artifacts during a contract build");
		*this = {};
	}

private:
	ContractEmission* m_contract = nullptr;
};

/// The program's shared helper subroutine for `_key`, returning its id. On
/// first use it is created with `_id()`, registered BEFORE `_fill` builds its
/// body (so a recursive helper can call itself) and outlined unless
/// `_outline` is false (puya would inline it into every caller).
inline std::string outlinedHelper(BuildArtifacts& _arts, std::string const& _key,
	std::function<std::string()> const& _id, std::vector<awst::SubroutineArgument> _args,
	awst::WType const* _returnType, bool _pure, awst::SourceLocation const& _loc,
	std::function<void(awst::Block&)> const& _fill, bool _outline = true)
{
	auto [entry, fresh] = _arts.bufferSubroutines.try_emplace(_key);
	if (fresh)
	{
		auto id = _id();
		auto sub = awst::makeSubroutine(id, id, std::move(_args), _returnType, awst::makeBlock(_loc), _pure, _loc);
		if (_outline) sub->inlineOpt = false;
		entry->second = sub;
		_fill(*sub->body);
	}
	return entry->second->id;
}

/// The current contract's helper method for `_key` (router helpers read
/// ApplicationArgs), created on first use like outlinedHelper and queued in
/// pendingHelpers. Its return type is the first requester's: layout-shared
/// helpers are recast by the caller. An entry leaf (`_leaf`) is queued by its
/// place instead, so the leaves stand in one order whichever is asked for first.
inline BuildArtifacts::ContractEmission::Helper const& contractHelper(BuildArtifacts& _arts, std::string const& _key,
	std::function<std::string()> const& _name, std::vector<awst::SubroutineArgument> _args,
	awst::WType const* _returnType, awst::SourceLocation const& _loc, std::function<void(awst::Block&)> const& _fill,
	std::optional<BuildArtifacts::EntryLeaf> _leaf = std::nullopt)
{
	auto& contract = _arts.contract();
	auto [entry, fresh] = contract.helpers.try_emplace(_key);
	if (fresh)
	{
		entry->second = {_name(), _returnType};
		auto method = awst::ContractMethod("", entry->second.name, _returnType, std::move(_args), _loc);
		_fill(*method.body);
		if (_leaf) contract.pendingLeaves.emplace(*_leaf, std::move(method));
		else contract.pendingHelpers.push_back(std::move(method));
	}
	return entry->second;
}

} // namespace puyasol::builder
