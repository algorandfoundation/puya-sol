"""A host whose override hides a base function's only caller: reachability followed the AST reference to the base
declaration, so the host's program carried the dead callee, whose virtual call (resolved for the host) targets an
override nothing emitted (puya: "unable to resolve function reference InstanceMethodTarget(...)"; Wormhole NTT's
HubPortal in the full-compilation bench). Expectations: Solidity's virtual dispatch in both concrete contracts."""

import pytest

from framework.dual import compile_app, invoke


@pytest.mark.parametrize("via_ir", [False, True], ids=["legacy", "via-ir"])
@pytest.mark.parametrize("profile", ["arc4", "evm"])
def test_overridden_caller_reachability(harness, via_ir, profile):
    artifacts = compile_app(harness, "overridden_caller_reachability", via_ir, profile)
    hub = harness.deploy(artifacts, "HubPortal")  # Portal._handleMsg: the base path is dead here
    invoke(harness, hub, profile, "executeMsg(uint256)", [7], [])
    invoke(harness, hub, profile, "executeMsg(uint256)", [500], [])
    assert invoke(harness, hub, profile, "handled()") == (1014,)
    plain = harness.deploy(artifacts, "ManagerNoRateLimiting")  # the base path, with the pure override: no limit
    invoke(harness, plain, profile, "executeMsg(uint256)", [7], [])
    invoke(harness, plain, profile, "executeMsg(uint256)", [500], [])
    assert invoke(harness, plain, profile, "handled()") == (507,)
