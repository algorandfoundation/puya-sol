#pragma once

#include <map>
#include <set>

#include "awst/Node.h"
#include "builder/avm/BuildArtifacts.h"
#include "builder/analysis/CompilationSession.h"
#include "builder/program/ContractBuilder.h"
#include "builder/storage/StorageMapper.h"
#include "builder/types/TypeMapper.h"

#include <libsolidity/ast/AST.h>
#include <libsolidity/interface/CompilerStack.h>

#include <memory>
#include <string>
#include <vector>

namespace puyasol::builder
{

/// Top-level builder that drives the Solidity AST → AWST transformation.
/// Uses CompilerStack for parsing and type-checking, then visits all contracts.
class AWSTBuilder
{
public:
	BuildArtifacts const& artifacts() const { return m_session.artifacts; }

	/// Build AWST from the Solidity sources: a program for each contract the files named by `_sourceUnits`
	/// declare, and for what those need from the files they import (ProgramSelection.h).
	/// `_mainUnit`: the source unit of the first file given, which a location that names no source belongs to.
	/// `_sourceFiles`: the source unit of each file the reader resolved, by its path.
	/// Returns root nodes (contracts, subroutines) for JSON serialization.
	std::vector<std::shared_ptr<awst::RootNode>> build(
		solidity::frontend::CompilerStack& _compiler,
		std::string const& _mainUnit,
		std::set<std::string> const& _sourceUnits,
		std::map<std::string, uint64_t> const& _ensureBudget = {},
		std::map<std::string, std::string> const& _sourceFiles = {},
		TargetProfile _targetProfile = TargetProfile()
	);

private:
	CompilationSession m_session;
	std::unique_ptr<StorageMapper> m_storageMapper;

	/// The free and library functions built as methods of the contract of the program being built.
	std::vector<solidity::frontend::FunctionDefinition const*> m_hostBoundFunctions;

	// ── Build phases (executed in order from build()) ──
	void collectHostBoundFunctions(solidity::frontend::ContractDefinition const& _contract);

	std::vector<std::shared_ptr<awst::RootNode>> buildProgram(
		solidity::frontend::ContractDefinition const& contract,
		std::string const& sourceFile,
		std::map<std::string, uint64_t> const& ensureBudget, bool scopeHelpers, std::string const& variant = "");

};

} // namespace puyasol::builder
