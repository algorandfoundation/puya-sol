"""A public dynamic-array getter indexes an array larger than AVM's 4096-byte stack value.

160 uint256 are 5,122 bytes, so the element and the length must be read from the box in place.
Solidity's getter: nums(i) is 3 * i, and an index past the end panics (0x32).
"""
from framework import as_int
from framework.revert import Panic

SOURCE = "puyasolRegression/contracts/getter_large_dynamic_array.sol"


def test_getter_reads_one_element_of_an_oversized_array(harness):
    app = harness.deploy(harness.compile(SOURCE), "LargeArrayGetter")
    for _ in range(8):
        harness.call(app, "fill(uint256)", 20)
    assert [as_int(harness.call(app, "nums(uint256)", i).abi_return)
            for i in (0, 1, 127, 128, 159)] == [0, 3, 381, 384, 477]
    assert harness.call(app, "nums(uint256)", 160, expect_revert=Panic(0x32)).reverted
