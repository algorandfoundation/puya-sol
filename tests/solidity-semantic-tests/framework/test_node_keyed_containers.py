"""Sets and maps keyed by solc AST nodes are NodeSet and NodeMap (src/builder/solc/NodeOrder.h), ordered by node id. A
std::set or std::map ordered by the pointer, or an unordered one hashed by it, visits the nodes in the order of their
heap addresses, which can differ between two builds of the same source."""

import re
from pathlib import Path

ROOT = Path(__file__).resolve().parents[3]
CONTAINER = re.compile(r"std::(?:unordered_)?(?:set|map|multiset|multimap)\s*<\s*(?:const\s+)?((?:\w+::)*)(\w+)"
                       r"\s*(?:const\s*)?\*")
# Qualifiers that name solc's frontend AST; awst:: and yul:: have node classes of the same names.
FRONTEND = {"", "solidity::frontend::", "frontend::", "sf::"}


def ast_node_classes():
    """ASTNode and every class of solc's AST.h that derives from it."""
    text = (ROOT / "solidity" / "libsolidity" / "ast" / "AST.h").read_text()
    bases = {name: set(re.findall(r"public\s+(\w+)", heads))
             for name, heads in re.findall(r"\bclass\s+(\w+)\s*(?:final\s*)?:\s*([^{;]*)\{", text)}
    nodes = {"ASTNode"}
    while True:
        more = {name for name, parents in bases.items() if parents & nodes} - nodes
        if not more:
            return nodes
        nodes |= more


def test_containers_keyed_by_ast_nodes_are_ordered_by_node_id():
    nodes = ast_node_classes()
    assert {"VariableDeclaration", "Expression", "ContractDefinition", "ModifierDefinition"} <= nodes
    builder = ROOT / "src" / "builder"
    found = []
    for path in sorted(builder.rglob("*")):
        if path.suffix not in (".h", ".cpp"):
            continue
        text = path.read_text()
        for match in CONTAINER.finditer(text):
            if match.group(1) in FRONTEND and match.group(2) in nodes:
                found.append(f"{path.relative_to(builder)}:{text.count(chr(10), 0, match.start()) + 1}")
    assert not found, "key these by node id with NodeSet or NodeMap (solc/NodeOrder.h): " + ", ".join(found)
