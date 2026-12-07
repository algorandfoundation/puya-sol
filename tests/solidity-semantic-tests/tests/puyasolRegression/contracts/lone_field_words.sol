// SPDX-License-Identifier: MIT
pragma solidity ^0.8.20;

/// A value narrower than its word that has the word to itself: a typed write, delete or update stores its bytes and
/// keeps the others, which assembly set first.
contract LoneFieldWords {
    enum Color { Red, Green, Blue }

    bool flag;                               // slot 0
    uint256 gap0;
    uint64 small;                            // slot 2
    uint256 gap1;
    int8 tiny;                               // slot 4
    uint256 gap2;
    bytes4 tag;                              // slot 6
    uint256 gap3;
    uint128 half;                            // slot 8
    uint256 gap4;
    Color color;                             // slot 10
    uint256 gap5;
    mapping(uint256 => uint64) counts;       // slot 12
    mapping(uint256 => bool) flags;          // slot 13

    function entrySlot(uint256 key, uint256 root) internal pure returns (uint256 slot) {
        assembly {
            mstore(0, key)
            mstore(32, root)
            slot := keccak256(0, 64)
        }
    }

    function fill(uint256 slot) internal {
        assembly { sstore(slot, not(0)) }
    }

    function wordAt(uint256 slot) internal view returns (bytes32 word) {
        assembly { word := sload(slot) }
    }

    function writes() external returns (bytes32, bytes32, bytes32, bytes32, bytes32, bytes32) {
        for (uint256 slot = 0; slot <= 10; slot += 2) fill(slot);
        flag = true;
        small = 7;
        tiny = -2;
        tag = 0x01020304;
        half = 5;
        color = Color.Blue;
        return (wordAt(0), wordAt(2), wordAt(4), wordAt(6), wordAt(8), wordAt(10));
    }

    function updates() external returns (bytes32, bytes32, bytes32) {
        for (uint256 slot = 0; slot <= 10; slot += 2) fill(slot);
        small = 3;
        small += 4;
        tiny = 5;
        tiny -= 6;
        half = 1;
        half *= 3;
        return (wordAt(2), wordAt(4), wordAt(8));
    }

    function deletes() external returns (bytes32, bytes32, bytes32, bytes32, bytes32) {
        for (uint256 slot = 0; slot <= 10; slot += 2) fill(slot);
        delete flag;
        delete small;
        delete tag;
        delete half;
        delete color;
        return (wordAt(0), wordAt(2), wordAt(6), wordAt(8), wordAt(10));
    }

    function hashed() external returns (bytes32 count, bytes32 fresh, bytes32 cleared, bool gone) {
        uint256 slot = entrySlot(1, 12);
        fill(slot);
        counts[1] = 9;
        count = wordAt(slot);
        uint256 entry = entrySlot(2, 13);
        flags[2] = true;
        fresh = wordAt(entry);
        delete flags[2];
        cleared = wordAt(entry);
        gone = !flags[2];
    }
}
