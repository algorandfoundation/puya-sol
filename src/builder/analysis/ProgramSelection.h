#pragma once

#include <set>
#include <string>
#include <vector>

#include <libsolidity/ast/ASTForward.h>

namespace puyasol::builder
{

struct SourceAnalysis;
struct TargetProfile;

/// Which contracts of the compiled sources become programs.
struct ProgramSelection
{
	/// The programs of the compile, in source order. Of what a source file given to the compiler declares: every
	/// concrete contract, and every library that has a public or external function and whose every such function
	/// can be called through the ABI (one that takes or returns a storage reference only under --delegatable,
	/// where the library runs as a delegate copy on its caller's storage). And from the files those import, what
	/// a selected program needs to run: a contract it creates (`new C`), a linked library it calls
	/// (--link-library), a library whose application a delegatable program names (`address(L)`).
	std::vector<solidity::frontend::ContractDefinition const*> programs;
	/// What could be a program and is not built: declared in an imported file and needed by no program. Code the
	/// AVM cannot run in one of these does not fail the compile.
	std::vector<solidity::frontend::ContractDefinition const*> unreached;
};

ProgramSelection selectPrograms(
	SourceAnalysis const& _analysis, TargetProfile const& _profile, std::set<std::string> const& _sourceUnits);

/// How the options have a contract take part in delegate calls: the same for each of its programs.
struct DelegateRoles
{
	/// Its runtime program is published for delegate copies: --delegatable, or --self-calls for a contract that
	/// calls itself.
	bool published = false;
	/// It makes delegate calls: --delegate-calls, or --self-calls for a contract that calls itself.
	bool delegateCalls = false;
	/// Either: the program's context can come from a call's envelope, and a library it names has an application.
	bool delegatable() const { return published || delegateCalls; }
};
DelegateRoles delegateRoles(SourceAnalysis const& _analysis, TargetProfile const& _profile,
	solidity::frontend::ContractDefinition const& _contract);

} // namespace puyasol::builder
