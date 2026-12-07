// SPDX-License-Identifier: MIT
pragma solidity ^0.8.20;

// Counted loops by the kind of their bound: one that fits a uint64 (a literal, a memory length, a narrow state
// variable or call result), one that does not (a word, a storage length), one whose evaluation has an effect, one
// that reads the counter; as a `for` and as a declaration followed by a `while`. `calls` counts the bound's
// evaluations: one per test.
contract LoopBoundForms {
    uint256 public calls;
    uint256[] public items;
    uint64 public small = 5;
    uint256 public wide = 5;

    constructor() {
        for (uint256 i; i < 7; ++i) items.push(i + 1);
    }

    function next() internal returns (uint256) { calls++; return 4; }
    function nextSmall() internal returns (uint64) { calls++; return 4; }

    function literal() external pure returns (uint256 s) { for (uint256 i = 0; i < 6; ++i) s += i; }
    function memoryLength(uint256 n) external pure returns (uint256 s) {
        uint256[] memory a = new uint256[](n);
        for (uint256 i; i < a.length; i++) s += i + a[i];
    }
    function storageLength() external view returns (uint256 s) { for (uint256 i; i < items.length; ++i) s += items[i]; }
    function wideState() external view returns (uint256 s) { for (uint256 i; i < wide; ++i) s += i; }
    function smallState() external view returns (uint256 s) { for (uint256 i; i < small; ++i) s += i; }
    function wideParameter(uint256 n) external pure returns (uint256 s) { for (uint256 i; i < n; i += 2) s += i; }
    function callBound() external returns (uint256 s) { for (uint256 i; i < next(); ++i) s += i; }
    function callBoundSmall() external returns (uint256 s) { for (uint256 i; i < nextSmall(); ++i) s += i; }
    function readsCounter(uint256 n) external pure returns (uint256 s) { for (uint256 i; i < n - i; ++i) s += i; }
    function continues(uint256 n) external returns (uint256 s) {
        for (uint256 i; i < next() + n; ++i) {
            if (i % 2 == 0) continue;
            s += i;
        }
    }

    function whileWide(uint256 n) external pure returns (uint256 s) {
        uint256 i = 0;
        while (i < n) { s += i; i++; }
    }
    function whileCall() external returns (uint256 s) {
        uint256 i;
        while (i < next()) { s += i; ++i; }
    }
    function whileStorage() external view returns (uint256 s) {
        uint256 i;
        while (i < items.length) { s += items[i]; i += 1; }
    }
    function whileReadsCounter(uint256 n) external pure returns (uint256 s) {
        uint256 i;
        while (i < n - i) { s += i; i++; }
    }

    /// The bound shrinks while the loop runs: it is read again at every test.
    function shrinkingBound() external returns (uint256 s) {
        for (uint256 i; i < items.length; ++i) {
            s += items[i];
            items.pop();
        }
    }
    function count() external view returns (uint256) { return items.length; }
}
