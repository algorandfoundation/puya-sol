"""Slot layout: `contract C layout at N` whose absolute slots reach past the first 64-slot page.

The single-page slot runtime (page 0 only) was chosen from the base-RELATIVE slot count, so a
two-slot contract at `layout at 100` wrote at byte 3200 of the 2 KB page and reverted, and a
layout straddling slot 64 did the same. The choice now uses the absolute end. Expectations:
legacy and via-IR solc 0.8.34.
"""
from framework import as_int

SOURCE = "puyasolRegression/contracts/layout_at_high_base.sol"


def test_layout_at_past_first_page(harness):
    app = harness.deploy(harness.compile(SOURCE), "LayoutAtHighBase",
                         extra_funding_microalgos=4_000_000)
    assert [as_int(v) for v in harness.call(app, "set(uint256)", 5).abi_return] == [5, 6]
    assert [as_int(v) for v in harness.call(app, "get()").abi_return] == [5, 6]


def test_layout_at_straddling_first_page(harness):
    app = harness.deploy(harness.compile(SOURCE), "LayoutAtStraddle",
                         extra_funding_microalgos=4_000_000)
    assert as_int(harness.call(app, "set(uint256)", 5).abi_return) == 11
    assert [as_int(v) for v in harness.call(app, "get()").abi_return] == [5, 6]
