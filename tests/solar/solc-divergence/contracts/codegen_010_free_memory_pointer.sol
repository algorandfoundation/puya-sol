// SPDX-License-Identifier: MIT
pragma solidity ^0.8.0;

// Solar CODEGEN-009/010: solc starts the heap at 0x80 and trusts whatever assembly leaves in the free memory
// pointer; memory at constant addresses survives internal calls that do not allocate.
contract FreeMemoryPointer {
    function helper(uint256 a) internal pure returns (uint256) { return a * 3 + 1; }

    function lowered() external pure returns (uint256 p) {
        assembly { mstore(0x40, 0x80) }
        bytes memory b = new bytes(1);
        assembly { p := b }
    }

    function initial() external pure returns (uint256 p) {
        assembly { p := mload(0x40) }
    }

    function raised() external pure returns (uint256 p, uint256 q) {
        assembly { mstore(0x40, 0x200) }
        uint256[] memory a = new uint256[](1);
        bytes memory b = new bytes(40);
        assembly { p := a q := b }
    }

    function constantAddressSurvivesCall() external pure returns (uint256 kept, uint256 r) {
        assembly { mstore(0x100, 7) }
        r = helper(5);
        assembly { kept := mload(0x100) }
    }

    function scratchSurvivesCall() external pure returns (uint256 kept, uint256 r) {
        assembly { mstore(0x00, 9) }
        r = helper(6);
        assembly { kept := mload(0x00) }
    }

    function reusedAfterLowering() external pure returns (uint256 first, uint256 second) {
        bytes memory a = new bytes(32);
        a[0] = 0x11;
        assembly { mstore(0x40, a) }
        bytes memory b = new bytes(32);
        first = uint8(a[0]);
        second = uint8(b[0]);
    }
}
