#pragma once

#include "awst/Node.h"
#include "awst/WType.h"

#include <nlohmann/json.hpp>
#include <unordered_map>

namespace puyasol::awst
{

/// The JSON form of a type, as `puya --awst` reads it. Two types are the same type when they are of one
/// kind and have one form (structurallyEquivalent).
nlohmann::ordered_json serializeWType(WType const* _type);

/// Serializes AWST C++ nodes to JSON matching the format expected by `puya --awst`.
class AWSTSerializer
{
public:
	/// Serialize a list of root nodes to a JSON array.
	nlohmann::ordered_json serialize(std::vector<std::shared_ptr<awst::RootNode>> const& _roots);

	/// Serialize a single root node.
	nlohmann::ordered_json serializeRootNode(awst::RootNode const& _node);

	/// Serialize an expression.
	nlohmann::ordered_json serializeExpression(awst::Expression const& _expr);

	/// Serialize a statement.
	nlohmann::ordered_json serializeStatement(awst::Statement const& _stmt);

private:
	// Puya's JSON references keep shared expression DAGs linear on the wire.
	// Every public serialization entry starts an independent document, including
	// when an instance is reused or a previous serialization threw.
	std::unordered_map<awst::Expression const*, size_t> m_expressions;
	unsigned m_depth = 0;
	struct Document
	{
		AWSTSerializer& owner;
		explicit Document(AWSTSerializer& serializer): owner(serializer) { ++owner.m_depth; }
		~Document() { if (!--owner.m_depth) owner.m_expressions.clear(); }
	};

	template<class Callable>
	void serializeCallableFields(Callable const& callable, nlohmann::ordered_json& json);

	// Run inside the caller's document (expression ids keep counting).
	nlohmann::ordered_json serializeContract(awst::Contract const& _contract);
	nlohmann::ordered_json serializeLogicSignature(awst::LogicSignature const& _lsig);
	nlohmann::ordered_json serializeSubroutine(awst::Subroutine const& _sub);
	nlohmann::ordered_json serializeContractMethod(awst::ContractMethod const& _method);
	nlohmann::ordered_json serializeAppStorageDefinition(awst::AppStorageDefinition const& _def);
	/// `_node` is the node that holds `_arg` or `_exprs`: an unset one is reported against it.
	nlohmann::ordered_json serializeCallArg(awst::Expression const& _node, awst::CallArg const& _arg);
	nlohmann::ordered_json serializeBlock(awst::Block const& _block);
	nlohmann::ordered_json exprArray(awst::Expression const& _node,
		std::vector<std::shared_ptr<awst::Expression>> const& _exprs);

	/// Per-node arms of serializeExpression / serializeStatement: fill the
	/// node-specific fields of `_json`, which already carries the common head
	/// (_type, source_location and, for expressions, wtype). One overload per
	/// PUYASOL_AWST_*_NODES entry — the dispatch expands the same lists.
#define PUYASOL_AWST_DECLARE_SERIALIZE_FIELDS(Node) \
	void serializeFields(awst::Node const& _node, nlohmann::ordered_json& _json);
	PUYASOL_AWST_EXPRESSION_NODES(PUYASOL_AWST_DECLARE_SERIALIZE_FIELDS)
	PUYASOL_AWST_STATEMENT_NODES(PUYASOL_AWST_DECLARE_SERIALIZE_FIELDS)
#undef PUYASOL_AWST_DECLARE_SERIALIZE_FIELDS

	/// StateGet / StateExists / StateGetEx: their wtype is init=False in Puya
	/// (derived from field.wtype), so drop it and emit the field.
	void emitStateField(awst::Expression const& _field, nlohmann::ordered_json& _json);
};

} // namespace puyasol::awst
