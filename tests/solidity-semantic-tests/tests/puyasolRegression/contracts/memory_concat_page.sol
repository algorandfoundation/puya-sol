// SPDX-License-Identifier: MIT
pragma solidity ^0.8.0;

// Keep this fixture free of raw memory access: concat alone invalidates the
// otherwise valid alignment proof for every word in the memory arena.
contract MemoryConcatPage {
    function pageCrossingHeader() external pure returns (uint, bytes1, bytes1, uint) {
        bytes memory c = bytes.concat(hex"010203");
        bytes memory a = new bytes(3872);
        bytes memory b = new bytes(33);
        b[32] = 0x71;
        return (b.length, b[32], c[2], a.length);
    }
}
