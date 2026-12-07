// SPDX-License-Identifier: MIT
pragma solidity ^0.8.20;

// What runs in place in a public library call: assembly that touches no memory, and Solidity code that uses memory.
// Assembly outside a library call is not concerned: an internal library function, and a public one the program
// reaches only through a call by name inside the library, run in their caller's frame on EVM too.
library LayoutFree {
    // Values only.
    function mix(uint256 x, uint256 y) public pure returns (uint256 r) {
        assembly { r := add(mul(x, 1000), y) }
    }

    // Storage is the caller's on EVM too.
    function slotValue(uint256[] storage s) public view returns (uint256 r) {
        assembly { r := sload(s.slot) }
    }

    // Memory through Solidity code: the argument is a copy, as the result is.
    function total(uint256[] memory values) public pure returns (uint256 sum) {
        for (uint256 i = 0; i < values.length; i++) sum += values[i];
    }

    function freePointerHere() internal pure returns (uint256 p) {
        assembly { p := mload(0x40) }
    }

    // No DELEGATECALL enters it.
    function freePointerByName() public pure returns (uint256 p) {
        assembly { p := mload(0x40) }
    }

    function reachesByName() internal pure returns (uint256) {
        return freePointerByName();
    }
}

contract LibraryFrameMemory {
    uint256[] internal stored;

    function mixed(uint256 x, uint256 y) external pure returns (uint256) {
        return LayoutFree.mix(x, y);
    }

    function storedLength() external returns (uint256) {
        delete stored;
        stored.push(5);
        stored.push(6);
        return LayoutFree.slotValue(stored);
    }

    function summed(uint256 x, uint256 y) external pure returns (uint256) {
        uint256[] memory values = new uint256[](2);
        values[0] = x;
        values[1] = y;
        return LayoutFree.total(values);
    }

    function pointerHere() external pure returns (uint256) {
        uint256[4] memory a;
        a[0] = 1;
        return LayoutFree.freePointerHere() + a[0];
    }

    function pointerByName() external pure returns (uint256) {
        uint256[4] memory a;
        a[0] = 1;
        return LayoutFree.reachesByName() + a[0];
    }
}
