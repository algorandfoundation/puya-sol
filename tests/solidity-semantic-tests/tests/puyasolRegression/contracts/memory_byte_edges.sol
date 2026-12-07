// SPDX-License-Identifier: MIT
pragma solidity ^0.8.0;

// Keep this source free of assembly: word accesses may use their aligned path.
contract MemoryByteEdges {
    function edge(uint n, uint index) external pure returns (uint) {
        bytes memory b = new bytes(n);
        b[index] = 0x2a;
        b[index] |= 0x01;
        return uint8(b[index]);
    }
    function fixedBytesArray(uint n, uint index) external pure returns (bytes1) {
        bytes1[] memory b = new bytes1[](n);
        b[index] = 0x2a;
        return b[index];
    }
}
