#pragma once

#include <functional>
#include <map>
#include <vector>
#include <libsolutil/Numeric.h>
#include <optional>
#include <set>
#include <string>

#include "builder/analysis/ProgramSelection.h"
#include "builder/solc/SourceAnalysis.h"
#include "builder/solc/SourceLocConvert.h"
#include "builder/avm/BuildArtifacts.h"
#include "builder/types/TargetProfile.h"
#include "builder/types/TypeMapper.h"
#include "builder/calls/FunctionPointerBuilder.h"
#include "awst/NameGen.h"

#include <libsolidity/interface/CompilerStack.h>

namespace puyasol::builder
{

/// Owns all state whose lifetime is one compiler invocation. The object itself
/// is stable inside AWSTBuilder so services can safely retain references to its
/// profile and analysis values while those values are refreshed between runs.
class CompilationSession
{
public:
	CompilationSession(): typeMapper(m_analysis, m_program, m_profile, sourceMap, artifacts) {}
	CompilationSession(CompilationSession const&) = delete;
	CompilationSession(CompilationSession&&) = delete;
	CompilationSession& operator=(CompilationSession const&) = delete;
	CompilationSession& operator=(CompilationSession&&) = delete;

	/// `_sourceFiles`: the source unit of each file the reader resolved, by its path. `_sourceUnits`: the source units of
	/// the files given to the compiler, whose contracts are built; those of the files they import are built when
	/// one of these needs them (ProgramSelection.h).
	void begin(
		solidity::frontend::CompilerStack& _compiler,
		std::map<std::string, std::string> const& _sourceFiles,
		std::set<std::string> const& _sourceUnits,
		TargetProfile _profile);
	/// Each emitted application owns its memory decisions and generated helpers. `_runtimeProgram`: the
	/// contract's runtime-only program, built after its full program, whose stored function-pointer ids it keeps.
	void beginProgram(solidity::frontend::ContractDefinition const& contract, bool _runtimeProgram = false);

	/// The options as asked for: written by begin, the same for every program. What they make of the program
	/// being built (its role, whether it is delegatable, ...) is in its plan.
	TargetProfile const& profile() const { return m_profile; }
	/// Facts about the compiled sources: written by begin, only read afterwards.
	SourceAnalysis const& analysis() const { return m_analysis; }
	/// Which contracts of the sources become programs: decided by begin.
	ProgramSelection const& selection() const { return m_selection; }
	/// What the program being built is built from, and what the options make of it: replaced by beginProgram.
	ProgramPlan const& program() const { return m_program; }

	SourceMap sourceMap;
	BuildArtifacts artifacts;
	TypeMapper typeMapper;
	FunctionPointerRegistry functionPointers;

private:
	/// What one program owns is replaced as a whole, never cleared field by field: generated names, artifacts,
	/// the function-pointer registry and the types mapped for it.
	void replaceProgramState();

	/// beginProgram, in order. The plan of `contract`'s program: its role and what the options make of it.
	void planProgram(solidity::frontend::ContractDefinition const& contract, bool _runtimeProgram);
	/// What the program's callables and native intrinsics do to memory. True when one of them observes the arena
	/// whatever a Yul block proves.
	bool collectCallableFacts();
	void reportPackedAddresses(solidity::frontend::ContractDefinition const& contract);
	/// What the program's assembly blocks do to memory and storage, with the --storage-hash checks. Sets
	/// `rawObserver` when a block forges a memory pointer.
	void collectAssemblyFacts(solidity::frontend::ContractDefinition const& contract, bool& rawObserver);
	/// The memory effects closed over the call graph, and the result initializers no one can observe.
	void closeMemoryEffects(solidity::frontend::ContractDefinition const& contract, bool _runtimeProgram);
	/// The memory analysis, run again without promotion when it cannot follow a reference; its debug report.
	void planMemoryRepresentation(solidity::frontend::ContractDefinition const& contract);
	/// `callable` is the program itself (0) or a callable it reaches.
	bool programReaches(int64_t callable) const
	{
		return callable == 0 || m_program.reachableCallableIds.contains(callable);
	}

	TargetProfile m_profile;
	SourceAnalysis m_analysis;
	ProgramSelection m_selection;
	ProgramPlan m_program;
};

} // namespace puyasol::builder
