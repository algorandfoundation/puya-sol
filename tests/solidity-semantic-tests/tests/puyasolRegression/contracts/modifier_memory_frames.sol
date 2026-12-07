// SPDX-License-Identifier: MIT
pragma solidity ^0.8.0;

/// A modifier local memory array written by element, in a program whose assembly elsewhere observes the memory
/// layout. The modifier's chain link and its shared guard were lowered under the program-wide memory default while
/// the memory representation had planned their locals per invoking function, so `parts[0] = x` wrote into a
/// re-read copy (puya: "unsupported assignment target"; UnimoonTreasury in the full-compilation bench).
contract ModifierMemoryFrames {
    uint256 public total;
    uint256 public first;

    /// Reads the free-memory pointer: the program keeps EVM memory objects.
    function freePointer() external pure returns (uint256 p) {
        assembly {
            p := mload(0x40)
        }
    }

    /// Used once: a chain link.
    modifier once(uint256 x) {
        uint256[] memory parts = new uint256[](2);
        parts[0] = x;
        parts[1] = x * 2;
        total = parts[0] + parts[1];
        _;
    }

    /// Used twice: a shared guard.
    modifier shared() {
        uint256[] memory path = new uint256[](2);
        path[0] = 0xA1;
        path[1] = 0xB2;
        first = path[0];
        total += path[1];
        _;
    }

    function single(uint256 x) external once(x) returns (uint256) {
        return total;
    }

    function a() external shared returns (uint256) {
        return total;
    }

    function b() external shared returns (uint256) {
        return total + 1;
    }
}
