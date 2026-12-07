// SPDX-License-Identifier: GPL-3.0
pragma solidity >=0.8.0;

// A public dynamic-array getter over an array larger than AVM's 4096-byte
// stack value reads the element and the length from the box in place.
contract LargeArrayGetter {
    uint256[] public nums;

    function fill(uint256 n) external {
        for (uint256 i = 0; i < n; i++)
            nums.push(nums.length * 3);
    }
}
