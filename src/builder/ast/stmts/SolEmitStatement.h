#pragma once

#include "builder/ast/SolStatement.h"

namespace puyasol::builder
{

/// emit Event(args...) → ARC-28 event log, or solc's log under --events evm.
class SolEmitStatement: public SolStatement
{
public:
	SolEmitStatement(BlockContext& _blk, solidity::frontend::EmitStatement const& _node, awst::SourceLocation _loc)
		: SolStatement(_blk, std::move(_loc)), m_node(_node) {}
	std::vector<std::shared_ptr<awst::Statement>> toAwst() override;
private:
	/// One AVM log: topic0 (unless anonymous), the indexed topics, then the
	/// ABI encoding of the other parameters (the Yul log0-4 layout).
	std::shared_ptr<awst::Expression> evmLog(solidity::frontend::EventDefinition const& _event);
	/// An indexed parameter's 32-byte topic, as solc computes it.
	std::shared_ptr<awst::Expression> evmTopic(solidity::frontend::VariableDeclaration const& _parameter,
		std::shared_ptr<awst::Expression> _value);

	solidity::frontend::EmitStatement const& m_node;
};

} // namespace puyasol::builder
