#pragma once
/// @file NodeOrder.h
/// Sets and maps keyed by solc AST nodes, ordered by node id: the order of the source, the same in every build. A set
/// or map ordered by the pointer itself visits the nodes in the order of their heap addresses
/// (framework/test_node_keyed_containers.py refuses one).

#include <map>
#include <set>

namespace puyasol::builder
{

/// Compares two nodes of one kind by id. Instantiated where the node type is complete.
struct ByNodeId
{
	template <class Node>
	bool operator()(Node const* _lhs, Node const* _rhs) const { return _lhs->id() < _rhs->id(); }
};

template <class Node>
using NodeSet = std::set<Node const*, ByNodeId>;

template <class Node, class Value>
using NodeMap = std::map<Node const*, Value, ByNodeId>;

} // namespace puyasol::builder
