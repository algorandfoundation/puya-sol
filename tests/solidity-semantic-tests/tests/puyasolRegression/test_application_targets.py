"""Explicit AVM app-id/self namespace; non-application addresses must not alias apps."""

import pytest
from Crypto.Hash import keccak
from framework.dual import invoke


@pytest.mark.parametrize("via_ir", [True], ids=["via-ir"])
@pytest.mark.parametrize("profile", ["arc4", "evm"])
def test_application_targets(harness, via_ir, profile):
    artifacts = harness.compile("puyasolRegression/contracts/application_targets.sol",
                                via_yul_behavior=via_ir, extra_args=["--contract-abi", profile])
    target = harness.deploy(artifacts, "ApplicationTargetProbe", fund_wei=20_000_000)
    app = harness.deploy(artifacts, "ApplicationTargets", fund_wei=20_000_000)
    assert invoke(harness, app, profile, "constructionSize()") == (0,)
    encoded = target.app_id.to_bytes(32, "big")
    self_address = bytes(24) + app.app_id.to_bytes(8, "big")
    bad_prefix = (target.app_id + 2**128).to_bytes(32, "big")
    absent = (2**64 - 1).to_bytes(32, "big")
    for method in ("typed(address)", "bare(address)", "staticTarget(address)"):
        assert invoke(harness, app, profile, method, [encoded], ["uint64"]) == (7,)
        # AVM rejects runtime self inner transactions ("self-call"); only statically resolved
        # self calls have the existing direct-subroutine adaptation. The typed call reads the
        # target's program before it calls, and for the id 2^64 - 1 that read fails inside the
        # node's application lookup ("missing-application"). The others fail the program's own
        # check of the target.
        for invalid in (bytes(32), bad_prefix, absent, self_address):
            failure = ("self-call" if invalid == self_address
                       else "missing-application" if invalid == absent and method == "typed(address)" else True)
            invoke(harness, app, profile, method, [invalid], reverts=failure)
    for address in (encoded, self_address):
        high = invoke(harness, app, profile, "size(address)", [address])
        assert high[0] > 0
        assert invoke(harness, app, profile, "yulSize(address)", [address]) == high
    for size in (0, 1, 3, 4, 5):
        digest = keccak.new(digest_bits=256, data=bytes.fromhex("123456789a")[:size]).digest()
        assert invoke(harness, app, profile, "yulRaw(address,uint256)", [encoded, size],
                      ["uint256"] * 3) == (64, size, int.from_bytes(digest, "big"))
    # A call to an address without an application succeeds with no return data, as
    # solc's CALL to an address without code (measured: (0, 0, 0)); a runtime self call
    # still aborts.
    for invalid in (bytes(32), bad_prefix, absent):
        assert invoke(harness, app, profile, "yulRaw(address,uint256)", [invalid, 4], ["uint256"] * 3) == (0, 0, 0)
    invoke(harness, app, profile, "yulRaw(address,uint256)", [self_address, 4], reverts="self-call")
    for invalid in (bytes(32), bad_prefix, absent):
        assert invoke(harness, app, profile, "size(address)", [invalid]) == (0,)
        assert invoke(harness, app, profile, "yulSize(address)", [invalid]) == (0,)
