#pragma once

#include "awst/WType.h"
#include "builder/types/TargetProfile.h"
#include "builder/types/ReturnWirePlan.h"
#include "builder/types/CallBoundaryPlan.h"

#include "builder/solc/SolcFwd.h"

#include <map>
#include <memory>
#include <set>
#include <string>
#include <type_traits>
#include <unordered_map>
#include <vector>

namespace puyasol::awst { struct TupleExpression; }

namespace puyasol::builder
{

struct SourceAnalysis;
struct ProgramPlan;
class SourceMap;
struct BuildArtifacts;

/// Maps Solidity types to AWST WTypes.
class TypeMapper
{
public:
	TypeMapper(
		SourceAnalysis const& _analysis,
		ProgramPlan const& _program,
		TargetProfile const& _profile,
		SourceMap const& _sourceMap,
		BuildArtifacts& _artifacts)
		: m_analysis(_analysis), m_program(_program), m_profile(_profile), m_sourceMap(_sourceMap),
		  m_artifacts(_artifacts)
	{}

	/// Facts about the compiled sources.
	SourceAnalysis const& analysis() const { return m_analysis; }
	/// What is decided for the program being built.
	ProgramPlan const& program() const { return m_program; }
	/// The options as asked for, the same for every program (what they make of this one is in program()).
	TargetProfile const& profile() const { return m_profile; }
	/// The scratch layout of the program being built: the memory pages asked for, and the memory-size slot when its
	/// Yul reads `msize()` (ProgramPlan::yulReadsMemorySize).
	ScratchLayout scratchLayout() const;
	SourceMap const& sourceMap() const { return m_sourceMap; }
	BuildArtifacts& artifacts() const { return m_artifacts; }

	/// Map a Solidity type to an AWST WType. Never null: a null type maps to
	/// void, and an unsupported one is reported as an error and maps to bytes.
	awst::WType const* map(solidity::frontend::Type const* _solType);

	/// A logical storage declaration/address need not have a materializable
	/// whole-value representation. Return nullptr on target capacity overflow;
	/// value consumers must still use map() and retain its explicit diagnostic.
	awst::WType const* tryMapStorageRepresentation(solidity::frontend::Type const* _solType);

	/// The carrier of a local, parameter or return of `_solType`: a storage
	/// reference is its slot handle, like a state variable's address, whatever
	/// the size of the referenced type; any other type is map().
	awst::WType const* mapCarrier(solidity::frontend::Type const* _solType);
	awst::WType const* mapCarrier(solidity::frontend::VariableDeclaration const& _variable);

	/// Native, internal-call, and ABI return forms from one resolved solc declaration.
	FunctionReturnPlan const& functionReturnPlan(
		solidity::frontend::FunctionDefinition const& _function);
	CallBoundaryPlan const& callBoundaryPlan(solidity::frontend::FunctionDefinition const& _function);

	/// Full struct value, or an explicitly finite recursive-array projection.
	/// Projections never enter the full Solidity/ARC4 type caches.
	awst::WType const* mapStruct(
		solidity::frontend::StructType const* _structType, bool _projection = false);

	/// Solc aggregate facts behind a mapped value/projection. Invocation-local;
	/// used to recover logical member offsets and array bounds through aliases.
	solidity::frontend::Type const* solcAggregateFor(awst::WType const* _type) const
	{
		auto it = m_aggregateSources.find(_type);
		return it == m_aggregateSources.end() ? nullptr : it->second;
	}

	/// Map a raw WType to its ARC4 equivalent for storage encoding.
	/// Types already in ARC4 form pass through unchanged.
	awst::WType const* mapToARC4Type(awst::WType const* _type);

	/// Map a Solidity type directly to ARC4, preserving signedness.
	/// Use this for method signatures where int256 vs uint256 matters.
	awst::WType const* mapSolTypeToARC4(solidity::frontend::Type const* _solType);

	/// A TupleExpression of `_items`, typed by their wtypes.
	std::shared_ptr<awst::TupleExpression> makeTuple(
		std::vector<std::shared_ptr<awst::Expression>> _items, awst::SourceLocation const& _loc);

	/// Create and register a new owned type. A sized bytes[N] is one instance per width, so two
	/// mapped types of the same width (bytesN, external function pointers of any type) compare equal.
	template <typename T, typename... Args>
	T const* createType(Args&&... _args)
	{
		auto ptr = std::make_unique<T>(std::forward<Args>(_args)...);
		if constexpr (std::is_same_v<T, awst::BytesWType>)
			if (auto const length = ptr->length())
				if (auto const [slot, fresh] = m_bytesTypes.try_emplace(*length, ptr.get()); !fresh)
					return slot->second;
		auto* raw = ptr.get();
		m_ownedTypes->push_back(std::move(ptr));
		return raw;
	}

	std::shared_ptr<awst::WTypeArena const> typeArena() const { return m_ownedTypes; }

private:
	awst::WType const* mapArray(solidity::frontend::Type const* _type, bool _projection = false);

	SourceAnalysis const& m_analysis;
	ProgramPlan const& m_program;
	TargetProfile const& m_profile;
	SourceMap const& m_sourceMap;
	BuildArtifacts& m_artifacts;
	std::map<int64_t, FunctionReturnPlan> m_returnPlans;
	std::map<int64_t, CallBoundaryPlan> m_callPlans;

	/// Owns all dynamically-created WTypes.
	std::shared_ptr<awst::WTypeArena> m_ownedTypes = std::make_shared<awst::WTypeArena>();

	/// Solc's canonical identifier after value-representation normalization:
	/// arrays/structs (including tuple components) share across locations and
	/// pointer/ref forms; callable signatures retain their parameter locations.
	/// Nominal identity comes from solc, not source spelling or Type pointers.
	/// These invocation-local keys must never be used as persisted storage keys.
	std::unordered_map<std::string, awst::WType const*>
		m_solTypeCache;
	/// Separate nominal solc IDs for full values and finite projections.
	std::map<int64_t, awst::WType const*> m_structTypes, m_structProjections;
	std::unordered_map<awst::WType const*, solidity::frontend::Type const*> m_aggregateSources;

	/// Session-local interning for the two ARC4 conversion entry points.
	/// Input WType and solc Type objects are stable for the compiler session.
	std::unordered_map<awst::WType const*, awst::WType const*> m_arc4Cache;
	std::unordered_map<solidity::frontend::Type const*, awst::WType const*>
		m_solArc4Cache;
	awst::WType const* m_arc4ByteType = nullptr;
	std::map<int, awst::BytesWType const*> m_bytesTypes;

};

} // namespace puyasol::builder
