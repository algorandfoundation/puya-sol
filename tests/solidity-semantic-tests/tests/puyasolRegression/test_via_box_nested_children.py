"""--child-programs-via-box with a child that creates a child of its own: the parent reads the child's program from its
box (provisioned by the deployer); the child embeds the grandchild's program, because only the child's
creator could fill the child's boxes. Expected value: solc 0.8.38 (1835d247) on py-evm, run(5) = 5 * 3 + 1 = 16 under
legacy and via-IR. The parent funds the child for the grandchild its code creates (Costs the escrow pays)."""
import json
from pathlib import Path

from framework import as_int

FIXTURE = "puyasolRegression/contracts/via_box_nested_children.sol"


def test_only_the_parents_children_are_read_from_boxes(harness):
    compiled = harness.compile(FIXTURE, extra_args=["--child-programs-via-box"])
    out = Path(compiled.by_contract["NestedParent"]["approval_teal"]).parent
    manifest = json.loads((out / "artifact-manifest.json").read_text())
    assert manifest["childPrograms"] == ["NestedChild"], manifest["childPrograms"]


def test_a_child_creates_a_child_of_its_own(harness):
    app = harness.deploy(harness.compile(FIXTURE, extra_args=["--child-programs-via-box"]), "NestedParent")
    assert as_int(harness.call(app, "run(uint256)", 5).abi_return) == 16
