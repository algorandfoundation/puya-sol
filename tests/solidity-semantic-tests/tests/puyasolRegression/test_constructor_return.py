"""A constructor's `return` leaves only that constructor.

Constructor bodies are spliced into one creation program; a `return` in a base constructor used to
end the whole chain (derived bodies never ran), and on the inline create path Puya rejected it.
Expectations: legacy and via-IR solc 0.8.34 agree.
"""
import pytest
from algosdk.encoding import decode_address

from framework import as_int

SOURCE = "puyasolRegression/contracts/constructor_return.sol"
MODES = [
    pytest.param({"via_yul_behavior": False}, id="legacy"),
    pytest.param({"via_yul_behavior": True}, id="via-ir"),
]


def _get(harness, app, signature, *args):
    return as_int(harness.call(app, signature, *args).abi_return)


@pytest.mark.parametrize("mode", MODES)
def test_constructor_return_leaves_only_its_constructor(harness, mode):
    artifacts = harness.compile(SOURCE, **mode)
    derived = harness.deploy(artifacts, "Derived")
    assert [_get(harness, derived, "log()"), _get(harness, derived, "tail()"),
            _get(harness, derived, "m(uint256)", 1)] == [12, 3, 1]
    owner = harness.call(derived, "owner()").abi_return
    assert decode_address(owner) == decode_address(harness.localnet.account.address)
    for x, log in ((5, 14), (3, 994)):
        assert _get(harness, harness.deploy(artifacts, "Forwarding", ctor_args=[x]), "log()") == log
    for x, e in ((1, 0), (2, 2)):
        early = harness.deploy(artifacts, "EarlyDerived", ctor_args=[x])
        assert [_get(harness, early, "log()"), _get(harness, early, "e()")] == [99, e]
    for a in (0, 7):
        assert _get(harness, harness.deploy(artifacts, "Plain", ctor_args=[a]), "v()") == a
