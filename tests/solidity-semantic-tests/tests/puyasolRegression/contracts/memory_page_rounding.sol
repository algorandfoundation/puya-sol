// SPDX-License-Identifier: MIT
pragma solidity ^0.8.0;

// puyasolRegression — NOT an o.g. semantic test.
// The arena allocator keeps an object of at most one page inside one page and
// starts a larger object on a page boundary. Objects allocated around the
// 4096-byte boundary must read back exactly regardless of where they land.
contract MemoryPageRounding {
    struct Pair { uint256 a; uint256 b; }

    // 4000 payload bytes push the free-memory pointer close to the first page
    // end; the next small objects must not straddle it.
    function smallAfterLarge(uint256 v) external pure returns (uint256, uint256, uint256) {
        bytes memory pad = new bytes(4000);
        pad[3999] = 0x01;
        uint256[3] memory tail;
        tail[0] = v;
        tail[2] = v + 2;
        Pair memory p = Pair(v + 5, v + 7);
        return (tail[0] + tail[2], p.a + p.b, uint8(pad[3999]));
    }

    // A 6400-byte object spans two pages; every element must round-trip.
    function largeObject(uint256 seed) external pure returns (uint256 sum, uint256 last) {
        uint256[200] memory big;
        for (uint256 i = 0; i < 200; i++) big[i] = seed + i;
        for (uint256 i = 0; i < 200; i++) sum += big[i];
        last = big[199];
    }

    // An internal memory return lives in the arena; a fresh one is zero even
    // when it lands past the page an earlier object filled, and it may exceed
    // one AVM value because `new` allocates it there directly.
    function make(uint256 n) internal pure returns (uint256[] memory r) {
        r = new uint256[](n);
    }

    function freshIsZero(uint256 n) external pure returns (uint256 zeros, uint256 len) {
        bytes memory pad = new bytes(4090);
        pad[0] = 0x01;
        uint256[] memory arr = make(n);
        for (uint256 i = 0; i < arr.length; i++) if (arr[i] == 0) zeros++;
        len = arr.length;
    }
}
