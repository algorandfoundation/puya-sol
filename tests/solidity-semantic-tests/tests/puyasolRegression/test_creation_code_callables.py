"""Creation code outside a constructor body (state-variable initializers, base-constructor arguments) is a callable
of its own: a library function called only there must be emitted, and a calldata consumer called there runs in the
creation frame, whose calldata is empty on the EVM (full-compilation bench: PurgeableSynth, "unresolved root
subroutine id"; TreasuryMarket, "internal calldata consumer has no input frame"). Expectations: Solidity's
semantics; the trailing-sender read falls back to msg.sender during creation."""

import pytest

from framework.dual import compile_app, invoke


@pytest.mark.parametrize("via_ir", [False, True], ids=["legacy", "via-ir"])
@pytest.mark.parametrize("profile", ["arc4", "evm"])
def test_creation_code_callables(harness, via_ir, profile):
    artifacts = compile_app(harness, "creation_code_callables", via_ir, profile)
    app = harness.deploy(artifacts, "CreationCodeCallables")
    assert invoke(harness, app, profile, "maxSupply()") == (100000 * 10**18,)
    assert invoke(harness, app, profile, "halfUnit()") == (5 * 10**17,)
    assert invoke(harness, app, profile, "check()", [], ["bool", "bool"]) == (1, 1)
