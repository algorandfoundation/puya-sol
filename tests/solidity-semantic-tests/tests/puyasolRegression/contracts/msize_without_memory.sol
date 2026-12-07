// SPDX-License-Identifier: MIT
pragma solidity ^0.8.20;

// msize() alone touches no memory: it reads the size solc's initial mstore(0x40, 0x80) gave memory, 0x60.
contract MsizeWithoutMemory {
    function size() external pure returns (uint256 s) {
        assembly { s := msize() }
    }
}
