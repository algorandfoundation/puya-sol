// SPDX-License-Identifier: MIT
pragma solidity ^0.8.20;

// Memory that outgrows the arena: by allocations of known size, and by values that grow as they are encoded.
contract MemoryArenaCapacity {
    function allocated(uint256 n) external pure returns (uint256) {
        uint256[] memory a = new uint256[](n); a[n - 1] = 7; return a.length * 10 + a[n - 1];
    }
    function grown(uint256 rounds) external pure returns (uint256) {
        bytes memory b; bytes memory piece = new bytes(100); piece[99] = 0x07;
        for (uint256 i = 0; i < rounds; i++) b = bytes.concat(b, piece);
        return b.length * 10 + uint8(b[b.length - 1]);
    }
    function grownString(uint256 rounds) external pure returns (uint256) {
        string memory s;
        for (uint256 i = 0; i < rounds; i++) s = string.concat(s, "0123456789012345678901234567890123456789");
        return bytes(s).length;
    }
    function encoded(uint256 rounds) external pure returns (uint256) {
        bytes memory b;
        for (uint256 i = 0; i < rounds; i++) b = abi.encodePacked(b, uint256(i));
        return b.length;
    }
}
