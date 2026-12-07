"""Call arguments reach the callee as solc encodes them.

`new C(a - 5)` with a negative int8/int16 made by arithmetic sent the carrier residue and the child
rejected its padding. `f(b, mutate(b))` on an ABI call (external, `new`, `this.f`) copied `b`
before `mutate` wrote it; solc encodes live memory after every argument ran. Expectations:
legacy and via-IR solc 0.8.34.
"""
import pytest

from framework import as_int, as_signed_int

SOURCE = "puyasolRegression/contracts/call_argument_timing.sol"
MODES = [
    pytest.param({}, id="via-ir"),
    pytest.param({"via_yul_behavior": False}, id="legacy"),
]


def _app(harness, mode):
    return harness.deploy(harness.compile(SOURCE, **mode), "CallArgumentTiming", fund_wei=8_000_000)


@pytest.mark.parametrize("mode", MODES)
def test_negative_narrow_constructor_arguments(harness, mode):
    app = _app(harness, mode)
    for sig in ("newSigned(int8)", "newSignedWide(int16)"):
        assert as_signed_int(harness.call(app, sig, 2, extra_fee=30_000).abi_return) == -3


@pytest.mark.parametrize("mode", MODES)
def test_bytes_argument_encoded_after_later_arguments(harness, mode):
    app = _app(harness, mode)
    assert as_int(harness.call(app, "newBytes()", extra_fee=30_000).abi_return) == 122
    assert as_int(harness.call(app, "externalBytes()", extra_fee=30_000).abi_return) == 122
    assert as_int(harness.call(app, "selfBytes()").abi_return) == 122
