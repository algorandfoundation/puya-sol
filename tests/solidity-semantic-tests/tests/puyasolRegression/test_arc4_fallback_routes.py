"""Under the ARC-4 profile, receive() and fallback() are routes, not ARC-4 methods.

The ARC-56 spec lists neither `__receive` nor `__fallback`; a bare application call reaches receive() (or the
fallback without one) and an unmatched selector reaches fallback() with the application arguments joined as its
data. A non-payable fallback rejects a grouped payment on both routes, and a contract whose routed methods
all reject value hoists one guard: after the bare route when receive() answers it, before it when a non-payable
fallback does. Values of the handlers are solc's on py-evm (0.8.37).
"""
import json

from framework import as_int
from framework.revert import Check, RawRevert

SOURCE = "puyasolRegression/contracts/arc4_fallback_routes.sol"
UNKNOWN = bytes.fromhex("12345678")
PAYLOAD = bytes.fromhex("010203")


def methods(artifacts, name):
    return [m["name"] for m in json.loads(artifacts.by_contract[name]["arc56"].read_text())["methods"]]


def test_fallback_routes_are_not_methods(harness):
    artifacts = harness.compile(SOURCE)
    for name in ("ReceiveAndFallback", "PlainFallback", "FallbackHoist", "ReceiveHoist", "FallbackOnly"):
        listed = methods(artifacts, name)
        assert "__fallback" not in listed and "__receive" not in listed, (name, listed)
    assert methods(artifacts, "FallbackOnly") == []

    def hits(app):
        return as_int(harness.call(app, "hits()").abi_return)

    # receive() takes the bare call and its value; fallback() takes the unmatched selector with its data.
    app = harness.deploy(artifacts, "ReceiveAndFallback", extra_funding_microalgos=1_000_000)
    harness.call_bare(app, payment_wei=5_000)
    assert hits(app) == 1
    result = harness.call_raw(app, UNKNOWN, extra_args=(PAYLOAD,), payment_wei=7)
    assert result.logs[-1][:4] == bytes.fromhex("151f7c75")  # the fallback's bytes in the return log
    assert as_int(result.logs[-1][4:]) == len(UNKNOWN + PAYLOAD)
    assert hits(app) == 11
    assert bytes(harness.call(app, "last()").abi_return) == UNKNOWN + PAYLOAD
    assert as_int(harness.call(app, "value()").abi_return) == 5_007
    assert as_int(harness.call(app, "g()").abi_return) == 1
    harness.call(app, "g()", payment_wei=5_000, expect_revert=Check('not payable'))

    # A non-payable fallback keeps its guard on both routes.
    app = harness.deploy(artifacts, "PlainFallback", extra_funding_microalgos=1_000_000)
    harness.call_bare(app)
    harness.call_raw(app, UNKNOWN)
    assert hits(app) == 20
    harness.call_bare(app, payment_wei=5_000, expect_revert=Check('not payable'))
    harness.call_raw(app, UNKNOWN, payment_wei=5_000, expect_revert=Check('not payable'))
    assert hits(app) == 20

    # The hoisted guard precedes the bare route to a non-payable fallback ...
    app = harness.deploy(artifacts, "FallbackHoist", extra_funding_microalgos=1_000_000)
    harness.call_bare(app)
    harness.call_raw(app, UNKNOWN)
    assert hits(app) == 20
    harness.call_bare(app, payment_wei=5_000, expect_revert=Check('not payable'))
    harness.call_raw(app, UNKNOWN, payment_wei=5_000, expect_revert=Check('not payable'))
    harness.call(app, "g()", payment_wei=5_000, expect_revert=Check('not payable'))
    assert as_int(harness.call(app, "k()").abi_return) == 3

    # ... and follows the bare route to receive().
    app = harness.deploy(artifacts, "ReceiveHoist", extra_funding_microalgos=1_000_000)
    harness.call_bare(app, payment_wei=5_000)
    harness.call_bare(app)
    assert hits(app) == 2
    harness.call(app, "g()", payment_wei=5_000, expect_revert=Check('not payable'))
    harness.call_raw(app, UNKNOWN, expect_revert=RawRevert(b""))
    assert as_int(harness.call(app, "h()").abi_return) == 2

    # No ARC-4 method at all: both routes still work.
    app = harness.deploy(artifacts, "FallbackOnly", extra_funding_microalgos=1_000_000)
    harness.call_bare(app, payment_wei=5_000)
    harness.call_raw(app, UNKNOWN, extra_args=(PAYLOAD,))
