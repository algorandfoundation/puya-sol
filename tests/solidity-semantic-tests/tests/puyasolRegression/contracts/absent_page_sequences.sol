// SPDX-License-Identifier: MIT
pragma solidity ^0.8.20;

// Straight-line reads and writes over neighbouring words of one mapping entry that was never written: its
// storage box does not exist when the function starts. Every call takes a fresh key.
contract AbsentPageSequences {
    struct S { uint256 a; uint256 b; uint128 c; uint128 d; uint256 e; }
    mapping(uint256 => S) entries;
    mapping(uint256 => uint256[4]) quads;

    function get(uint256 k) external view returns (uint256, uint256, uint256, uint256, uint256) {
        S storage s = entries[k];
        return (s.a, s.b, s.c, s.d, s.e);
    }
    function quad(uint256 k) external view returns (uint256, uint256, uint256, uint256) {
        uint256[4] storage q = quads[k];
        return (q[0], q[1], q[2], q[3]);
    }
    function writeThenReadNeighbours(uint256 k) external returns (uint256 a, uint256 b, uint256 e) {
        S storage s = entries[k];
        s.b = 7; a = s.a; b = s.b; e = s.e;
    }
    function readWriteRead(uint256 k) external returns (uint256 first, uint256 second, uint256 neighbour) {
        S storage s = entries[k];
        first = s.a; s.a = first + 5; second = s.a; neighbour = s.b;
    }
    function interleaved(uint256 k) external returns (uint256 r) {
        S storage s = entries[k];
        uint256 x = s.c; s.d = 9; uint256 y = s.c;
        s.c = uint128(x + y + 3); s.e = s.d + s.c; s.a = s.e + s.b;
        r = s.a * 1000 + s.c * 100 + s.d * 10 + s.e;
    }
    function zeroWrites(uint256 k) external returns (uint256 a, uint256 b, uint256 c) {
        S storage s = entries[k];
        s.a = 0; a = s.a; s.b = 0; b = s.b; s.c = 0; c = s.c + s.d;
    }
    function writeThenClear(uint256 k) external returns (uint256 a, uint256 b, uint256 e) {
        S storage s = entries[k];
        s.a = 11; s.e = 12; a = s.a; s.a = 0; s.e = 0; b = s.a + s.b; e = s.e;
    }
    function writeDeleteRead(uint256 k) external returns (uint256 a, uint256 d) {
        S storage s = entries[k];
        s.a = 21; s.d = 22; delete entries[k]; a = s.a; d = s.d; s.b = a + d + 1;
    }
    function twoEntries(uint256 k) external returns (uint256 r) {
        S storage s = entries[k];
        S storage t = entries[k + 1];
        s.a = 1; t.b = 2; uint256 x = s.b + t.a; s.b = t.b + 10; t.a = s.a + 20;
        r = x * 10000 + s.b * 100 + t.a;
    }
    function quadSequence(uint256 k) external returns (uint256 r) {
        uint256[4] storage q = quads[k];
        uint256 x = q[1]; q[1] = 5; uint256 y = q[0] + q[1] + q[2];
        q[3] = q[1] + x + y; q[0] = q[3] + q[2];
        r = q[0] * 100 + q[3];
    }
}
