"""Arena allocation around page boundaries.

The allocator keeps objects of at most one page inside a single page and
starts larger objects on a page boundary. Values must round-trip whether an
object lands before, after or across the 4096-byte page end.
"""
import pytest

from framework import as_int
from framework.dual import call_return

SOURCE = "puyasolRegression/contracts/memory_page_rounding.sol"


@pytest.fixture
def app(harness):
    return harness.compile_and_deploy(SOURCE, "MemoryPageRounding")


def test_small_objects_after_a_near_page_fill(harness, app):
    v = 1000
    got = call_return(harness, app, "smallAfterLarge(uint256)", v)
    assert [as_int(x) for x in got] == [2 * v + 2, 2 * v + 12, 1]


def test_large_object_spans_pages(harness, app):
    seed = 7
    total, last = call_return(harness, app, "largeObject(uint256)", seed)
    assert as_int(total) == sum(seed + i for i in range(200))
    assert as_int(last) == seed + 199


def test_fresh_allocation_is_zero(harness, app):
    # 300 words exceed one AVM value: only a direct arena allocation can hold it.
    zeros, length = call_return(harness, app, "freshIsZero(uint256)", 300)
    assert (as_int(zeros), as_int(length)) == (300, 300)
