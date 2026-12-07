// SPDX-License-Identifier: MIT
pragma solidity ^0.8.0;

// puyasolRegression: validate the whole allocation, even when only its length
// is used, and reject a free-memory pointer whose high bits would be lost.
contract MemoryAllocationBounds {
    function one(uint256 n) external pure returns (uint256) {
        bytes memory a = new bytes(n);
        return a.length;
    }

    function two(uint256 n) external pure returns (uint256) {
        bytes memory a = new bytes(n);
        bytes memory b = new bytes(n);
        return a.length + b.length;
    }

    function forgedPointer() external pure returns (uint256) {
        assembly { mstore(0x40, add(shl(64, 1), 0x80)) }
        bytes memory a = new bytes(1);
        return a.length;
    }
}
