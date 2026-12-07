"""Low-level calls into another contract and the opt-in EVM-calldata routes.

`.call(abi.encodeWithSelector(I.f.selector, ...))` and `.call(abi.encodeCall(I.f, (...)))` name the
callee's declaration, so the ARC4 profile calls its native route; the callee's ARC4 return record
used to come back as-is, and SafeERC20's `abi.decode(data, (bool))` reverted on the 1-byte ARC4 bool.
It is re-encoded as EVM ABI now (32-byte word). `abi.encodeWithSignature(...)` names no declaration
and needs the callee's EVM-calldata routes, which are opt-in (--evm-calldata-routes).
Expectations: legacy and via-IR solc 0.8.34 ([32, True] twice, True, total 23).
"""

from framework import as_int
from framework.revert import RawRevert

SOURCE = "puyasolRegression/contracts/lowlevel_call_evm_return.sol"


def deploy(harness, extra_args=()):
    return harness.deploy(harness.compile(SOURCE, extra_args=list(extra_args)), "SafeCaller",
                          postinit_inner_txns=2, extra_funding_microalgos=5_000_000)


def pair(result):
    return tuple(as_int(v) if not isinstance(v, bool) else v for v in result.abi_return)


def test_declared_low_level_calls_return_evm_abi(harness):
    app = deploy(harness)
    assert pair(harness.call(app, "viaSelector(uint256)", 5, extra_fee=10_000)) == (32, True)
    assert pair(harness.call(app, "viaEncodeCall(uint256)", 7, extra_fee=10_000)) == (32, True)
    assert as_int(harness.call(app, "total()", extra_fee=10_000).abi_return) == 12


def test_signature_calls_need_the_callee_routes(harness):
    # Without the routes the callee's ARC4 router rejects the EVM calldata and the call aborts.
    app = deploy(harness)
    harness.call(app, "viaSignature(uint256)", 11, extra_fee=10_000, expect_revert=RawRevert(b""))
    routed = deploy(harness, ["--evm-calldata-routes"])
    assert harness.call(routed, "viaSignature(uint256)", 11, extra_fee=10_000).abi_return is True
    assert as_int(harness.call(routed, "total()", extra_fee=10_000).abi_return) == 11
