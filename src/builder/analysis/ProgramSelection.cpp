#include "builder/analysis/ProgramSelection.h"
#include "builder/solc/NodeOrder.h"

#include "Logger.h"
#include "builder/solc/SolcFacts.h"
#include "builder/solc/SourceAnalysis.h"
#include "builder/types/TargetProfile.h"

#include <libsolidity/ast/ASTVisitor.h>

namespace puyasol::builder
{

using namespace solidity::frontend;

namespace
{

/// Whether `_library` can be a program: it has an implemented public or external function, and every one of them
/// can be called through the ABI. A storage reference crosses a call as its slot, which names the caller's
/// storage only in a delegate copy that runs on it: `_slotParameters` (--delegatable) allows those.
/// `_warn`: say which function keeps the library from being a program.
bool isDeployableLibrary(ContractDefinition const& _library, bool _slotParameters, bool _warn)
{
	bool entry = false;
	for (auto const* f: _library.definedFunctions())
	{
		if (!f->isImplemented() || f->isConstructor()
			|| (f->visibility() != Visibility::Public && f->visibility() != Visibility::External))
			continue;
		entry = true;
		bool storageReference = false, noAbiType = false;
		for (auto const* parameters: {&f->parameters(), &f->returnParameters()})
			for (auto const& parameter: *parameters)
				if (parameter->referenceLocation() == VariableDeclaration::Location::Storage) storageReference = true;
				else if (!parameter->type()->interfaceType(false)) noAbiType = true;
		if (!noAbiType && (!storageReference || _slotParameters)) continue;
		if (_warn)
			Logger::instance().warning("library `" + _library.name() + "` (" + _library.sourceUnitName()
				+ ") is not built as a program: its function `" + f->name() + "` takes or returns "
				+ (noAbiType ? "a value of a type that has no ABI encoding"
					: "a storage reference, which crosses a call as a slot of the caller's storage; --delegatable "
						"builds the library to run as a delegate copy on that storage"));
		return false;
	}
	return entry;
}

/// The contracts and libraries whose programs the bodies of one program refer to.
struct ProgramReferenceScanner: ASTConstVisitor
{
	ProgramReferenceScanner(std::set<std::string> const& _linked, bool _libraryApplications)
		: linked(_linked), libraryApplications(_libraryApplications) {}
	std::set<std::string> const& linked;
	/// The program is delegatable: a library it names as a value is the library's application (SolIdentifier,
	/// SolConstantAccess). In any other program that expression is a compile error, which needs no program.
	bool const libraryApplications;
	/// By AST id: the order of selection, and of the warnings about libraries that are not built.
	NodeSet<ContractDefinition> found;
	/// Where a library is named and is not a value: the object of a member access (the scope of its member) and
	/// the argument of `type(...)`.
	NodeSet<Expression> scopes;

	bool visit(FunctionCall const& _call) override
	{
		auto const* callee = dynamic_cast<FunctionType const*>(_call.expression().annotation().type);
		if (callee && callee->kind() == FunctionType::Kind::MetaType)
			for (auto const& argument: _call.arguments()) scopes.insert(argument.get());
		return true;
	}

	bool visit(NewExpression const& _new) override
	{
		if (auto const* type = dynamic_cast<ContractType const*>(_new.typeName().annotation().type))
			found.insert(&type->contractDefinition());
		return true;
	}

	bool visit(MemberAccess const& _member) override
	{
		scopes.insert(&_member.expression());
		auto const* declaration = _member.annotation().referencedDeclaration;
		// A call to a linked library's public function runs in the library's program.
		if (auto const* function = dynamic_cast<FunctionDefinition const*>(declaration);
			function && SolcFacts::runsInLinkedLibrary(*function, linked))
			found.insert(function->annotation().contract);
		libraryValue(_member, declaration);
		return true;
	}

	bool visit(Identifier const& _identifier) override
	{
		libraryValue(_identifier, _identifier.annotation().referencedDeclaration);
		return true;
	}

	/// A library named as a value is its application (`address(L)`).
	void libraryValue(Expression const& _expression, Declaration const* _declaration)
	{
		auto const* library = dynamic_cast<ContractDefinition const*>(_declaration);
		if (libraryApplications && library && library->isLibrary() && !scopes.contains(&_expression))
			found.insert(library);
	}
};

} // namespace

DelegateRoles delegateRoles(SourceAnalysis const& _analysis, TargetProfile const& _profile,
	ContractDefinition const& _contract)
{
	// The AVM has no reentrant self-call: under --self-calls a contract that calls itself runs the call through a
	// delegate copy of its own program (DelegateCall.h), so it takes both roles. Without the option the build
	// refuses the contract (AWSTBuilder::build).
	bool const selfCalling = _profile.selfCalls && !_contract.isLibrary() && _analysis.contractSelfCalls(_contract.id());
	return {_profile.delegatable || selfCalling, _profile.delegateCalls || selfCalling};
}

ProgramSelection selectPrograms(
	SourceAnalysis const& _analysis, TargetProfile const& _profile, std::set<std::string> const& _sourceUnits)
{
	auto concrete = [](ContractDefinition const* _contract) {
		return !_contract->isInterface() && !_contract->abstract();
	};
	NodeSet<ContractDefinition> selected, refused;
	std::vector<ContractDefinition const*> pending;
	auto select = [&](ContractDefinition const* _contract) {
		if (!concrete(_contract) || selected.contains(_contract) || refused.contains(_contract)) return;
		if (_contract->isLibrary() && !isDeployableLibrary(*_contract, _profile.delegatable, /*_warn=*/true))
		{
			refused.insert(_contract);
			return;
		}
		selected.insert(_contract);
		pending.push_back(_contract);
	};
	for (auto const* contract: _analysis.contracts)
		if (_sourceUnits.contains(contract->sourceUnitName())) select(contract);
	while (!pending.empty())
	{
		auto const* program = pending.back();
		pending.pop_back();
		ProgramReferenceScanner scanner(_analysis.linkedLibraries,
			delegateRoles(_analysis, _profile, *program).delegatable());
		_analysis.forEachReachableBody(*program, [&](ASTNode const& _body, bool) { _body.accept(scanner); });
		for (auto const* needed: scanner.found) select(needed);
	}
	ProgramSelection result;
	for (auto const* contract: _analysis.contracts)
		if (selected.contains(contract)) result.programs.push_back(contract);
		else if (!_sourceUnits.contains(contract->sourceUnitName()) && concrete(contract)
			&& (!contract->isLibrary() || isDeployableLibrary(*contract, _profile.delegatable, /*_warn=*/false)))
			result.unreached.push_back(contract);
	return result;
}

} // namespace puyasol::builder
