#pragma once

#include <map>
#include "awst/Node.h"
#include "builder/types/TypeMapper.h"

#include <libsolidity/ast/ASTForward.h>
#include <liblangutil/SourceLocation.h>

#include <string>
#include <vector>

namespace puyasol::builder
{

/// Names the cells of immutables, the only state with a named cell (a global);
/// everything persistent lives in slot storage.
class StorageMapper
{
public:
	explicit StorageMapper(TypeMapper& _typeMapper): m_typeMapper(_typeMapper) {}

	/// Rebind for every contract. Inherited declarations
	/// can have different names/slots in different contracts of the same unit.
	void beginContract(solidity::frontend::ContractDefinition const& _contract, std::string const& _sourceFile);

	/// Create AppStorageDefinitions for a contract's state variables.
	std::vector<awst::AppStorageDefinition> mapStateVariables(
		solidity::frontend::ContractDefinition const& _contract,
		std::string const& _sourceFile
	);

	/// The global-state key of an immutable's named cell.
	std::string immutableKey(solidity::frontend::VariableDeclaration const& _var) const;

	/// Explicit value view of a global-state cell (promoted getter types).
	/// `_fromCodeApp`: an immutable read outside the constructor, which a
	/// --delegatable copy takes from the code app (EVM: from bytecode).
	std::shared_ptr<awst::Expression> createStateRead(
		std::string const& _varName,
		awst::WType const* _type,
		awst::SourceLocation const& _loc,
		bool _fromCodeApp = false
	);


private:
	std::map<int64_t, std::string> m_immutableKeys;

	TypeMapper& m_typeMapper;
};

} // namespace puyasol::builder
