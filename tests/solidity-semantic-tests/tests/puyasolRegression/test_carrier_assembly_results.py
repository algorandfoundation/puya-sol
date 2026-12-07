"""A function whose body is a private carrier, the method its ABI entry decodes, checks and forwards to, returns the
named results its assembly writes: under ARC-4 a non-payable public function, under both profiles one that reads
calldata in assembly. The entry must not read those results: it never assigns them. An unassigned local is given a
value of the other AVM type by the backend, so a use that stays (an enum result's range check) fails every call.
Expected values: solc 0.8.38 (1835d247) on py-evm, the same under legacy and via-IR."""

import pytest

from framework.dual import awst_nodes, compile_app, invoke

WORDS = (0, 1, 2, 3, 255, 256, 300, 2**64, 2**256 - 1)
# internally(word) for a word solc converts to E: one(word) * 1000 + two(word) * 100 + 10 + oneMod(word) + small(word).
INTERNALLY = {0: 10, 1: 1112, 2: 2214}


def unassigned_reads(method):
    """The locals `method` reads that no argument names and no assignment of it sets."""
    def targets(node):
        if node.get("_type") == "VarExpression":
            yield node["name"]
        elif node.get("_type") == "TupleExpression":
            for item in node["items"]:
                yield from targets(item)

    assigned = {argument["name"] for argument in method["args"]}
    for node in awst_nodes(method["body"]):
        if node.get("_type") in ("AssignmentStatement", "AssignmentExpression"):
            assigned.update(targets(node["target"]))
    return {node["name"] for node in awst_nodes(method["body"]) if node.get("_type") == "VarExpression"} - assigned


@pytest.mark.parametrize("via_ir", [False, True], ids=["legacy", "via-ir"])
@pytest.mark.parametrize("profile", ["arc4", "evm"])
def test_carrier_assembly_results(harness, via_ir, profile):
    artifacts = compile_app(harness, "carrier_assembly_results", via_ir, profile)
    (contract,) = [root for root in harness.awst(artifacts) if root.get("name") == "CarrierAssemblyResults"]
    assert {method["member_name"]: unassigned_reads(method) for method in contract["methods"]
            if unassigned_reads(method)} == {}
    app = harness.deploy(artifacts, "CarrierAssemblyResults")
    for word in WORDS:
        # solc panics (0x21) on a word that is not a member of E: three members.
        valid = word < 3
        for signature, returns, expected in (
            ("one(uint256)", ["uint8"], (word,)),
            ("two(uint256)", ["uint8", "uint256"], (word, 1)),
            ("oneMod(uint256)", ["uint8"], (word,)),
            ("fromCalldata(uint256)", ["uint8"], (word,)),
            ("internally(uint256)", ["uint256"], (INTERNALLY.get(word),)),
        ):
            result = invoke(harness, app, profile, signature, [word], returns, reverts=not valid)
            if valid:
                assert result == expected, (signature, word)
        # A uint8 result keeps the low byte of the word.
        assert invoke(harness, app, profile, "small(uint256)", [word], ["uint8"]) == (word & 255,), word
