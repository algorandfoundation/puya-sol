// SPDX-License-Identifier: MIT
pragma solidity ^0.8.0;

/// O11: `uint256` for-counters that run as uint64, and the shapes that keep the wide form.
contract NC {
    mapping(uint256 => uint256) m;
    event E(uint256 i);
    function sq(uint256 x) internal pure returns (uint256) { return x * x; }

    // index and value use; a memory length bound
    function sumIdx(uint256[] memory a) external pure returns (uint256 s) {
        for (uint256 i = 0; i < a.length; i++) s += a[i] * i;
    }
    // a uint64 bound, `i += 3`, continue
    function stepCont(uint64 n) external pure returns (uint256) {
        uint256 c; uint256 last;
        for (uint256 i = 1; i < n; i += 3) { if (i % 2 == 0) continue; c++; last = i; }
        return c * 1000 + last;
    }
    // return inside the loop, prefix ++
    function early(uint64 n) external pure returns (uint256) {
        for (uint256 i = 0; i < n; ++i) if (i * i > 50) return i;
        return 999;
    }
    function nested(uint64 n, uint64 k) external pure returns (uint256 s) {
        for (uint256 i = 0; i < n; i++) for (uint256 j = 0; j < k; j++) s += i * 10 + j;
    }
    // break, the counter as a call argument, a literal bound
    function brkCall() external pure returns (uint256 s) {
        for (uint256 i = 0; i < 100; i++) { if (i == 6) break; s += sq(i); }
    }
    // mapping key and event argument
    function mapKey(uint64 n) external returns (uint256) {
        for (uint256 i = 0; i < n; i++) { m[i] = i + 1; emit E(i); }
        return m[3];
    }
    // a uint256 bound: the wide form
    function wideBound(uint256 n) external pure returns (uint256 s) {
        for (uint256 i = 0; i < n; i++) s += i;
    }
    // the body writes the counter: the wide form
    function bodyWrite(uint64 n) external pure returns (uint256 s) {
        for (uint256 i = 0; i < n; i++) { s += i; if (i == 2) i++; }
    }
    function unch(uint64 n) external pure returns (uint256 s) {
        unchecked { for (uint256 i = 0; i < n; ++i) s += i; }
    }
    // assembly in the body: the wide form
    function asmBody(uint64 n) external pure returns (uint256 s) {
        for (uint256 i = 0; i < n; i++) { uint256 t; assembly { t := mul(i, 2) } s += t; }
    }
    // the counter compared with a uint256 value
    function cmp(uint64 n, uint256 x) external pure returns (uint256 c) {
        for (uint256 i = 0; i < n; i++) c += i < x ? 1 : 0;
    }
    // no initialiser: the counter starts at zero
    function noInit(uint64 n) external pure returns (uint256 s) {
        for (uint256 i; i < n; ++i) s += i;
    }
    function enc(uint64 n) external pure returns (uint256) {
        bytes memory b;
        for (uint256 i = 0; i < n; i++) b = abi.encodePacked(b, i);
        return b.length + uint256(uint8(b[63]));
    }
}
