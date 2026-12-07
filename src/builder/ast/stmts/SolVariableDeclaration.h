#pragma once

#include "builder/ast/SolStatement.h"

namespace puyasol::builder
{

/// Binds a local that memory analysis keeps as a pointer: a uint64 `_value` is its pointer, any other value is
/// written to memory first. False when the local is not a pointer.
bool bindMemoryValue(BlockContext& _blk, solidity::frontend::VariableDeclaration const& _decl,
	std::shared_ptr<awst::Expression> _value, awst::SourceLocation const& _loc,
	std::vector<std::shared_ptr<awst::Statement>>& _out);

/// Variable declaration: type name = expr; or (type1 a, type2 b) = expr;
/// Handles initializers, calldata/storage/memory reference bindings, and
/// tuple destructuring.
class SolVariableDeclaration: public SolStatement
{
public:
	SolVariableDeclaration(BlockContext& _blk, solidity::frontend::VariableDeclarationStatement const& _node, awst::SourceLocation _loc)
		: SolStatement(_blk, std::move(_loc)), m_node(_node) {}
	std::vector<std::shared_ptr<awst::Statement>> toAwst() override;

private:
	// ── toAwst binding rungs (SolVariableDeclaration.cpp) ───────────────
	bool tryCalldataReferenceBinding(
		solidity::frontend::VariableDeclaration const& decl,
		solidity::frontend::Expression const* initialValue,
		std::vector<std::shared_ptr<awst::Statement>>& result);
	bool tryStorageLocalPointer(
		solidity::frontend::VariableDeclaration const& decl,
		solidity::frontend::Expression const* initialValue,
		std::vector<std::shared_ptr<awst::Statement>>& result);
	std::shared_ptr<awst::Expression> buildInitValue(
		solidity::frontend::VariableDeclaration const& decl,
		solidity::frontend::Expression const* initialValue,
		awst::WType const*& type);
	std::shared_ptr<awst::Expression> convertInitValue(
		solidity::frontend::VariableDeclaration const& decl,
		std::shared_ptr<awst::Expression> value,
		solidity::frontend::Type const* sourceType, awst::WType const* type);
	void bindValue(
		solidity::frontend::VariableDeclaration const& decl,
		std::shared_ptr<awst::Expression> value, awst::WType const* type,
		std::vector<std::shared_ptr<awst::Statement>>& result);
	void buildTupleDestructuring(
		solidity::frontend::Expression const* initialValue,
		std::vector<std::shared_ptr<awst::Statement>>& result);

	solidity::frontend::VariableDeclarationStatement const& m_node;
};

} // namespace puyasol::builder
