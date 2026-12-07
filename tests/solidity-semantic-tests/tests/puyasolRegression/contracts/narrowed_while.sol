// SPDX-License-Identifier: MIT
pragma solidity ^0.8.0;

/// `uint256 i = ...; while (i < bound) { ...; i++ }` as a uint64 counter, and the shapes that keep the wide form.
contract NW {
    function whIdx(uint256[] memory a) external pure returns (uint256 s) {
        uint256 i = 0;
        while (i < a.length) { s += a[i] * i; i++; }
    }
    function whStep(uint64 n) external pure returns (uint256 c) {
        uint256 i = 1;
        while (i < n) { c += i; i += 3; }
    }
    function whBreak(uint64 n) external pure returns (uint256 s) {
        uint256 i;
        while (i < n) { if (i == 6) break; s += i; ++i; }
    }
    // `continue` and a second write: wide.
    function whCont(uint64 n) external pure returns (uint256 s) {
        uint256 i = 0;
        while (i < n) { if (i % 2 == 0) { i++; continue; } s += i; i++; }
    }
    // the counter is read after the loop: wide.
    function whAfter(uint64 n) external pure returns (uint256) {
        uint256 s = 0; uint256 i = 0;
        while (i < n) { s += i; i++; }
        return s + i;
    }
    // a uint256 bound: wide.
    function whWide(uint256 n) external pure returns (uint256 s) {
        uint256 i = 0;
        while (i < n) { s += i; i++; }
    }
    // do-while: wide.
    function doWh(uint64 n) external pure returns (uint256 s) {
        uint256 i = 0;
        do { s += i; i++; } while (i < n);
    }
    function whNested(uint64 n, uint64 k) external pure returns (uint256 s) {
        uint256 i = 0;
        while (i < n) { uint256 j = 0; while (j < k) { s += i * 10 + j; j++; } i++; }
    }
}
