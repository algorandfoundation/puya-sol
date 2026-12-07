"""Creation effects must not inherit unrelated deployed/overridden bodies."""

import json
import pytest
from framework.deploy import DeployError, lifecycle_routes
from framework.dual import compile_source, invoke


@pytest.mark.parametrize("via_ir", [True], ids=["via-ir"])
@pytest.mark.parametrize("profile", ["arc4", "evm"])
def test_creation_facts(harness, via_ir, profile):
    artifacts = harness.compile("puyasolRegression/contracts/creation_facts.sol",
                                via_yul_behavior=via_ir, extra_args=["--contract-abi", profile])
    cases = [("CreationRuntimeOnly", 3), ("CreationOverride", 7), ("CreationInheritedArg", 9),
             ("CreationModifier", 10), ("CreationMemoryOnly", 3), ("CreationNative", None)]
    for name, expected in cases:
        # Every constructor runs in __postInit: an ARC-4 method, or the EVM profile's route.
        if profile == "evm":
            assert "__postInit" in lifecycle_routes(artifacts.by_contract[name]["arc56"], name), name
        else:
            spec = json.loads(artifacts.by_contract[name]["arc56"].read_text())
            assert any(method["name"] == "__postInit" for method in spec["methods"]), name
        app = harness.deploy(artifacts, name, fund_wei=20_000_000, postinit_budget_pool=8)
        assert invoke(harness, app, profile, "value()", returns=["uint64"]) == (
            app.app_id if expected is None else expected,)
    # A self-call finds no code during construction (EVM: the empty return
    # data fails to decode), so the deployment reverts.
    with pytest.raises(DeployError, match="__postInit failed"):
        harness.deploy(artifacts, "CreationSelf", fund_wei=20_000_000, postinit_budget_pool=8)


# Creation work that is immutable initializers only: the contract's members, and whether creation waits for __postInit.
IMMUTABLE_CREATION = {
    "internal call": ("uint256 public immutable v = f(); function f() internal pure returns (uint256) { return 7; }", False),
    "creates a contract": ("Child public immutable child = new Child();", True),
    "external call": ("uint256 public immutable v = I(address(0x1234567890123456789012345678901234567890)).g();", True),
    "msg.sender": ("address public immutable owner = msg.sender;", True),
    "assembly in a callee": (
        "uint256 public immutable v = f(); function f() internal pure returns (uint256 r) { assembly { r := 7 } }", True),
    "reads slot state": ("uint256 public x; uint256 public immutable v = x + 1;", True),
    "reads an immutable": ("uint256 public immutable a = 5; uint256 public immutable b = a + 1;", False),
    "public library function reading msg.sender": ("address public immutable a = L.sender();", True),
    "public library function calling one with assembly": ("uint256 public immutable v = L.outer();", True),
    "pure public library function": ("uint256 public immutable v = L.triple(4);", False),
    "public library function named, not called": ("bytes4 public immutable s = L.sender.selector;", False),
}
CREATION_PRELUDE = """
interface I { function g() external view returns (uint256); }
contract Child { uint256 public n; }
library M { function inner() public pure returns (uint256 r) { assembly { r := 3 } } }
library L {
    function sender() public view returns (address) { return msg.sender; }
    function outer() public pure returns (uint256) { return M.inner() + 1; }
    function triple(uint256 x) public pure returns (uint256) { return x * 3; }
}
"""


def _defers(tmp_path, contracts, extra=()):
    result, roots, _ = compile_source(tmp_path, CREATION_PRELUDE + contracts, extra=extra)
    assert result.returncode == 0, result.stderr[-2000:]
    main = next(root for root in roots if root.get("_type") == "Contract" and root["name"] == "C")
    return any(method["member_name"] == "__postInit" for method in main["methods"])


@pytest.mark.parametrize("profile", ["arc4", "evm"])
@pytest.mark.parametrize("case", IMMUTABLE_CREATION)
def test_immutable_initializers_decide_whether_creation_waits(tmp_path, case, profile):
    members, defers = IMMUTABLE_CREATION[case]
    extra = ("--contract-abi", profile)
    assert _defers(tmp_path, "contract C { " + members + " }", extra) == defers
    # A constructor always waits, whatever the initializers do.
    assert _defers(tmp_path, "contract C { " + members + " constructor() {} }", extra)
    # The initializer of a base counts as the contract's own.
    assert _defers(tmp_path, "contract B { " + members + " } contract C is B { uint256 public immutable z = 1; }", extra) == defers
