"""The getter of a public constant runs the statements of the constant's initializer.

`bytes32 public constant H = keccak256(abi.encode(A, B))`: the getter returns the initializer's value, and an
initializer that is no single expression on the AVM (an encoding into memory, the operand of a hash, a
concatenation) first runs statements that set what the value reads. The getter was built without them: it read a
variable nothing in it assigned, and the statements ran in the next getter that was built instead, the one of a
storage variable. A constant read inside a function was not affected.

Expected values are solc 0.8.38's on py-evm, the same under both pipelines.
"""
import pytest

from framework.dual import awst_expanded, awst_nodes, compile_app, invoke

SOURCE = "public_constant_getter"
PACKED = b"transferFrom(address,address,uint256)abc"
GETTERS = (  # getter, ABI type, value
    ("viaSignature", "bytes", bytes.fromhex("23b872dd") + (32).to_bytes(32, "big") + (3).to_bytes(32, "big")
     + b"abc".ljust(32, b"\0")),
    ("viaPacked", "bytes", PACKED),
    ("hashOfPacked", "bytes32", bytes.fromhex("8ab64c8fbc495c8093e3292e10d7256d5dda0f6867e39b34503fddc753742348")),
    ("hashOfWords", "bytes32", bytes.fromhex("cd461c43755236d4c444f3bc5fa558d4ae22277282285bec3b7bc88073db0792")),
    ("hashOfLiterals", "bytes32", bytes.fromhex("67fad3bfa1e0321bd021ca805ce14876e50acac8ca8532eda8cbf924da565160")),
    ("hashOfBytes", "bytes32", bytes.fromhex("4e03657aea45a94fc7d47ba826c8d667c0d1e6e33a64a036ec44f58fa12d6c45")),
    ("joined", "string", "ab"),
    ("concatenated", "string", "abc-abc"),
    ("hashOfLiteral", "bytes32", bytes.fromhex("4e03657aea45a94fc7d47ba826c8d667c0d1e6e33a64a036ec44f58fa12d6c45")),
    ("stored", "uint256", 5),
)


@pytest.mark.parametrize(("getter", "kind", "value"), GETTERS, ids=[getter for getter, _, _ in GETTERS])
def test_public_constant_getter_returns_the_constant(harness, via_ir, profile, getter, kind, value):
    app = harness.deploy(compile_app(harness, SOURCE, via_ir, profile), "PublicConstantGetter")
    assert invoke(harness, app, profile, getter + "()", (), (kind,)) == (value,)


def unassigned_reads(method):
    """The variables a method reads that neither are its arguments nor are assigned in it."""
    assigned, read = {argument["name"] for argument in method["args"]}, set()
    for node in awst_nodes(method["body"]):
        if node.get("_type") in ("AssignmentStatement", "AssignmentExpression"):
            assigned |= {target["name"] for target in awst_nodes(node["target"])
                         if target.get("_type") == "VarExpression"}
        elif node.get("_type") == "VarExpression":
            read.add(node["name"])
    return read - assigned


def test_public_constant_getter_holds_the_statements_of_its_initializer(harness, via_ir, profile):
    compile_app(harness, SOURCE, via_ir, profile)
    roots = awst_expanded(harness.awst())
    contract = next(root for root in roots
                    if root.get("_type") == "Contract" and root["name"] == "PublicConstantGetter")
    methods = {method["member_name"]: method for method in contract["methods"]}
    for getter, _, _ in GETTERS:
        assert not unassigned_reads(methods[getter]), getter
    # The storage getter reads one slot: it runs none of the constants' encodings.
    called = {node["target"]["target"].split(".")[0] for node in awst_nodes(methods["stored"]["body"])
              if node.get("_type") == "SubroutineCallExpression" and node["target"].get("_type") == "SubroutineID"}
    assert not {name for name in called if name.startswith("__puyasol_memory_")}, called
