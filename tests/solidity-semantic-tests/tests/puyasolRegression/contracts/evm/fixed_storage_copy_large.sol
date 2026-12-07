// SPDX-License-Identifier: MIT
pragma solidity ^0.8.0;

// Copies of large fixed storage arrays (a page run at a time from 48 slots; fewer are unrolled), including a
// packed type whose words keep only their elements' bytes and a final partial word; arrays over 2**64 - 1
// elements revert as solc's 0x41 panic does.
contract FixedStorageCopyLarge {
    uint256[300] internal wordsA;
    uint256[300] internal wordsB;
    uint8[9000] internal bytesA;
    uint8[9000] internal bytesB;
    uint24[3000] internal packedA;
    uint24[3000] internal packedB;
    uint256[256] internal fullA;
    uint256[256] internal fullB;
    uint256[2**64] internal hugeA;
    uint256[2**64] internal hugeB;

    function copyWords() external returns (uint256, uint256, uint256, uint256) {
        wordsA[7] = 99;
        wordsB[0] = 1;
        wordsB[150] = 2;
        wordsB[299] = 3;
        wordsA = wordsB;
        return (wordsA[0], wordsA[7], wordsA[150], wordsA[299]);
    }

    function copyBytes() external returns (uint8, uint8, uint8, uint8) {
        bytesA[8999] = 5;
        bytesB[0] = 1;
        bytesB[31] = 2;
        bytesB[8990] = 3;
        bytesA = bytesB;
        return (bytesA[0], bytesA[31], bytesA[8990], bytesA[8999]);
    }

    // Each word of uint24s holds ten (30 bytes); dirty high bytes written through assembly are not copied.
    function copyPacked() external returns (uint24, uint24, uint24, uint256) {
        packedB[0] = 0x123456;
        packedB[9] = 0xabcdef;
        packedB[2999] = 7;
        assembly {
            let s := packedB.slot
            sstore(s, or(sload(s), shl(240, 0xffff)))
        }
        packedA = packedB;
        uint256 raw;
        assembly { raw := sload(packedA.slot) }
        return (packedA[0], packedA[9], packedA[2999], raw >> 240);
    }

    function copyFull() external returns (uint256, uint256) {
        fullB[255] = 4;
        fullA = fullB;
        return (fullA[0], fullA[255]);
    }

    function copyHuge() external {
        hugeA = hugeB;
    }
}

// The same copies where the base slot is a hash (mapping values, a storage pointer). A separate contract: the
// 2**64-element arrays above give every hashed object one box per word, and 600 of them exceed a group's box
// references.
contract FixedStorageCopyHashed {
    mapping(uint256 => uint256[300]) internal wordsAt;
    mapping(uint256 => uint24[2600]) internal packedAt;

    function copyMappingWords(uint256 a, uint256 b) external returns (uint256, uint256, uint256) {
        wordsAt[a][0] = 1;
        wordsAt[a][150] = 2;
        wordsAt[a][299] = 3;
        wordsAt[b][7] = 9;
        wordsAt[b] = wordsAt[a];
        return (wordsAt[b][0], wordsAt[b][7], wordsAt[b][299]);
    }

    function copyMappingPacked(uint256 a, uint256 b) external returns (uint24, uint24, uint24) {
        packedAt[a][0] = 0x123456;
        packedAt[a][9] = 0xabcdef;
        packedAt[a][2599] = 7;
        packedAt[b][5] = 1;
        packedAt[b] = packedAt[a];
        return (packedAt[b][0], packedAt[b][5], packedAt[b][2599]);
    }

    function copyThroughPointer(uint256 a, uint256 b) external returns (uint256) {
        uint256[300] storage x = wordsAt[a];
        x[298] = 5;
        wordsAt[b] = x;
        return wordsAt[b][298];
    }
}
