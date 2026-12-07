"""A library member that names a type has no value: `M.L.S;` as a statement does nothing.

With `import "./lib.sol" as M;`, the statements `M.Shapes.Point;`, `M.Shapes.Kind;` and `M.Shapes.Width;` name a
struct, an enum and a user-defined value type of library `Shapes`. solc accepts them and they do nothing; the
compiler built their base `M.Shapes` as a value and stopped with "address(library)". The same types used as
values (a struct constructor, an enum member, wrap/unwrap, a library call) are compiled as before. Expected values
are solc 0.8.38's on py-evm, the same on both pipelines.
"""
import pytest

from framework.dual import dual_call

SOURCE = "puyasolRegression/contracts/module_type_members.sol"


@pytest.mark.parametrize("delegatable", [False, True], ids=["default", "delegatable"])
def test_a_type_member_statement_does_nothing(harness, via_ir, profile, delegatable):
    extra_args = ["--contract-abi", profile] + (["--delegatable", "--delegate-calls"] if delegatable else [])
    artifacts = harness.compile(SOURCE, via_yul_behavior=via_ir, extra_args=extra_args)
    app = harness.deploy(artifacts, "ModuleTypeMembers")
    assert dual_call(harness, app, profile, "statements()") == (7,)
    assert dual_call(harness, app, profile, "values()") == (2531,)
