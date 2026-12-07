// SPDX-License-Identifier: MIT
pragma solidity ^0.8.0;

contract MemoryCodegenDirty {
    function dirty() external pure returns (uint) {
        // The annotation permits temporary use above the free-memory pointer.
        assembly ("memory-safe") { mstore(add(mload(0x40), 32), 99) }
        uint[] memory a = new uint[](1);
        return a[0];
    }
    function unaligned() external pure returns (bytes memory) {
        assembly ("memory-safe") { mstore(0x40, 4095) }
        return hex"010203";
    }
    function wide() external pure returns (bytes memory) {
        assembly { mstore(0x40, shl(100, 1)) }
        return hex"010203";
    }
    function aliases() external pure returns (bytes memory, string memory) {
        bytes memory a = hex"010203";
        string memory s = string(a);
        a[1] = 0x62;
        return (a, s);
    }
}
