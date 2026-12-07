"""A public or external library function's modifier and its callees (CapToken's VaultLogic: `whenNotPaused($, asset)`
calling the private `_whenNotPaused`): the reachable set took library and free functions only, not library modifiers,
so what a modifier called was never emitted ("unresolved root subroutine id"). Expectation: the guards run as in
Solidity, through public, external and internal library entries."""

from framework.dual import dual_call
from framework.revert import ErrorString


def test_library_modifier_reachability(harness, via_ir, profile):
    artifacts = harness.compile("puyasolRegression/contracts/library_modifier_reachability.sol",
                                via_yul_behavior=via_ir, extra_args=["--contract-abi", profile])
    app = harness.deploy(artifacts, "LibraryModifierReachability", fund_wei=20_000_000)
    call = lambda sig, args, **kw: dual_call(harness, app, profile, sig, args, ["uint256"], **kw)
    assert call("deposit(uint256)", [5]) == (5,)
    assert call("deposit(uint256)", [7]) == (12,)
    call("deposit(uint256)", [0], reverts=ErrorString('zero'))  # positive: the free function
    assert call("withdraw(uint256)", [2]) == (10,)
    dual_call(harness, app, profile, "setPaused(bool)", [True], [])
    call("deposit(uint256)", [1], reverts=ErrorString('paused'))  # whenNotPaused: private -> private
    call("withdraw(uint256)", [1], reverts=ErrorString('paused'))  # the internal entry's same modifier
    dual_call(harness, app, profile, "setPaused(bool)", [False], [])
    assert call("deposit(uint256)", [1]) == (11,)
    assert call("bump(uint256)", [10]) == (11,)
    call("bump(uint256)", [2000], reverts=ErrorString('cap'))  # bounded: the internal library function
