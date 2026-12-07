"""Structs holding internal function pointers have no ABI form; solc asserts when asked whether one is dynamically
encoded, and puya-sol asked on two paths (an internal compiler error, "Solidity assertion failed"; the
full-compilation bench's OPVerifier and PowerPod): a memory struct assigned into a member of another, and inline
assembly in a function taking one. Expectations: Solidity's semantics (memory structs alias on assignment, the
pointer calls the function it holds)."""

import pytest

from framework.dual import compile_app, invoke


@pytest.mark.parametrize("via_ir", [False, True], ids=["legacy", "via-ir"])
@pytest.mark.parametrize("profile", ["arc4", "evm"])
def test_function_pointer_structs(harness, via_ir, profile):
    artifacts = compile_app(harness, "function_pointer_structs", via_ir, profile)
    app = harness.deploy(artifacts, "FunctionPointerStructs")
    returns = ["uint256", "uint256", "uint256"]
    assert invoke(harness, app, profile, "run(uint256,bool)", [5, False], returns) == (10, 9, 3)
    assert invoke(harness, app, profile, "run(uint256,bool)", [5, True], returns) == (15, 9, 3)
    assert invoke(harness, app, profile, "tagged(uint256)", [7]) == (7,)
    invoke(harness, app, profile, "setTotal(uint256)", [100], [])
    assert invoke(harness, app, profile, "tagged(uint256)", [7]) == (107,)
