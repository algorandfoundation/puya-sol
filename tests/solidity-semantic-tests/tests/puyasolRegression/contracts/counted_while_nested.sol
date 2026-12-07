// SPDX-License-Identifier: MIT
pragma solidity ^0.8.24;

// A counted `while` (its counter is declared by the statement before it) that is a statement of another counted
// loop's body.
contract CountedWhileNested {
    function nested(bytes memory d) external pure returns (uint256 r) {
        uint256 i = 0;
        while (i < d.length) { uint256 j = 0; while (j < d.length) { r += i * 10 + j; j++; } i++; }
    }

    function threeDeep(uint8 n) external pure returns (uint256 r) {
        uint256 i = 0;
        while (i < n) {
            uint256 j = 0;
            while (j < n) { uint256 k = 0; while (k < n) { r += i * 100 + j * 10 + k; k++; } j++; }
            i++;
        }
    }

    // The inner counter starts at the outer one.
    function triangle(uint8 n) external pure returns (uint256 r) {
        uint256 i = 0;
        while (i < n) { uint256 j = i; while (j < n) { r += j; j++; } i++; }
    }

    // Two pairs in one body.
    function twoPairs(uint8 n) external pure returns (uint256 r) {
        uint256 i = 0;
        while (i < n) {
            uint256 j = 0; while (j < 2) { r += 1; j++; }
            uint256 k = 0; while (k < 3) { r += 10; k++; }
            i++;
        }
    }

    // The inner counter is read after its loop: by a later statement, and by the outer loop's step.
    function readAfter(uint8 n) external pure returns (uint256 r) {
        uint256 i = 0;
        while (i < n) { uint256 j = 0; while (j < 3) { r += 1; j++; } r += j * 1000; i++; }
    }
    function readByStep(uint8 n) external pure returns (uint256 r) {
        uint256 i = 0;
        while (i < n) { uint256 j = 0; while (j < 3) { r += 1; j++; } i += j; }
    }

    // The outer body leaves the function before the pair and from inside it.
    function returnsBefore(uint8 n) external pure returns (uint256 r) {
        uint256 i = 0;
        while (i < n) {
            if (i == 2) return r + 7;
            uint256 j = 0; while (j < n) { r += 1; j++; }
            i++;
        }
    }
    function returnsInside(uint8 n) external pure returns (uint256 r) {
        uint256 i = 0;
        while (i < n) { uint256 j = 0; while (j < n) { if (i == 1 && j == 2) return r + 9; r += 1; j++; } i++; }
    }

    // A bound above 64 bits; the loop leaves by `break`.
    function wideBound(uint256 n) external pure returns (uint256 r) {
        uint256 i = 0;
        while (i < 2) { uint256 j = 0; while (j < n) { if (j == 5) break; r += 1; j++; } i++; }
    }

    // The inner bound is written by the outer body.
    function boundWrittenOutside(uint8 n) external pure returns (uint256 r) {
        uint8 m = 1;
        uint256 i = 0;
        while (i < n) { uint256 j = 0; while (j < m) { r += 1; j++; } m += 2; i++; }
    }

    // Unchecked arithmetic in the inner body; the counter of a `for` outside.
    function inFor(uint8 n) external pure returns (uint256 r) {
        for (uint256 i = 0; i < n; i++) { uint256 j = 0; while (j < n) { unchecked { r += i - j; } j++; } }
    }
}
