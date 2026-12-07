// SPDX-License-Identifier: MIT
pragma solidity ^0.8.20;

/// A tuple assignment in a loop with a constant bound.
contract TupleAssignmentCountedLoop {
    function tup() external pure returns (uint256 a, uint256 b) {
        for (uint256 i = 0; i < 3; i++) { (a, b) = (b + i, a ^ i); }
    }
}
